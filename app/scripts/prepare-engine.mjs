// Copies the C++ engine into the place Tauri bundles it from. Tauri names bundled programs
// with the Rust target triple, such as email-cleaner-aarch64-apple-darwin.
import { execSync } from "node:child_process";
import { copyFileSync, existsSync, mkdirSync, chmodSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const appDirectory = join(dirname(fileURLToPath(import.meta.url)), "..");
const engineBuild = join(appDirectory, "..", "build", "email-cleaner");
if (!existsSync(engineBuild)) {
  console.error(`Build the engine first (cmake --build build). Not found: ${engineBuild}`);
  process.exit(1);
}
const targetTriple = execSync("rustc -vV").toString().match(/host: (\S+)/)[1];
const destinationDirectory = join(appDirectory, "src-tauri", "binaries");
mkdirSync(destinationDirectory, { recursive: true });
const destination = join(destinationDirectory, `email-cleaner-${targetTriple}`);
copyFileSync(engineBuild, destination);
chmodSync(destination, 0o755);
console.log(`Copied the engine to ${destination}`);
