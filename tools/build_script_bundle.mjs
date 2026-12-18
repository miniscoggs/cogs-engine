// Builds one script project into a Lua bundle and its source map with TypeScriptToLua.
//
//     node tools/build_script_bundle.mjs <tsconfig.json> <output directory> <bundle name>
//
// Writes <output directory>/<bundle name>.lua and .lua.map; exits non-zero on any type error.
// TSTL writes each bundled file's map source relative to where that file alone would have been
// emitted, so the sources are rewritten relative to the map itself.

import { spawnSync } from "node:child_process";
import { existsSync, readFileSync, writeFileSync } from "node:fs";
import { createRequire } from "node:module";
import { dirname, join, relative, resolve, sep } from "node:path";
import { fileURLToPath } from "node:url";

const repoRoot = join(dirname(fileURLToPath(import.meta.url)), "..");
const require = createRequire(import.meta.url);
const typescript = require("typescript");

/**
 * Returns the root directory TSTL lays emitted files out under for a project.
 *
 * @param projectFile - The project's tsconfig.json.
 */
function projectRootDir(projectFile) {
    const parsed = typescript.getParsedCommandLineOfConfigFile(projectFile, {}, {
        ...typescript.sys,
        onUnRecoverableConfigFileDiagnostic: (diagnostic) => {
            throw new Error(typescript.flattenDiagnosticMessageText(diagnostic.messageText, "\n"));
        },
    });
    return parsed?.options.rootDir ?? dirname(projectFile);
}

/**
 * Finds the file a TSTL map source names: it is relative to outputDir/D, where D is the file's
 * own directory relative to rootDir, so try each ancestor of outputDir for the one that agrees.
 *
 * @param source - The source as TSTL wrote it, eg "../../../src/main.ts".
 * @param outputDir - The absolute output directory.
 * @param rootDir - The absolute rootDir of the project.
 */
function locateSource(source, outputDir, rootDir) {
    const parts = source.split("/");
    const upCount = parts.findIndex((part) => part !== "..");
    const tail = parts.slice(upCount).join("/");
    for (let ancestorUps = 0; ancestorUps <= upCount; ancestorUps++) {
        const ancestor = resolve(outputDir, ...Array(ancestorUps).fill(".."));
        const candidate = resolve(ancestor, tail);
        const fromRoot = relative(rootDir, candidate);
        if (fromRoot.startsWith("..")) {
            continue;
        }
        const directory = dirname(fromRoot);
        const directoryDepth = directory === "." ? 0 : directory.split(sep).length;
        if (directoryDepth === upCount - ancestorUps && existsSync(candidate)) {
            return candidate;
        }
    }
    throw new Error(`cannot locate the source map's source ${source}`);
}

function main() {
    const [projectArgument, outputArgument, bundleName] = process.argv.slice(2);
    if (!projectArgument || !outputArgument || !bundleName) {
        console.error("usage: build_script_bundle.mjs <tsconfig.json> <output directory> <name>");
        return 2;
    }
    const projectFile = resolve(projectArgument);
    const outputDir = resolve(outputArgument);
    const tstl = join(repoRoot, "node_modules", "typescript-to-lua", "dist", "tstl.js");
    const result = spawnSync(process.execPath, [tstl, "-p", projectFile, "--outDir", outputDir,
        "--luaBundle", `${bundleName}.lua`], { stdio: "inherit" });
    if (result.status !== 0) {
        return result.status ?? 1;
    }

    const mapFile = join(outputDir, `${bundleName}.lua.map`);
    const map = JSON.parse(readFileSync(mapFile, "utf8"));
    const rootDir = resolve(projectRootDir(projectFile));
    map.sources = map.sources.map((source) => {
        const located = locateSource(source, outputDir, rootDir);
        return relative(outputDir, located).split(sep).join("/");
    });
    writeFileSync(mapFile, JSON.stringify(map));
    return 0;
}

process.exit(main());
