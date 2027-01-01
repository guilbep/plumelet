// node --test test/browser.mjs: what a visitor and a writer see, in Chrome: the site of
// `plumelet new --docs`, and `plumelet dev` while files change. CHROME: another browser.
import assert from "node:assert/strict";
import { spawn, spawnSync } from "node:child_process";
import { mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { after, before, test } from "node:test";
import { fileURLToPath } from "node:url";
import { chromium } from "playwright-core";

const root = dirname(dirname(fileURLToPath(import.meta.url)));
const program = resolve(process.env.PLUMELET ?? join(root, "build/plumelet"));
const work = mkdtempSync(join(tmpdir(), "plumelet-browser-"));
const servers = [];
let browser, preview, dev;

const serve = (command, dir) =>
  new Promise((done, fail) => {
    const server = spawn(program, [command, dir, "--port", "0"]);
    servers.push(server);
    let out = "";
    server.stdout.on("data", (data) => {
      out += data;
      const url = /http:\/\/[^\s/]+/.exec(out)?.[0];
      if (url) done(url);
    });
    server.on("exit", () => fail(new Error(out)));
  });
const make = (name) => {
  const dir = join(work, name);
  const made = spawnSync(program, ["new", dir, "--docs"], { encoding: "utf8" });
  assert.equal(made.status, 0, made.stderr);
  const built = spawnSync(program, [dir], { encoding: "utf8" });
  assert.equal(built.status, 0, built.stderr);
  return dir;
};
before(async () => {
  browser = await chromium.launch(
    process.env.CHROME ? { executablePath: process.env.CHROME } : { channel: "chrome" },
  );
  preview = await serve("preview", make("site"));
  dev = await serve("dev", make("dev"));
});
after(async () => {
  await browser?.close();
  for (const server of servers) server.kill();
  rmSync(work, { recursive: true, force: true });
});

// A page where nothing may go wrong: an error, or a file that is not there
const open = async (t, url, options = {}) => {
  const context = await browser.newContext({ viewport: { width: 1280, height: 800 }, ...options });
  const page = await context.newPage();
  page.setDefaultTimeout(10000);
  const wrong = [];
  page.on("pageerror", (error) => wrong.push(error.message));
  page.on("console", (message) => message.type() === "error" && wrong.push(message.text()));
  page.on("response", (answer) => answer.status() >= 400 && wrong.push(answer.url()));
  t.after(async () => {
    await context.close();
    assert.deepEqual(wrong, []);
  });
  await page.goto(url);
  return page;
};
const pages = () =>
  readdirSync(join(work, "site/dist"), { recursive: true })
    .filter((name) => name.endsWith("index.html"))
    .map((name) => `/${name.replaceAll("\\", "/").slice(0, -"index.html".length)}`);

test("each page has its menu and text, on a desktop and a phone", async (t) => {
  for (const viewport of [
    { width: 1280, height: 800 },
    { width: 390, height: 844 },
  ]) {
    const page = await open(t, preview, { viewport });
    assert.ok(pages().length >= 4);
    for (const path of pages()) {
      await page.goto(preview + path);
      assert.ok(await page.locator("h1").isVisible(), path);
      assert.equal(await page.locator("#pages [aria-current]").count(), 1, path);
      const wider = await page.evaluate(
        () => document.documentElement.scrollWidth - document.documentElement.clientWidth,
      );
      assert.equal(wider, 0, `${path} at ${viewport.width} px is ${wider} px too wide`);
    }
  }
});

test("links go to the next page and back", async (t) => {
  const page = await open(t, preview);
  const title = await page.title();
  await page.locator("a[rel=next]").click();
  await page.waitForFunction((old) => document.title !== old, title);
  await page.locator("a[rel=prev]").click();
  await page.waitForFunction((old) => document.title === old, title);
});

test("search finds a page, with the keyboard alone", async (t) => {
  const page = await open(t, preview);
  await page.keyboard.press("/");
  const input = page.locator("dialog input");
  await input.fill("zzzz");
  await page.locator("dialog [role=status]:not(:empty)").waitFor();
  await input.fill("highlight");
  await page.locator("dialog ol mark").first().waitFor();
  const href = await page.locator("dialog ol a").first().getAttribute("href");
  await page.keyboard.press("Enter");
  await page.waitForURL(preview + href);
  await page.keyboard.press("Control+k");
  assert.ok(await page.locator("dialog").isVisible());
  await page.keyboard.press("Escape");
  assert.ok(!(await page.locator("dialog").isVisible()));
});

test("light and dark: as the system, or as chosen, also on the next page", async (t) => {
  const page = await open(t, preview, { colorScheme: "dark" });
  const back = () => page.evaluate(() => getComputedStyle(document.body).backgroundColor);
  const dark = await back();
  await page.locator(".theme").click();
  const light = await back();
  assert.notEqual(light, dark);
  await page.locator("a[rel=next]").click();
  await page.waitForLoadState();
  assert.equal(await back(), light);
});

test("the menu opens on a phone", async (t) => {
  const page = await open(t, preview, { viewport: { width: 390, height: 844 } });
  const link = page.locator("#pages a").last();
  assert.ok(!(await link.isVisible()));
  await page.locator(".menu").click();
  assert.equal(await page.locator(".menu").getAttribute("aria-expanded"), "true");
  await link.click();
  await page.waitForURL((url) => url.pathname !== "/");
});

test("code can be copied", async (t) => {
  const page = await open(t, `${preview}/writing/pages/`, {
    permissions: ["clipboard-read", "clipboard-write"],
  });
  const block = page.locator("pre:has(> code)").first();
  await block.hover();
  await block.locator("button").click();
  const copied = await page.evaluate(() => navigator.clipboard.readText());
  assert.equal(copied, (await block.locator("code").textContent()).trimEnd());
});

test("texts of a diagram are in their boxes, in this font too", async (t) => {
  const page = await open(t, `${preview}/writing/pages/`);
  const boxes = await page.locator(".diagram svg").evaluateAll((all) =>
    all.flatMap((svg) => {
      const frame = svg.getBoundingClientRect();
      return [...svg.querySelectorAll("text")].map((text) => {
        const box = text.getBoundingClientRect();
        return {
          text: text.textContent,
          seen: box.width > 0 && box.height > 0,
          inside:
            box.left >= frame.left &&
            box.right <= frame.right &&
            box.top >= frame.top &&
            box.bottom <= frame.bottom,
        };
      });
    }),
  );
  assert.ok(boxes.length > 2);
  for (const box of boxes) assert.ok(box.seen && box.inside, box.text);
});

test("dev: styles change in the open page, a text loads it again, a mistake is shown", async (t) => {
  const page = await open(t, dev);
  const change = (name, edit) => {
    const file = join(work, "dev/src", name);
    writeFileSync(file, edit(readFileSync(file, "utf8")));
  };
  await page.evaluate(() => (window.isSame = true));
  // Until the page listens for changes
  await page.waitForFunction(() => performance.getEntriesByType("resource").length > 0);
  await page.waitForTimeout(300);
  change("assets/css/site.css", (css) => `${css}\nh1 { color: rgb(1, 2, 3) !important }\n`);
  await page.waitForFunction(
    () => getComputedStyle(document.querySelector("h1")).color === "rgb(1, 2, 3)",
  );
  assert.ok(await page.evaluate(() => window.isSame), "a style loads the page again");

  change("pages/index.md", (text) => `${text}\nA new sentence.\n`);
  await page.getByText("A new sentence.").waitFor();
  await page.waitForTimeout(300);

  change("layouts/main.html", (text) => `${text}{{ nothing }}`);
  await page.locator("#site-error").waitFor();
  assert.match(await page.locator("#site-error").textContent(), /main\.html.*nothing/);
  change("layouts/main.html", (text) => text.replace("{{ nothing }}", ""));
  await page.locator("#site-error").waitFor({ state: "detached" });
});
