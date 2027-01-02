// briefs.h: of each Markdown page what has to be known before one is made: its
// title and its place, for a menu from folders, and its tags. Included by plumelet.c.
//
// So that not all files are read for that each time, BRIEFS has a line for each:
// whether it is a draft, its name, its order, title and tags, and its stamp. A site
// with neither such a menu nor a page for each tag does without.
#define BRIEFS ".plumelet/briefs"

typedef struct { Str order, title, tags; uint64_t stamp; int is_draft; } Brief;
static Names brief_names; // files in src/pages
static Brief *briefs;
typedef struct { Names names; Str *lines; } OldBriefs;

static Str on_one_line(Str s) {
  char *flat = zero_ended(s);
  for (size_t i = 0; i < s.n; i++) if (blank(flat[i])) flat[i] = ' ';
  return (Str){flat, s.n};
}
static Str up_to_tab(Str *line) {
  const char *tab = line->n ? memchr(line->p, '\t', line->n) : NULL;
  Str part = {line->p, tab ? (size_t)(tab - line->p) : line->n};
  *line = from(*line, part.n + (tab != NULL));
  return part;
}
static void read_brief(void *with, size_t i) {
  OldBriefs *old = with;
  Brief *brief = &briefs[i];
  Str file = brief_names.list.items[i], path = GLUE(S("src/pages/"), file);
  int at = found_in(&old->names, file);
  Look look = {0};
  if (at >= 0) {
    Str line = old->lines[at];
    uint64_t was = take_stamp(&line);
    if (!as_before(S("src/pages/"), file)) look = look_at(path.p);
    else look.stamp = was;
    if (was && look.stamp == was) {
      *brief = (Brief){.stamp = was, .is_draft = *line.p == 'd'};
      up_to_tab(&line), brief->order = up_to_tab(&line), brief->title = up_to_tab(&line), brief->tags = line;
      return;
    }
  }
  static PER_THREAD Buf b;
  static PER_THREAD Fields fields;
  b.n = 0;
  if (!read_and_look(&b, path.p, 0, &look)) return;
  unix_lines(&b);
  Str source = as_str(b);
  size_t start = read_fields(source, &fields, file);
  *brief = (Brief){on_one_line(field(&fields, S("order"))), on_one_line(title_of(&fields, from(source, start), S(""))),
                   on_one_line(field(&fields, S("tags"))), look.stamp, is_draft(&fields)};
}

static void load_briefs(const List *files) {
  for (size_t i = 0; i < files->count; i++) {
    Str file = files->items[i];
    if (ends(file, S(".md")) && (is_dev || found_in(&drafts, file) < 0)) add_name(&brief_names, file);
  }
  size_t count = brief_names.list.count;
  briefs = alloc((count + 1) * sizeof(Brief));
  Buf was = {0};
  read_into(&was, BRIEFS, 0);
  OldBriefs old = {0};
  List lines = {0}, now = {0};
  for (Str rest = as_str(was); rest.n;) {
    Str line = next_line(&rest), name = line.n > 2 ? from(line, 2) : S("");
    name = up_to_tab(&name);
    if (name.n) add_name(&old.names, name), push(&lines, line);
  }
  old.lines = lines.items;
  in_parallel(count, 32, read_brief, &old);
  for (size_t i = 0; i < count; i++) {
    Brief *brief = &briefs[i];
    Str file = brief_names.list.items[i], parts[] = {file, brief->order, brief->title, brief->tags};
    if (!brief->stamp) continue;
    Buf line = {0};
    add(&line, brief->is_draft ? S("d ") : S("- "));
    for (int k = 0; k < 4; k++) add(&line, parts[k]), k < 3 ? add_char(&line, '\t') : (void)0;
    add_stamp(&line, '\t', brief->stamp), add_char(&line, '\n');
    push(&now, as_str(line));
    if (brief->is_draft) add_draft(file, brief->stamp);
  }
  draft_found = 0; // in time: no page is made of it
  Str all = glue(now.items, now.count);
  if (!same(all, as_str(was))) write_file(BRIEFS, all);
}
static Brief *brief_of(Str file) {
  int at = found_in(&brief_names, file);
  return at < 0 ? NULL : &briefs[at];
}
