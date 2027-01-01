const $ = (selector, from = document) => from.querySelector(selector);
const all = (selector, from = document) => [...from.querySelectorAll(selector)];
const root = document.documentElement;

// Light or dark: as the system, until someone chooses
$(".theme").onclick = () => {
  const isDark = root.dataset.theme ? root.dataset.theme === "dark" : matchMedia("(prefers-color-scheme: dark)").matches;
  root.dataset.theme = localStorage.theme = isDark ? "light" : "dark";
};

$(".menu").onclick = (event) => {
  event.currentTarget.ariaExpanded = root.classList.toggle("open");
};
$("#pages [aria-current]")?.scrollIntoView({ block: "nearest" });

// The part that is being read, in the table of contents
const links = new Map(all(".toc a").map((link) => [decodeURIComponent(link.hash.slice(1)), link]));
const watcher = new IntersectionObserver(
  (entries) => {
    const entry = entries.find((entry) => entry.isIntersecting);
    if (!entry) return;
    for (const link of links.values()) link.classList.toggle("here", link === links.get(entry.target.id));
  },
  { rootMargin: "-60px 0px -70% 0px" },
);
for (const id of links.keys()) watcher.observe(document.getElementById(id));

for (const code of all("pre > code")) {
  const button = document.createElement("button");
  button.ariaLabel = "Copy";
  button.innerHTML = '<svg viewBox="0 0 20 20"><path d="M7 7h9v10H7zM13 7V3H4v10h3"/></svg>';
  button.onclick = async () => {
    await navigator.clipboard.writeText(code.textContent.trimEnd());
    button.innerHTML = '<svg viewBox="0 0 20 20"><path d="M4 11l4 4 8-9"/></svg>';
  };
  code.parentElement.append(button);
}

// Search: its index is only fetched when somebody searches
const dialog = $("dialog");
const input = $("input", dialog);
let index;
const open = () => {
  dialog.showModal();
  input.select();
  index ??= fetch(`/search-${root.lang}.json`)
    .then((response) => response.json())
    .then((pages) =>
      pages.flatMap(({ path, title, parts }) =>
        parts.map(([id, heading, text], i) => ({ href: i && id ? `${path}#${id}` : path, title, heading: heading || title, text })),
      ),
    );
};
$(".find").onclick = open;
addEventListener("keydown", (event) => {
  const isShortcut = event.key === "/" || (event.key === "k" && (event.ctrlKey || event.metaKey));
  if (!isShortcut || dialog.open || event.target.matches("input, textarea")) return;
  event.preventDefault();
  open();
});
dialog.onclick = (event) => (event.target === dialog || event.target.closest("a")) && dialog.close();

// Text with the words that were searched in <mark>
const marked = (text, pattern) =>
  text.split(pattern).map((part, i) => {
    if (i % 2 === 0) return part;
    const mark = document.createElement("mark");
    mark.textContent = part;
    return mark;
  });
input.oninput = async () => {
  const words = input.value.toLowerCase().split(/\s+/).filter(Boolean);
  const entries = await index;
  const found = [];
  for (const entry of words.length ? entries : []) {
    const heading = entry.heading.toLowerCase();
    const whole = `${heading} ${entry.title} ${entry.text}`.toLowerCase();
    if (!words.every((word) => whole.includes(word))) continue;
    found.push([words.filter((word) => heading.includes(word)).length, entry]);
  }
  found.sort(([a], [b]) => b - a);
  const pattern = new RegExp(`(${words.map((word) => word.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")).join("|")})`, "i");
  $("[role]", dialog).textContent = words.length && !found.length ? dialog.dataset.none : "";
  $("ol", dialog).replaceChildren(
    ...found.slice(0, 30).map(([, { href, title, heading, text }]) => {
      const near = text.search(pattern) - 40;
      const at = near > 0 ? text.indexOf(" ", near) + 1 : 0;
      const item = document.createElement("li");
      const link = document.createElement("a");
      link.href = href;
      for (const [tag, content] of [["b", heading], ["small", title], ["span", text.slice(at, at + 160)]]) {
        const element = document.createElement(tag);
        element.append(...marked(content, pattern));
        link.append(element);
      }
      item.append(link);
      return item;
    }),
  );
};
// Enter opens the first, and arrows go through them
dialog.onkeydown = (event) => {
  const list = all("ol a", dialog);
  const now = list.indexOf(document.activeElement);
  if (event.key === "Enter" && event.target === input) {
    event.preventDefault();
    list[0]?.click();
  } else if (event.key === "ArrowDown" || event.key === "ArrowUp") {
    event.preventDefault();
    (list[now + (event.key === "ArrowDown" ? 1 : -1)] ?? (now < 1 ? input : list[now])).focus();
  }
};
