// sizes.h: a large image in Markdown gets `srcset` and `sizes`, with which a
// browser takes the smallest of its versions that is sharp on that screen.
// pictures.h makes them. Included by plumelet.c, before plan.h.
//
// `sizes` ends at the image's own width: without it, the image would be as wide as
// the window where a stylesheet leaves it alone. So no page looks any different.
#pragma once

static Names sized_paths; static List sized_sets, sized_attributes; // of each path: what is in srcset; and all to add
static int image_width, image_dimensions; // site.json: the widest that images are shown; whether to add width and height

static void add_sized(Str path, Str set, int width, int height) {
  int shown = image_width && image_width < width ? image_width : width;
  Str sizes = set.n ? text(" srcset=\"%.*s\" sizes=\"(min-width: %dpx) %dpx, 100vw\"", ARG(set), shown, shown) : S("");
  if (image_dimensions) sizes = text("%.*s width=\"%d\" height=\"%d\"", ARG(sizes), width, height);
  if (sizes.n && found_in(&sized_paths, path) < 0) add_name(&sized_paths, path), push(&sized_sets, set), push(&sized_attributes, sizes);
}

static Str srcset_of(Str asset) {
  int at = found_in(&asset_names, asset);
  if (at >= 0) at = found_in(&sized_paths, asset_paths.items[at]);
  return at >= 0 ? sized_sets.items[at] : S("");
}

static int has_attribute(Str tag, Str name) { // `name`: with the space before it
  for (const char *at; tag.n && (at = find_text(tag.p, tag.n, name.p, name.n)); tag = from(tag, at + 1 - tag.p)) {
    size_t after = at + name.n - tag.p;
    if (after < tag.n && strchr("= >\n", tag.p[after])) return 1;
  }
  return 0;
}

// Puts them after the address of each image. As change_code(): `shifts` tell where
// the rest went, and `out` is for the old text.
static int change_images(Buf *html, Str key, Buf *out, Shift **shifts, size_t *shift_count, size_t *shift_room) {
  const char *p = html->p, *end = p + html->n, *kept = p;
  *shift_count = 0, out->n = 0;
  while (sized_paths.list.count && (p = find_text(p, end - p, "<img ", 5))) {
    const char *start = p, *src = NULL, *close = p;
    char quote = 0;
    for (; close < end && (quote || *close != '>'); close++) {
      if (quote ? *close == quote : *close == '"' || *close == '\'') quote = quote ? 0 : *close;
      if (!src && !quote && end - close > 6 && !memcmp(close, " src=\"", 6)) src = close + 6;
    }
    p = close;
    Str tag = {start, close - start};
    const char *stop = src ? memchr(src, '"', close - src) : NULL;
    if (!stop || has_attribute(tag, S(" srcset")) || has_attribute(tag, S(" sizes"))) continue;
    Str link = decoded((Str){src, stop - src});
    if (!starts(link, S("/assets/"))) {
      Str folder = key;
      while (folder.n && folder.p[folder.n - 1] != '/') folder.n--;
      link = GLUE(S("/pages/"), joined(starts(link, S("/")) ? S("") : folder, link));
    }
    int at = found_in(&asset_names, link);
    if (at >= 0) at = found_in(&sized_paths, asset_paths.items[at]);
    if (at < 0) continue;
    Str more = sized_attributes.items[at];
    if (image_dimensions && (has_attribute(tag, S(" width")) || has_attribute(tag, S(" height")) || has_attribute(tag, S(" style")))) {
      more.n = (const char *)find_text(more.p, more.n, " width=\"", 8) - more.p;
    }
    if (!more.n) continue;
    add(out, (Str){kept, stop + 1 - kept}), add(out, more);
    kept = stop + 1;
    if (*shift_count == *shift_room) *shifts = realloc(*shifts, (*shift_room = *shift_room * 2 + 16) * sizeof(Shift));
    (*shifts)[(*shift_count)++] = (Shift){kept - html->p, out->n - (kept - html->p)};
  }
  if (!*shift_count) return 0;
  add(out, (Str){kept, end - kept});
  reserve(out, 1);
  Buf swap = *html;
  *html = *out, *out = swap;
  return 1;
}
