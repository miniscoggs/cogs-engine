import { beforeEach, describe, expect, installFakeNatives, it } from "../testing";
import type { FakeNatives } from "../testing";
import { definePersisted, defineProgress } from ".";
import { identifyGame } from "./persisted";

interface Run {
    seed: number;
    scores: number[];
    name: string;
    settled?: boolean;
}

const DEFAULTS: Run = { seed: 0, scores: [], name: "nobody" };
const FIRST: Run = { seed: 7, scores: [1, 2.5, -3.0], name: "Zoë \"Z\"\n" };
const SECOND: Run = { seed: 8, scores: [], name: "second" };

/** Makes the file the tests use, under a schema version. */
function runFile(schema = 1) {
    return definePersisted({ kind: "run", name: "last-run", schema, defaults: DEFAULTS });
}

describe("persisted files", () => {
    let fake: FakeNatives = installFakeNatives();
    fake.restore();

    beforeEach(() => {
        fake.restore();
        fake = installFakeNatives();
        identifyGame("persist-test", "1.2.0");
    });

    /** Returns the file's text, as stored. */
    const stored = (): string => fake.files.get("last-run.json") ?? "";
    /** Changes the stored text by a pattern that must match once. */
    const damage = (pattern: string, replacement: string): void => {
        const [text, count] = string.gsub(stored(), pattern, replacement);
        expect(count).toBe(1);
        fake.files.set("last-run.json", text);
    };

    it("gives back what was saved, and a new player the defaults", () => {
        expect(runFile().load()).toEqual({ data: DEFAULTS, outcome: "missing" });
        expect(runFile().save(FIRST)).toBe(true);
        expect(runFile().load()).toEqual({ data: FIRST, outcome: "ok" });
    });

    it("writes a header saying what wrote it, with a checksum of the data's text", () => {
        fake.wallTime = 1234;
        runFile(3).save(SECOND);
        const data = '{"name":"second","scores":[],"seed":8}';
        const header =
            `{"checksum":"${cogs_native.storage_checksum(data)}","engineVersion":"0.0.0-fake","gameId":"persist-test",` +
            '"gameVersion":"1.2.0","kind":"run","savedAt":1234,"schema":3}';
        expect(stored()).toBe(`{"header":${header},"data":${data}}`);
    });

    it("hands out defaults that are not shared", () => {
        runFile().load().data.scores.push(5);
        expect(runFile().load().data.scores).toEqual([]);
    });

    it("gives a field the file lacks its default", () => {
        definePersisted({ kind: "run", name: "last-run", schema: 1, defaults: { seed: 0 } }).save({ seed: 4 });
        expect(runFile().load()).toEqual({ data: { ...DEFAULTS, seed: 4 }, outcome: "ok" });
    });

    it("falls back to the backup when a byte changed, and keeps the damaged file", () => {
        runFile().save(FIRST);
        runFile().save(SECOND);
        damage('"seed":8', '"seed":9');
        const damaged = stored();
        expect(runFile().load()).toEqual({ data: FIRST, outcome: "backup" });
        expect(fake.files.get("last-run.json.corrupt")).toBe(damaged);
        expect(fake.files.has("last-run.json")).toBe(false);
        // the next save keeps the good backup, and then all is well again
        runFile().save(SECOND);
        expect(runFile().load()).toEqual({ data: SECOND, outcome: "ok" });
    });

    it("notices any one byte of the data changing", () => {
        runFile().save(SECOND);
        const good = stored();
        const [, start] = string.find(good, '"data":', 1, true);
        for (let position = (start ?? 0) + 1; position < good.length; position++) {
            const flipped = string.char(string.byte(good, position) ^ 1);
            fake.files.set("last-run.json", string.sub(good, 1, position - 1) + flipped + string.sub(good, position + 1));
            expect(runFile().load().outcome).toBe("defaults");
        }
    });

    it("gives the defaults when neither the file nor its backup can be read", () => {
        runFile().save(FIRST);
        const whole = stored();
        for (const length of [0, 1, 20, whole.length - 1]) {
            const cut = string.sub(whole, 1, length);
            fake.files.set("last-run.json", cut);
            fake.files.set("last-run.json.bak", cut);
            expect(runFile().load()).toEqual({ data: DEFAULTS, outcome: "defaults" });
            expect(fake.files.get("last-run.json.corrupt")).toBe(cut);
        }
    });

    it("uses the backup when the file is gone", () => {
        runFile().save(FIRST);
        runFile().save(SECOND);
        fake.files.delete("last-run.json");
        expect(runFile().load()).toEqual({ data: FIRST, outcome: "backup" });
    });

    it("refuses JSON that is no persisted file, another kind and an unknown schema", () => {
        for (const text of ["3", "[]", '{"header":1,"data":{}}', '{"header":{"kind":"run","schema":1}}', '{"header":{"kind":"run","schema":1},"data":{}}']) {
            fake.files.set("last-run.json", text);
            expect(runFile().load().outcome).toBe("defaults");
        }
        definePersisted({ kind: "level", name: "last-run", schema: 1, defaults: DEFAULTS }).save(FIRST);
        expect(runFile().load().outcome).toBe("defaults");
        fake.files.clear();
        runFile(2).save(FIRST);
        expect(runFile(1).load().outcome).toBe("defaults");
        expect(fake.files.has("last-run.json.corrupt")).toBe(true);
    });

    it("does not save what is not plain data", () => {
        expect(() => runFile().save({ ...FIRST, seed: 0 / 0 })).toThrow("data.seed");
        expect(stored()).toBe("");
    });

    it("merges progress the same whichever copy comes first, changing neither", () => {
        const progress = defineProgress({
            schema: 1,
            defaults: { best: 0, done: [] as string[] },
            merge: (left, right) => {
                left.best = Math.max(left.best, right.best);
                left.done = [...left.done, ...right.done.filter((level) => !left.done.includes(level))].sort();
                return left;
            },
        });
        const phone = { best: 5, done: ["b", "a"] };
        const desktop = { best: 9, done: ["c", "a"] };
        const merged = { best: 9, done: ["a", "b", "c"] };
        expect(progress.merge(phone, desktop)).toEqual(merged);
        expect(progress.merge(desktop, phone)).toEqual(merged);
        expect(progress.merge(merged, merged)).toEqual(merged);
        expect(phone).toEqual({ best: 5, done: ["b", "a"] });
        progress.save(merged);
        expect(fake.files.has("progress.json")).toBe(true);
        expect(progress.load()).toEqual({ data: merged, outcome: "ok" });
        expect(() => runFile().merge(FIRST, SECOND)).toThrow("no merge");
    });
});
