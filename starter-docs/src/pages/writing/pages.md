# Pages and navigation

## A new page

Create `src/pages/writing/first.md`. Its address is `/writing/first/`. To have it in the menu, add it to `routes.config.json`:

```json
{
  "section": "Writing",
  "pages": [{ "key": "writing/first", "title": "My first page" }]
}
```

The order there is the order of the menu, and of the links at the end of each page. A section can have sections, one level deep.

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
