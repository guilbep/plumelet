// node test/all.mjs [seconds] [names…]: builds, and then all tests side by side, each
// as soon as what it needs is built. `seconds` is for each random test: 3 when not
// given, for each change; the nightly run gives 120. From 30 on, large images are
// compared too. Only what has one of the names in its command, when there are some.
import { spawn } from "node:child_process";
import { readdirSync, statSync } from "node:fs";
import { availableParallelism } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

process.chdir(dirname(dirname(fileURLToPath(import.meta.url))));
const [seconds = 3, ...names] = process.argv.slice(2);
if (!(seconds > 0)) throw new Error("usage: node test/all.mjs [seconds] [names…]");

const scripts = ["vite-ssr-i18n-basic/plugins", "vite/dist"].flatMap((folder) =>
  readdirSync(join("node_modules", folder), { recursive: true })
    .map((file) => join("node_modules", folder, file))
    .filter((file) => file.endsWith(".js") && statSync(file).size < 100 * 1024),
);
const checked = { PLUMELET: "build/plumelet-check" };
const RELEASE = "./build.sh";
const CHECK = "./build.sh check";
// What takes longest first
const tests = [
  ["node --test test/test.mjs", [CHECK], checked],
  ["node --test test/test.mjs", [RELEASE]],
  [`node test/images.mjs ${seconds}`, [CHECK], seconds < 30 ? { QUICK: "1" } : {}],
  ["build/unit", [CHECK]],
  ["node --test test/cases.mjs", [CHECK], checked],
  ["node --test test/cases.mjs", [RELEASE]],
  [`node test/compare.mjs build/fuzz ${seconds < 30 ? 2000 : 20000}`, [CHECK]],
  [`node test/minify-js-check.mjs build/minify-check ${scripts.join(" ")}`, [CHECK]],
  [`node test/minify-check.mjs build/minify-check ${seconds < 30 ? 5000 : 50000}`, [CHECK]],
  ["node test/highlight.mjs", [CHECK]],
  [`build/fuzz ${seconds}`, [CHECK]],
  [`build/fuzz-fast ${seconds}`, [CHECK]],
  [`build/nearest ${seconds}`, [RELEASE]],
  ...["fuzz-site", "fuzz-dev", "fuzz-build", "diagrams", "fields"].map((name) => [
    `node test/${name}.mjs ${seconds}`,
    [RELEASE, CHECK],
  ]),
];
if (
  process.env.CHROME ||
  (process.env.CI && process.platform === "linux" && process.arch === "x64")
)
  tests.push(["node --test test/browser.mjs", [RELEASE]]);
const chosen = tests.filter(
  ([name]) => !names.length || names.some((part) => name.slice(0, 60).includes(part)),
);
if (!chosen.length) throw new Error(`no test has ${names.join(" or ")} in its command`);

const start = Date.now();
const since = (time) => `${((Date.now() - time) / 1000).toFixed(1)} s`;
let failed = 0;
const run = (command, env = {}) =>
  new Promise((done) => {
    const from = Date.now();
    const [program, ...words] = command.split(" ");
    const child = spawn(program, words, { env: { ...process.env, ...env } });
    const output = [];
    child.stdout.on("data", (data) => output.push(data));
    child.stderr.on("data", (data) => output.push(data));
    const end = (code) => {
      const settings = Object.entries(env).map(([name, value]) => `${name}=${value} `);
      const shown = command.length > 100 ? `${command.slice(0, 100)}…` : command;
      console.log(
        `${code === 0 ? "ok    " : "FAILED"} ${since(from).padStart(7)}  ${settings.join("")}${shown}`,
      );
      if (code !== 0) {
        failed++;
        console.log(`${Buffer.concat(output)}\n(ended with ${code})\n`);
      }
      done(code === 0);
    };
    child.on("error", (error) => {
      output.push(Buffer.from(String(error)));
      end(-1);
    });
    child.on("close", (code, signal) => end(signal ?? code));
  });

const builds = new Map();
for (const command of new Set(chosen.flatMap(([, needs]) => needs))) {
  builds.set(command, run(command));
}
// As many as there are processors, and no test before what it needs
const ready = [];
let waiting = chosen.length;
let free = availableParallelism();
await new Promise((done) => {
  const next = () => {
    while (free && ready.length) {
      ready.sort((a, b) => chosen.indexOf(a) - chosen.indexOf(b));
      const [command, , env] = ready.shift();
      free--;
      run(command, env).then(() => {
        free++;
        ended();
      });
    }
  };
  const ended = () => (--waiting ? next() : done());
  for (const test of chosen) {
    Promise.all(test[1].map((build) => builds.get(build))).then((built) => {
      if (built.every(Boolean)) {
        ready.push(test);
        next();
      } else ended();
    });
  }
});
console.log(failed ? `${failed} failed, in ${since(start)}` : `All fine, in ${since(start)}`);
process.exit(failed ? 1 : 0);
