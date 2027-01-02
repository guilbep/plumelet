// tags.h: a page for each tag. `tags: [a, b]` in the frontmatter of Markdown pages
// gives them tags, and src/pages/tags/[tag].html is the template of their pages:
//
//   <h1>{{ tag }}</h1> {{ each p in tagged tag }}<a href="{{ p.path }}">{{ p.title }}</a>{{ end }}
//
// Each tag then is a page as the others: in sitemaps, in each language that has it.
// Included by plumelet.c, after the lists of pages.
//
// Which pages there are is known before one is made. So that not all files are read
// for that each time, PAGE_TAGS has a line for each of them: whether it is a draft, its
// name, its tags and its stamp. Without such a template nothing of this is done.
#define PAGE_TAGS ".plumelet/tags"

typedef struct { Str key, title, file; size_t count, last; Items items; } Tag; // `file`: the first page that has it; `last`: the last one, + 1
typedef struct { Names keys; Tag *tags; size_t room; int is_read; } Tags;
static Tags tags[LOCALES];
static Page tag_page; // the template: its key ends with [tag]
static Str tag_folder; // where its pages are: "tags/"
static List tag_problems;

static void tag_problem(Str what) { // once, and not for each language
  for (size_t i = 0; i < tag_problems.count; i++) if (same(tag_problems.items[i], what)) return;
  push(&tag_problems, what);
}

static int next_tag(Str *rest, Str *tag) { // of `a, b`
  while (rest->n) {
    const char *comma = memchr(rest->p, ',', rest->n);
    *tag = trim((Str){rest->p, comma ? (size_t)(comma - rest->p) : rest->n});
    *rest = from(*rest, comma ? comma + 1 - rest->p : rest->n);
    if (tag->n) return 1;
  }
  return 0;
}

// For its address, as the id of a heading. But C++ and C# are not C, nor is Node.js nodejs
static Str key_of_tag(Str tag) {
  Buf b = {0};
  for (size_t i = 0; i < tag.n; i++) {
    char c = tag.p[i];
    if (c == '+') add(&b, S("plus"));
    else if (c == '#' && i) add(&b, S("sharp"));
    else if (c == '<' || c == '&') add_char(&b, '-');
    else add_char(&b, strchr("./\\\t", c) ? ' ' : c);
  }
  char *key = alloc(b.n * 4 + 8);
  size_t n = b.n ? md_slug(b.p, b.n, key) : 0;
  while (n && *key == '-') key++, n--;
  while (n && key[n - 1] == '-') n--;
  return (Str){key, n};
}

typedef struct { size_t at; int l; Str tags; uint64_t stamp; int is_draft; } Tagged; // one file
typedef struct { Tagged *files; Names names; Str *lines; } Tagging;
static void read_tags_of(void *with, size_t i) {
  Tagging *all = with;
  Tagged *one = &all->files[i];
  Str file = pages[one->at].file[one->l], path = GLUE(S("src/pages/"), file);
  int at = found_in(&all->names, file);
  Look look = {0};
  if (at >= 0) {
    Str line = all->lines[at];
    uint64_t was = take_stamp(&line);
    if (!as_before(S("src/pages/"), file)) look = look_at(path.p);
    else look.stamp = was;
    if (was && look.stamp == was) {
      one->stamp = was, one->is_draft = *line.p == 'd', one->tags = from(line, file.n + 3);
      return;
    }
  }
  static PER_THREAD Buf b;
  static PER_THREAD Fields fields;
  b.n = 0;
  if (!read_and_look(&b, path.p, 0, &look)) return;
  unix_lines(&b);
  read_fields(as_str(b), &fields, file);
  one->stamp = look.stamp, one->is_draft = is_draft(&fields);
  Str found = field(&fields, S("tags"));
  char *flat = zero_ended(found);
  for (size_t k = 0; k < found.n; k++) if (blank(flat[k])) flat[k] = ' ';
  one->tags = (Str){flat, found.n};
}

static void add_tags(size_t at, int l, Str names) {
  Tags *all = &tags[l];
  for (Str name; next_tag(&names, &name);) {
    Str key = key_of_tag(name), file = pages[at].file[l];
    if (!key.n) { tag_problem(text("the tag \"%.*s\" has nothing for an address: in %.*s", ARG(name), ARG(file))); continue; }
    int i = found_in(&all->keys, key);
    if (i < 0) {
      i = all->keys.list.count;
      add_name(&all->keys, key);
      if ((size_t)i == all->room) all->tags = realloc(all->tags, (all->room = all->room * 2 + 64) * sizeof(Tag));
      all->tags[i] = (Tag){.key = key, .title = name, .file = file};
    }
    Tag *tag = &all->tags[i];
    if (tag->last == at + 1) continue; // twice in one page
    tag->last = at + 1, tag->count++;
    if (!same(tag->title, name)) tag_problem(text("the tags \"%.*s\" in %.*s and \"%.*s\" in %.*s have the same address, and so one page", ARG(tag->title), ARG(tag->file), ARG(name), ARG(file)));
  }
}

static void load_tags(void) {
  int template = -1;
  for (size_t i = 0; i < page_count; i++) {
    if (!same(pages[i].key, S("[tag]")) && !ends(pages[i].key, S("/[tag]"))) continue;
    if (template >= 0) fail("src/pages has two templates for tags: %.*s and %.*s", ARG(pages[template].key), ARG(pages[i].key));
    template = i;
  }
  if (template < 0) return;
  tag_page = pages[template];
  tag_folder = (Str){tag_page.key.p, tag_page.key.n - 5};
  for (int l = 0; l < locale_count; l++) if (tag_page.markdown[l]) fail("src/pages/%.*s has to be .html: it is a template", ARG(tag_page.file[l]));

  Buf old = {0};
  read_into(&old, PAGE_TAGS, 0);
  Tagging all = {.files = alloc((page_count * locale_count + 1) * sizeof(Tagged))};
  List lines = {0}, now = {0};
  for (Str rest = as_str(old); rest.n;) {
    Str line = next_line(&rest), name = line.n > 2 ? from(line, 2) : S("");
    const char *tab = name.n ? memchr(name.p, '\t', name.n) : NULL;
    if (tab) add_name(&all.names, (Str){name.p, tab - name.p}), push(&lines, line);
  }
  all.lines = lines.items;
  size_t count = 0;
  for (size_t i = 0; i < page_count; i++) {
    for (int l = 0; l < locale_count; l++) {
      int first = 0;
      while (!same(pages[i].file[first], pages[i].file[l])) first++;
      if (first == l && pages[i].markdown[l] && pages[i].file[l].n) all.files[count++] = (Tagged){.at = i, .l = l};
    }
  }
  in_parallel(count, 32, read_tags_of, &all);
  for (size_t i = 0; i < count; i++) {
    Tagged *one = &all.files[i];
    Page *page = &pages[one->at];
    Str file = page->file[one->l];
    if (!one->stamp) continue;
    Buf line = {0};
    add(&line, one->is_draft ? S("d ") : S("- ")), add(&line, file), add_char(&line, '\t'), add(&line, one->tags), add_stamp(&line, '\t', one->stamp), add_char(&line, '\n');
    push(&now, as_str(line));
    if (one->is_draft) add_draft(file, one->stamp);
    for (int l = one->l; l < locale_count; l++) if (page->path[l].n && same(page->file[l], file)) add_tags(one->at, l, one->tags);
  }
  Str lines_now = glue(now.items, now.count);
  if (!same(lines_now, as_str(old))) write_file(PAGE_TAGS, lines_now);

  // The template is no page itself
  Page *page = &pages[template];
  page->hidden = page->is_listed = 1;
  Str *file = alloc(2 * locale_count * sizeof(Str)), *path = file + locale_count;
  for (int l = 0; l < locale_count; l++) file[l] = page->file[l], path[l] = page->path[l], page->file[l] = page->path[l] = (Str){0};
  tag_page.file = file, tag_page.path = path;
  for (int l = 0; l < locale_count; l++) {
    if (!path[l].n || !file[l].n) continue;
    for (size_t i = 0; i < tags[l].keys.list.count; i++) {
      page = page_with(GLUE(tag_folder, tags[l].tags[i].key));
      if (page->file[l].n) continue; // written by hand
      page->file[l] = file[l], page->is_listed = 1;
      if (!page->priority.n) page->priority = tag_page.priority;
      if (!page->path[l].n) page->path[l] = replace_all(path[l], S("[tag]"), tags[l].tags[i].key);
    }
  }
}

static Tag *find_tag(int l, Str key) {
  int at = found_in(&tags[l].keys, key);
  return at < 0 ? NULL : &tags[l].tags[at];
}
// The tag that a page is for, when the template makes it
static Tag *tag_of(Page *page, int l) {
  return tag_page.key.n && same(page->file[l], tag_page.file[l]) ? find_tag(l, from(page->key, tag_folder.n)) : NULL;
}
static void need_tags(const char *file) {
  if (!tag_page.key.n) fail("%s: there is no src/pages/tags/[tag].html, the template for the page of each tag: `plumelet help templates`", file);
}

static Item item_of_tag(Tag *tag, int l) {
  Page *page = find_page(GLUE(tag_folder, tag->key));
  Item item = {.title = tag->title, .path = page ? address(page, l) : S(""), .key = tag->key};
  add_field(&item.data, S("count"), text("%zu", tag->count));
  return item;
}
static int by_key(const void *a, const void *b) { return compare(((Item *)a)->key, ((Item *)b)->key); }
static Items all_tags(int l) {
  Items list = {alloc((tags[l].keys.list.count + 1) * sizeof(Item)), tags[l].keys.list.count};
  for (size_t i = 0; i < list.count; i++) list.items[i] = item_of_tag(&tags[l].tags[i], l);
  if (list.count) qsort(list.items, list.count, sizeof(Item), by_key);
  return list;
}
static Items tags_in(Str names, int l) { // `a, b`, as written
  size_t room = 1;
  for (size_t i = 0; i < names.n; i++) room += names.p[i] == ',';
  Items list = {alloc(room * sizeof(Item)), 0};
  for (Str name; next_tag(&names, &name);) {
    Tag *tag = find_tag(l, key_of_tag(name));
    int is_there = !tag;
    for (size_t i = 0; i < list.count && !is_there; i++) is_there = same(list.items[i].key, tag->key);
    if (!is_there) list.items[list.count] = item_of_tag(tag, l), list.items[list.count++].title = name;
  }
  return list;
}

// The pages with a tag, the newest first. All are read once, for all tags.
static Items tagged_pages(int l, Str name) {
  pthread_mutex_lock(&lists_lock);
  if (!tags[l].is_read) {
    Listed list = {.l = l, .pages = alloc((page_count + 1) * sizeof(Page *))};
    for (size_t i = 0; i < page_count; i++) if (pages[i].markdown[l] && pages[i].file[l].n && pages[i].path[l].n) list.pages[list.items.count++] = &pages[i];
    list.items.items = alloc((list.items.count + 1) * sizeof(Item));
    in_parallel(list.items.count, 32, read_item, &list);
    qsort(list.items.items, list.items.count, sizeof(Item), by_date);
    for (size_t i = 0; i < list.items.count; i++) {
      Item *item = &list.items.items[i];
      Str names = field(&item->data, S("tags"));
      for (Str one; next_tag(&names, &one);) {
        Tag *tag = find_tag(l, key_of_tag(one));
        if (!tag || (tag->items.count && same(tag->items.items[tag->items.count - 1].key, item->key))) continue;
        if (!tag->items.items) tag->items.items = alloc((tag->count + 1) * sizeof(Item));
        if (tag->items.count < tag->count) tag->items.items[tag->items.count++] = *item;
      }
    }
    tags[l].is_read = 1;
  }
  pthread_mutex_unlock(&lists_lock);
  Tag *tag = find_tag(l, key_of_tag(name));
  return tag ? tag->items : (Items){0};
}

// {{ raw tags }}: links to the tags of this page
static Str tag_links(Fields *fields, int l) {
  Str names = field(fields, S("tags"));
  if (!names.n) return S("");
  Items list = tags_in(names, l);
  Buf b = {0};
  for (size_t i = 0; i < list.count; i++) {
    add(&b, i ? S(" <a href=\"") : S("<a href=\"")), add_escaped(&b, list.items[i].path), add(&b, S("\" rel=\"tag\">"));
    add_escaped(&b, list.items[i].title), add(&b, S("</a>"));
  }
  return as_str(b);
}
