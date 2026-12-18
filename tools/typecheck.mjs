// Type-checks every script project: each tsconfig.json under packages/, apps/ and tests/fixtures/.

import { spawnSync } from "node:child_process";
import { globSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const repoRoot = join(dirname(fileURLToPath(import.meta.url)), "..");
const projects = globSync(["packages/*/tsconfig.json", "apps/*/tsconfig.json",
    "tests/fixtures/*/tsconfig.json"], { cwd: repoRoot }).sort();
const typescriptCompiler = join(repoRoot, "node_modules", "typescript", "bin", "tsc");

let failed = false;
for (const project of projects) {
    console.log(`typecheck: ${project}`);
    const result = spawnSync(process.execPath, [typescriptCompiler, "--noEmit", "-p", project],
        { cwd: repoRoot, stdio: "inherit" });
    failed ||= result.status !== 0;
}
process.exit(failed ? 1 : 0);
