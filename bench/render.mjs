// Writes the results of compare.mjs, taken from the RESULTS variable, to a
// folder: results.svg for the README, README.md, and a line in history.jsonl.
//
//   RESULTS="$(cat results.json)" node bench/render.mjs <folder>
import { appendFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";

const COLUMNS = { first: "First build", again: "Nothing changed", edit: "One page edited" };

const [folder] = process.argv.slice(2);
if (!folder) throw new Error("usage: node bench/render.mjs <folder>");
const results = JSON.parse(process.env.RESULTS);

// They come from a job that ran other people's code: take only what is expected
const text = (value) =>
  String(value)
    .replace(/[^\w .,()@×'/-]/g, "")
    .slice(0, 80);
const date = new Date(results.date).toISOString().slice(0, 10);
const machine = `${Number(results.cores)} × ${text(results.cpu)}, Node ${text(results.node)}`;
const sites = results.sites.map((site) => ({
  title: `${Number(site.pages).toLocaleString("en")} pages ${text(site.name)}`,
  rows: site.tools.map((tool) => ({
    name: text(tool.name),
    version: text(tool.version),
    ours: tool.ours === true,
    times: Object.keys(COLUMNS).map((column) =>
      Number.isFinite(tool[column]) ? tool[column] : undefined,
    ),
  })),
}));
if (sites.length === 0 || sites.some(({ rows }) => rows.length === 0))
  throw new Error("no results");

const shown = (time) => {
  if (time === undefined) return "failed";
  return time < 0.1
    ? `${(time * 1000).toFixed(1)} ms`
    : time < 1
      ? `${Math.round(time * 1000)} ms`
      : `${time.toFixed(1)} s`;
};
for (const site of sites) {
  site.best = Object.keys(COLUMNS).map((_, i) =>
    Math.min(...site.rows.map((row) => row.times[i] ?? Infinity)),
  );
  // How many times as long a first build takes as ours
  const ours = site.rows.find((row) => row.ours)?.times[0];
  site.next = ({ times }) =>
    ours && times[0] ? `${Number((times[0] / ours).toPrecision(2)).toLocaleString("en")}×` : "";
}

const ROW = 30;
const HEAD = 74;
const X = [390, 520, 640, 720];
let height = 0;
const table = ({ title, rows, best, next }) => {
  const top = height;
  const line = (row, i) => {
    const y = top + HEAD + i * ROW;
    const cells = row.times.map(
      (time, c) =>
        `<text x="${X[c]}" y="${y + 20}" class="end${time === best[c] ? " best" : ""}">${shown(time)}</text>`,
    );
    cells.push(`<text x="${X[3]}" y="${y + 20}" class="end dim">${next(row)}</text>`);
    return `<rect x="0" y="${y}" width="740" height="${ROW}" class="${row.ours ? "ours" : "row"}"/>
<text x="16" y="${y + 20}">${row.ours ? `<tspan class="best">${row.name}</tspan>` : row.name} <tspan class="dim">${row.version}</tspan></text>
${cells.join("\n")}`;
  };
  height += HEAD + rows.length * ROW + 14;
  return `<text x="16" y="${top + 24}" class="best">${title}</text>
${[...Object.values(COLUMNS), "First, ×"]
  .map((name, c) => `<text x="${X[c]}" y="${top + 58}" class="end dim">${name}</text>`)
  .join("\n")}
${rows.map(line).join("\n")}`;
};
const tables = sites.map(table).join("\n");
height += 24;
const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="740" height="${height}" viewBox="0 0 740 ${height}" role="img" aria-labelledby="title">
<title id="title">Build times of website generators, ${date}</title>
<style>
text { font: 14px system-ui, -apple-system, "Segoe UI", Helvetica, Arial, sans-serif; fill: #1f2328 }
.end { text-anchor: end; font-variant-numeric: tabular-nums }
.best { font-weight: 700 }
.dim { fill: #59636e; font-size: 12px }
.back { fill: #ffffff }
.row { fill: none }
.ours { fill: #0969da; fill-opacity: 0.1 }
@media (prefers-color-scheme: dark) {
  text { fill: #f0f6fc }
  .back { fill: #0d1117 }
  .dim { fill: #9198a1 }
  .ours { fill: #4493f8; fill-opacity: 0.18 }
}
</style>
<rect width="740" height="${height}" rx="6" class="back"/>
${tables}
<text x="16" y="${height - 12}" class="dim">${date} · ${machine}</text>
</svg>
`;

const markdown = `# Benchmark of ${date}

Build times. Written every week by
[benchmark.yml](../../blob/main/.github/workflows/benchmark.yml); do not edit.

${sites
  .map(
    ({ title, rows, best, next }) => `## ${title}

| | ${Object.values(COLUMNS).join(" | ")} | First build, next to ours |
|---|--:|--:|--:|--:|
${rows
  .map(({ name, version, ours, times }) => {
    const cells = times.map((time, i) => (time === best[i] ? `**${shown(time)}**` : shown(time)));
    return `| ${ours ? `**${name}**` : name} ${version} | ${cells.join(" | ")} | ${next({ times })} |`;
  })
  .join("\n")}
`,
  )
  .join("\n")}
${machine}. Machines differ from one week to the next: compare the tools with each
other, not with last week. All results are in [history.jsonl](./history.jsonl).
`;

writeFileSync(join(folder, "results.svg"), svg);
writeFileSync(join(folder, "README.md"), markdown);
const history = {
  date,
  machine,
  sites: sites.map(({ title, rows }) => ({
    title,
    tools: rows.map(({ name, version, times }) => ({ name, version, times })),
  })),
};
appendFileSync(join(folder, "history.jsonl"), `${JSON.stringify(history)}\n`);
