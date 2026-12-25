// Persisted files: plain data in a JSON file of its own, under a header that says what wrote it. A
// file that cannot be trusted is set aside, and its backup or the defaults stand in.

import { clonePlain, parsePlain, serialisePlain } from "../game";

/** What a file says about itself. */
interface PersistedHeader {
    kind: string;
    /** The version of the data's shape. */
    schema: number;
    gameId: string;
    gameVersion: string;
    engineVersion: string;
    /** Seconds since 1970, UTC. */
    savedAt: number;
    /** The storage_checksum of the data's text; settings have none, so a player can edit them. */
    checksum?: string;
}

/**
 * Where loaded data came from: the file; its backup, as the file was damaged or gone; the defaults,
 * as nothing readable was left; or the defaults, as nothing was ever saved.
 */
type PersistedOutcome = "ok" | "backup" | "defaults" | "missing";

/** What {@link PersistedFile.load} returns. */
interface PersistedLoad<Data> {
    data: Data;
    outcome: PersistedOutcome;
}

/** What {@link definePersisted} is given. */
interface PersistedDefinition<Data extends object> {
    /** What sort of file it is, eg "progress"; one of another kind is refused. "settings" has no checksum. */
    kind: string;
    /** The file's name without .json: lower-case letters, digits, - and _, in one folder at most, eg "runs/last". */
    name: string;
    /** The version of the data's shape, an integer. A file with another one counts as damaged. */
    schema: number;
    /** A plain-data record: what a new player has, and the value of any field a file lacks. */
    defaults: Data;
    /** Combines two copies of the data into one; see {@link PersistedFile.merge}. */
    merge?: (this: void, left: Data, right: Data) => Data;
}

const UNCHECKED_KIND = "settings";

let game: { id: string; version: string } | undefined;

/**
 * Sets the game the files' headers name; startGame calls this.
 *
 * @param id - The game's id.
 * @param version - The game's version.
 */
function identifyGame(id: string, version: string): void {
    game = { id, version };
}

/**
 * Brings data saved under another schema version up to this one, or returns nothing when it cannot.
 * There are no migrations yet: this is where they will run.
 *
 * @param data - The data as it was saved.
 * @param from - The schema it was saved under.
 * @param to - The schema wanted.
 */
function migrateData(data: object, from: number, to: number): object | undefined {
    return from === to ? data : undefined;
}

/**
 * Returns the data in a file's text, raising an error that says why when it cannot be trusted.
 *
 * @param text - The file's text.
 * @param kind - The kind it must be.
 * @param schema - The schema wanted.
 */
function decodePersisted(text: string, kind: string, schema: number): object {
    const file = parsePlain(text) as { header?: Partial<PersistedHeader>; data?: unknown } | undefined;
    if (typeof file !== "object" || typeof file.header !== "object" || typeof file.data !== "object" || file.data === null) {
        error("it has no header or no data", 0);
    }
    const { header, data } = file;
    if (header.kind !== kind) {
        error(`its kind is ${tostring(header.kind)}, not ${kind}`, 0);
    }
    // the same data always gives the same text, so this is the text that was hashed
    if (kind !== UNCHECKED_KIND && header.checksum !== cogs_native.storage_checksum(serialisePlain(data, "data"))) {
        error("its checksum does not match", 0);
    }
    const migrated = typeof header.schema === "number" ? migrateData(data, header.schema, schema) : undefined;
    if (migrated === undefined) {
        error(`its schema is ${tostring(header.schema)}, not ${tostring(schema)}`, 0);
    }
    return migrated;
}

/** One of a game's files, as {@link definePersisted} makes it. */
class PersistedFile<Data extends object> {
    private readonly definition: PersistedDefinition<Data>;
    private readonly fileName: string;

    /**
     * Describes the file; nothing is read until load.
     *
     * @param definition - The file.
     */
    constructor(definition: PersistedDefinition<Data>) {
        this.definition = definition;
        this.fileName = `${definition.name}.json`;
    }

    /**
     * Reads the file, else its backup, else gives the defaults. A damaged file is kept beside it as
     * .corrupt. Works once startGame runs.
     *
     * @returns A fresh copy of the data, and where it came from.
     */
    load(): PersistedLoad<Data> {
        const text = cogs_native.storage_read(this.fileName);
        const data = this.read(text, this.fileName);
        if (data !== undefined) {
            return { data, outcome: "ok" };
        }
        if (text !== undefined) {
            cogs_native.storage_quarantine(this.fileName);
        }
        const backupText = cogs_native.storage_read_backup(this.fileName);
        const backup = this.read(backupText, `the backup of ${this.fileName}`);
        if (backup !== undefined) {
            return { data: backup, outcome: "backup" };
        }
        const isNew = text === undefined && backupText === undefined;
        return { data: clonePlain(this.definition.defaults, "defaults"), outcome: isNew ? "missing" : "defaults" };
    }

    /**
     * Replaces the file, keeping the old one as its backup. Throws when the data is not plain data.
     *
     * @param data - What to keep.
     * @returns Whether it was written; a failure is logged.
     */
    save(data: Data): boolean {
        if (game === undefined) {
            throw new Error(`${this.fileName}: files are saved only once startGame has named the game`);
        }
        const { kind, schema } = this.definition;
        const header: PersistedHeader = {
            kind,
            schema,
            gameId: game.id,
            gameVersion: game.version,
            engineVersion: cogs_native.app_engine_version(),
            savedAt: cogs_native.app_wall_time(),
        };
        const dataText = serialisePlain(data, "data");
        if (kind !== UNCHECKED_KIND) {
            header.checksum = cogs_native.storage_checksum(dataText);
        }
        return cogs_native.storage_write(this.fileName, `{"header":${serialisePlain(header, "header")},"data":${dataText}}`);
    }

    /**
     * Combines two copies of the data, eg from two devices, with the definition's merge; throws when
     * it has none.
     *
     * @param left - One copy, which is left as it is.
     * @param right - The other, too.
     * @returns The combined data, sharing nothing with either.
     */
    merge(left: Data, right: Data): Data {
        const merge = this.definition.merge;
        if (merge === undefined) {
            throw new Error(`${this.fileName}: its definition has no merge`);
        }
        return clonePlain(merge(clonePlain(left, "left"), clonePlain(right, "right")), "merged");
    }

    /**
     * Returns the data in a text, or nothing, having logged why, when it cannot be trusted.
     *
     * @param text - The text, if there was a file.
     * @param label - What to call the file in the log.
     */
    private read(text: string | undefined, label: string): Data | undefined {
        if (text === undefined) {
            return undefined;
        }
        const [decoded, result] = pcall(decodePersisted, text, this.definition.kind, this.definition.schema);
        if (!decoded) {
            cogs_native.log(`storage: ${label} cannot be used: ${tostring(result)}`);
            return undefined;
        }
        return { ...clonePlain(this.definition.defaults, "defaults"), ...(result as Partial<Data>) };
    }
}

/**
 * Describes a file of the player's, kept between runs in the game's own folder. It is written in one
 * step with the last version as its backup, and carries a checksum, so damage is noticed on loading.
 *
 * @param definition - The file's kind, name, schema version and defaults.
 * @returns The file, to load and save.
 *
 * @example
 * ```ts
 * import { definePersisted } from "@cogs/engine";
 *
 * const lastRun = definePersisted({ kind: "run", name: "last-run", schema: 1, defaults: { seed: 0, score: 0 } });
 *
 * const { data, outcome } = lastRun.load();
 * if (outcome === "defaults") {
 *     log("the last run could not be read");
 * }
 * lastRun.save({ ...data, score: 12 });
 * ```
 */
function definePersisted<Data extends object>(definition: PersistedDefinition<Data>): PersistedFile<Data> {
    return new PersistedFile(definition);
}

export { decodePersisted, definePersisted, identifyGame, PersistedFile };
export type { PersistedDefinition, PersistedLoad, PersistedOutcome };
