// drafts.h: a page with `draft: true` is only there in `plumelet dev`. For a build
// its file is as good as gone: no page, and nothing that lists or finds it.
// Included by plumelet.c, after the frontmatter.
//
// To look for drafts in all files first would take every build time. So DRAFTS
// keeps those that were found: a line for each, with its file and its stamp. A
// build that finds another one while it makes pages starts again without it.
#define DRAFTS ".plumelet/drafts"

static Names drafts; static List draft_stamps; // of each, as in DRAFTS
static int draft_found;
static pthread_mutex_t draft_lock = PTHREAD_MUTEX_INITIALIZER;

static int is_draft(Fields *fields) {
  Str s = field(fields, S("draft"));
  return s.n == 4 && !strncasecmp(s.p, "true", 4);
}

static void add_draft(Str file, uint64_t stamp) { // from any thread
  pthread_mutex_lock(&draft_lock);
  Str is = text("%016llx", (unsigned long long)stamp);
  int at = found_in(&drafts, file);
  if (at < 0) add_name(&drafts, GLUE(file)), push(&draft_stamps, is);
  else draft_stamps.items[at] = is;
  draft_found |= at < 0;
  pthread_mutex_unlock(&draft_lock);
}

static void read_drafts(void) { // those that still are
  Buf old = {0};
  read_into(&old, DRAFTS, 0);
  for (Str rest = as_str(old); rest.n;) {
    Str line = next_line(&rest);
    if (line.n < 18) continue;
    Str file = {line.p, line.n - 17}, was = from(line, line.n - 16);
    Buf b = {0};
    Look look = look_at(GLUE(S("src/pages/"), file).p);
    if (!look.stamp) continue;
    if (!same(was, text("%016llx", (unsigned long long)look.stamp))) {
      Fields fields = {0};
      if (!read_and_look(&b, GLUE(S("src/pages/"), file).p, 0, &look)) continue;
      unix_lines(&b);
      read_fields(as_str(b), &fields, file);
      if (!is_draft(&fields)) continue;
    }
    add_draft(file, look.stamp);
  }
  draft_found = 0;
}

static void write_drafts(void) {
  List lines = {0};
  for (size_t i = 0; i < drafts.list.count; i++) push(&lines, GLUE(drafts.list.items[i], S("\t"), draft_stamps.items[i], S("\n")));
  sort_texts(&lines);
  Str now = glue(lines.items, lines.count);
  Buf old = {0};
  if (!read_into(&old, DRAFTS, 0) || !same(as_str(old), now)) write_file(DRAFTS, now);
}

// This program once more, in the same folder. `start`: when the first one did.
#define AGAIN "PLUMELET_AGAIN"
static void build_again(const struct timespec *start) {
  int times = getenv(AGAIN) ? atoi(getenv(AGAIN)) : 0;
  if (times > 9) fail("src/pages changes all the time");
  setenv(AGAIN, text("%d %lld %ld", times + 1, (long long)start->tv_sec, start->tv_nsec).p, 1);
  fflush(stdout);
  char path[4096] = "/proc/self/exe";
#ifdef __APPLE__
  _NSGetExecutablePath(path, &(uint32_t){sizeof(path)});
#endif
  execl(path, "plumelet", make_all ? "--all" : NULL, NULL);
  fail("%s: %s", path, strerror(errno));
}
static void started_before(struct timespec *start) {
  long long seconds;
  long rest;
  if (!is_dev && getenv(AGAIN) && sscanf(getenv(AGAIN), "%*d %lld %ld", &seconds, &rest) == 2) *start = (struct timespec){seconds, rest};
}
