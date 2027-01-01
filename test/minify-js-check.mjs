// node test/minify-js-check.mjs <program> <files…>: a script means the same
// once minified natively: Oxc makes the same of both.
import { spawnSync } from "node:child_process";
import { readFileSync } from "node:fs";
import { minify } from "vite";

const [program, ...files] = process.argv.slice(2);
const texts = files.map((file) => readFileSync(file, "utf8"));
const { stdout, status, signal, stderr } = spawnSync(program, ["js"], {
  input: texts.map((text) => `${text}\0`).join(""),
  maxBuffer: 1e9,
  timeout: 60000,
});
if (status !== 0) throw new Error(`${program} js: ${signal ?? status} ${stderr}`);
console.log(`${texts.length} scripts minified natively; now Oxc`);
const results = stdout.toString().split("\0");
let bad = 0,
  checked = 0,
  left = 0,
  before = 0,
  after = 0,
  oxc = 0;
for (const [i, text] of texts.entries()) {
  const options = { compress: false, mangle: false, sourcemap: false };
  const expected = await minify("x.js", text, options).catch(() => undefined);
  if (!expected || expected.errors.length) continue;
  checked++;
  if (results[i] === text) {
    left++;
  } else {
    before += text.length;
    after += results[i].length;
    oxc += expected.code.length;
  }
  const actual = await minify("x.js", results[i], options).catch((error) => ({
    code: error.message,
  }));
  // Oxc keeps some comments, such as licences
  const code = (result) => result.code.replace(/\/\*[^]*?\*\/|^\/\/.*$/gm, "").replace(/\s+/g, "");
  if (code(actual) !== code(expected) && ++bad <= 5) console.log(`${files[i]} is different`);
}
console.log(
  `${checked} scripts, ${bad} different, ${left} left as they were; the others: ${before} → ${after} bytes (Oxc, same names: ${oxc})`,
);
process.exitCode = bad ? 1 : 0;
