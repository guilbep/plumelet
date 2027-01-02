---
order: 1
---

# Pages and navigation

## A new page

Create `src/pages/writing/first.md`, with a title:

```markdown
# My first page
```

Its address is `/writing/first/`, and it is in the menu. Each folder is a section there, and a folder in a folder a smaller one.

The order is by name. To have a page earlier, give it a number in its first lines. This page has:

```yaml
---
order: 1
---
```

A section has the name of its folder, or the title of the page `index.md` in it. To write the menu yourself, list the pages in `routes.config.json`.

## Links and images

Link to the file, as in your editor: `[Settings](../reference/settings.md)` becomes [Settings](../reference/settings.md). The build reports a link that leads nowhere.

Images can be next to the page: `![A plan](plan.png)`. They become smaller, and WebP.

## Diagrams

A flowchart in Mermaid's language becomes a picture when the site is built:

```mermaid
graph LR
  a[Write] --> b[Build] --> c{Right?}
  c -->|yes| d([Online])
  c -->|no| a
```

## A page that moved

Keep the old address working, in `site.json`:

```json
{ "redirects": { "/old/page/": "/writing/pages/" } }
```
