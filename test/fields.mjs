// node test/fields.mjs [seconds]: random frontmatter. What is read is what the `yaml`
// package reads, with names and lists as in fields.h; or it is refused.
import { spawnSync } from "node:child_process";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { parseDocument } from "yaml";

const program = join(dirname(dirname(fileURLToPath(import.meta.url))), "build/unit");
let seed = Number(process.env.SEED ?? Date.now() % 1e9) + 1;
console.log(`seed ${seed - 1}`);
const random = (n) => (seed = (seed * 48271) % 2147483647) % n;
const one = (list) => list[random(list.length)];

const WORDS =
  'a word|Été — 12|http://x.y/z|3.10|true|it\'s|a "b" c|x#y|a:b|- |2027-01-01|a, b|{{ x }}|50 %|🟢|~|null'.split(
    "|",
  );
const simple = () => {
  const word = one(WORDS).trim();
  if (!random(3)) return JSON.stringify(word);
  if (!random(4)) return `'${word.replaceAll("'", "''")}'`;
  return /^[-{&"~]|^$/.test(word) ? "plain" : word;
};
const names = () => {
  const from = random(20);
  return Array.from({ length: 1 + random(4) }, (_, i) => one(["", "my ", "a-"]) + `n${from + i}`);
};
const flow = (depth) => {
  const value = () =>
    depth && !random(4) ? flow(depth - 1) : one(["x", "a b", "12", '"q, r"', "'s'", "{}", "[]"]);
  return random(2)
    ? `[${names()
        .map(value)
        .join(one([",", ", "]))}]`
    : `{ ${names()
        .map((name) => `${name}: ${value()}`)
        .join(", ")} }`;
};
const comment = () => one(["", "", "", "", " # no", "\n", "\n  # no"]);
// Lines after `name:` or `-`; `far`: where that is
const value = (far, depth, isItem) => {
  const inner = far + 1 + random(4);
  const pad = " ".repeat(inner);
  const kind = random(depth ? 10 : 6);
  if (kind < 3) return ` ${simple()}${comment()}\n`;
  if (kind === 3) return ` ${flow(2)}${comment()}\n`;
  if (kind === 4) {
    const lines = Array.from({ length: 1 + random(4) }, () =>
      random(4) ? `${pad}${one(["", "", "  "])}${one(["text", "a: b", "# c", "- d"])}` : "",
    );
    lines[0] = `${pad}first`;
    return ` ${one(["|", ">", "|-", ">-"])}\n${lines.join("\n")}\n`;
  }
  if (kind === 5) return random(2) ? `${comment()}\n` : ` words\n${pad}that go on\n${pad}here\n`;
  if (kind < 8) return `${comment()}\n${map(inner, depth - 1)}`;
  return `${comment()}\n${list(isItem || random(2) ? inner : far, depth - 1)}`;
};
const map = (far, depth) =>
  names()
    .map((name) => `${" ".repeat(far)}${name}:${value(far, depth, false)}`)
    .join("");
const list = (far, depth) =>
  Array.from({ length: 1 + random(3) }, () => {
    const start = `${" ".repeat(far)}-`;
    if (depth && !random(3)) return `${start} ${map(far + 2, depth - 1).slice(far + 2)}`;
    return start + value(far, depth, true);
  }).join("");
const JUNK = [..."-:#'\"[]{}|>,&*!\\ \n\t", "  ", "\n  ", "---", ": ", "- ", " #", "a"];
const page = (isWrong) => {
  let text = map(0, 3);
  for (let i = isWrong ? 1 + random(4) : 0; i--;) {
    const at = random(text.length + 1);
    text = text.slice(0, at) + one(JUNK) + text.slice(at + random(3));
  }
  return `${text.toWellFormed()}\n`;
};

const flat = (value, name, out) => {
  if (value === null || typeof value !== "object") return out.set(name, value ?? "");
  const entries = [...value.entries()];
  const isList = Array.isArray(value);
  for (const [key, inner] of entries)
    if (!isList || (inner && typeof inner === "object"))
      flat(inner, name ? `${name}.${key}` : key, out);
  const own = entries.map(([key, inner]) =>
    isList && (inner === null || typeof inner !== "object") ? String(inner ?? "") : String(key),
  );
  // Without commas for what is empty: an empty one at the start leaves nothing to see
  if (name)
    out.set(
      name,
      own.reduce((all, text) => (all ? `${all}, ${text}` : text), ""),
    );
  return out;
};

const end = Date.now() + 1000 * Number(process.argv[2] ?? 10);
let [same, refused] = [0, 0];
do {
  const texts = Array.from({ length: 2000 }, (_, i) => page(i % 2));
  const { stdout, status, stderr } = spawnSync(program, ["fields"], {
    input: texts.map((text) => `---\n${text}---\nbody\0`).join(""),
    encoding: "utf8",
    maxBuffer: 1e9,
  });
  if (status) throw new Error(stderr.slice(0, 3000));
  const answers = stdout.split("\x01").slice(1);
  texts.forEach((text, i) => {
    const show = (message, more) => {
      console.error(`${message}\n${text}\n`, more, answers[i]);
      process.exit(1);
    };
    const ours = answers[i];
    const isWrong = i % 2;
    if (!ours.startsWith("\x02")) {
      refused++;
      if (!isWrong) show("refused");
      return;
    }
    // `~` and such are texts here: all are
    const document = parseDocument(text, { schema: "failsafe" });
    if (document.errors.length || /^(---|\.\.\.)/m.test(text)) {
      if (!isWrong) show("the test is wrong", document.errors);
      return; // that is fine too, as long as it does not crash
    }
    let wanted;
    try {
      wanted = flat(document.toJS({ mapAsMap: true }), "", new Map());
    } catch {
      return;
    }
    const found = new Map(
      ours
        .slice(1)
        .split("\x03")
        .slice(0, -1)
        .map((entry) => entry.split("\x04")),
    );
    const differs = [...wanted].find(([name, text]) => (found.get(name) ?? "") !== String(text));
    if (differs) show("different", { differs, found });
    same++;
  });
} while (Date.now() < end);
console.log(`${same} the same, ${refused} refused`);
