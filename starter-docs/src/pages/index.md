# Start here

This is a documentation site with a menu, a search, a table of contents and a dark mode. Each page is a Markdown file in `src/pages`.

```bash
plumelet dev        # shows the site, and each change to it
plumelet            # makes it, in dist/
```

## Make it yours

1. Put the name of your site in `src/data/en.json`, and its address in `site.json`.
2. Write a page: [Pages and navigation](writing/pages.md).
3. Change the colours at the top of `src/assets/css/site.css`.

## Put it online

Copy `dist/` to any web server. Each page is a folder with an `index.html`, so the server needs no settings.
