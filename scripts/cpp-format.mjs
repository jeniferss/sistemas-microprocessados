import { existsSync, readdirSync } from "node:fs";
import { dirname, extname, join, relative, resolve } from "node:path";
import { spawnSync } from "node:child_process";
import { fileURLToPath } from "node:url";

const root = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const formatter = join(
  root,
  "node_modules",
  "@cpp-linter",
  "clang-format",
  "bin",
  "clang-format.js"
);
const sourceRoots = ["services/firmware"];
const sourceExtensions = new Set([".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".ino"]);
const excludedNames = new Set(["config.h", "config.example.h"]);
const checkOnly = process.argv.includes("--check");
const suppliedFiles = process.argv.slice(2).filter((argument) => !argument.startsWith("--"));

function collect(directory) {
  const files = [];
  for (const entry of readdirSync(directory, { withFileTypes: true })) {
    const path = join(directory, entry.name);
    if (entry.isDirectory()) files.push(...collect(path));
    else if (
      sourceExtensions.has(extname(entry.name).toLowerCase()) &&
      !excludedNames.has(entry.name)
    ) {
      files.push(path);
    }
  }
  return files;
}

const files = (
  suppliedFiles.length
    ? suppliedFiles.map((file) => resolve(root, file))
    : sourceRoots.flatMap((sourceRoot) => {
        const directory = resolve(root, sourceRoot);
        return existsSync(directory) ? collect(directory) : [];
      })
).filter((file) => !excludedNames.has(file.split(/[\\/]/).pop()));

if (files.length === 0) process.exit(0);

let failed = false;
for (const file of files) {
  const args = checkOnly ? ["--dry-run", "--Werror", file] : ["-i", file];
  const result = spawnSync(process.execPath, [formatter, ...args], {
    cwd: root,
    stdio: "inherit",
  });
  if (result.error || result.status !== 0) {
    console.error(`clang-format failed: ${relative(root, file)}`);
    failed = true;
  }
}

process.exit(failed ? 1 : 0);
