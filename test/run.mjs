// What a program answers to texts on its standard input; each ends with a zero
// byte, there and back. The input comes from a file: on macOS, spawnSync() with a
// large `input` hangs in one of 15 runs, where Node and the program both wait.
import { spawnSync } from "node:child_process";
import { closeSync, mkdtempSync, openSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

export const run = (program, command, texts = []) => {
  const folder = mkdtempSync(join(tmpdir(), "plumelet-run-"));
  const file = join(folder, "input");
  writeFileSync(file, texts.map((text) => `${text}\0`).join(""));
  const input = openSync(file);
  try {
    const { status, signal, stdout, stderr } = spawnSync(program, [command], {
      stdio: [input, "pipe", "pipe"],
      maxBuffer: 1 << 30,
      timeout: 60000,
      env: { ...process.env, ASAN_OPTIONS: "detect_leaks=0" },
    });
    if (status !== 0) throw new Error(`${program} ${command}: ${signal ?? status} ${stderr}`);
    return stdout.toString().split("\0").slice(0, -1);
  } finally {
    closeSync(input);
    rmSync(folder, { recursive: true });
  }
};
