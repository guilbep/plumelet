// plan.h: layouts as the few pieces that do not change from page to page, with
// their text minified and their links rewritten once. Included by plumelet.c.
//
// To minify a layout before its values are known is only right if they cannot
// change how the text around them is read. So the place of each value, `if` and
// `end` is marked, and what the HTML is there (text, inside a tag, a quoted
// attribute, <title>…) has to be the same on all ways to get there, and spaces
// may not meet. When that is not certain there is no plan, or a page does not
// follow it: it is then made the plain way, whole. CHECK_PLANS does both.

typedef struct {
  enum { P_TEXT, P_PUT, P_LINK, P_BODY, P_UNLESS, P_JUMP } type;
  Str text;
  Value a, b;
  int differs, is_href, in_text, in_tag, is_raw, may_double; // in_tag: and not in quotes; may_double: starts with a space that may be one too many
  size_t to;
  struct Stretch *stretch; // starts here
} Step;
typedef struct Plan {
  Step *steps;
  size_t count;
  int locale;
  List links; // in the layout itself, to check: what it became, and as written
  int links_checked;
  Str source;  // that layout
} Plan;

// ---- What the HTML is at its end


// ---- Making a plan

static int is_untouched(Str link) { // like the start of put_link(): known without more of the link
  size_t n = 0;
  if (link.n && letter(*link.p)) {
    while (n < link.n && (letter(link.p[n]) || (link.p[n] >= '0' && link.p[n] <= '9') || strchr("+.-", link.p[n]))) n++;
  }
  return (n && n < link.n && link.p[n] == ':') || (link.n && strchr("#?", *link.p)) || starts(link, S("//")) ||
         starts(link, S("/assets/"));
}
#define MARK 2 // a character that is not in templates; then the step, in 6 letters
#define MARK_SIZE 7
static void add_mark(Buf *b, size_t step) {
  char mark[MARK_SIZE] = {MARK};
  for (int i = 1; i < MARK_SIZE; i++, step /= 16) mark[i] = 'A' + step % 16;
  add(b, (Str){mark, MARK_SIZE});
}

static void find_stretches(Plan *plan);
static Plan *make_plan(Program *program, int l, Str source) {
  size_t count = program->count;
  Op *ops = program->ops;
  Step *steps = alloc((count + 1) * sizeof(Step));
  char *marked = alloc(count + 1);
  int *place = alloc((count + 1) * sizeof(int));
  for (size_t i = 0; i < count; i++) {
    marked[i] |= ops[i].type != O_TEXT;
    if (ops[i].type == O_UNLESS || ops[i].type == O_JUMP) marked[ops[i].to] = 1;
  }
  Buf whole = {0};
  size_t known = 0;
  int bodies = 0;
  for (size_t i = 0; i <= count; i++) {
    place[i] = place_after(as_str(whole), &known);
    if (marked[i]) {
      if (place[i] == UNKNOWN) return NULL;
      add_mark(&whole, i);
    }
    if (i == count) break;
    Op *op = &ops[i];
    if (op->type == O_TEXT) {
      if (memchr(op->a.text.p, MARK, op->a.text.n)) return NULL;
      add(&whole, op->a.text);
    } else if (op->type == O_RAW) {
      // Only the page's text, and where HTML can be: it ends with a line
      if ((op->a.kind == F_TOC || op->a.kind == F_TAGS) && place[i] == IN_TEXT) continue;
      if (op->a.kind != F_BODY || op->a.text.n || place[i] != IN_TEXT) return NULL;
      add_char(&whole, '\n');
      bodies++;
    } else if (op->type == O_PUT && op->a.kind == F_BODY) {
      return NULL;
    }
  }
  if (bodies > 1) return NULL;
  for (size_t i = 0; i < count; i++) {
    if (ops[i].type == O_UNLESS && (place[i] != place[ops[i].to] || (i + 1 < count && marked[i + 1] && place[i] != place[i + 1]))) return NULL;
    if (ops[i].type == O_JUMP && place[i] != place[ops[i].to]) return NULL;
  }
  char *small = alloc(whole.n + 1);
  Str left = {small, minify_html(as_str(whole), small)};

  // Back to steps. Where something was left out, a space may follow a space
  for (size_t i = 0; i <= count; i++) {
    if (marked[i]) {
      char mark[MARK_SIZE];
      add_mark(&(Buf){mark, 0, MARK_SIZE * 4}, i);
      if (!starts(left, (Str){mark, MARK_SIZE})) return NULL;
      left = from(left, MARK_SIZE);
    }
    if (i == count) break;
    Op *op = &ops[i];
    Step *step = &steps[i];
    *step = (Step){.a = op->a, .b = op->b, .differs = op->differs, .to = op->to, .in_text = place[i] == IN_TEXT,
                    .is_raw = op->type == O_RAW, .in_tag = place[i] == IN_TAG || place[i] == AFTER_EQUALS};
    switch (op->type) {
      case O_PUT:
        step->type = P_PUT;
        break;
      case O_RAW:
        step->type = op->a.kind == F_TOC || op->a.kind == F_TAGS ? P_PUT : P_BODY;
        break;
      case O_JUMP:
      case O_UNLESS:
        step->type = op->type == O_JUMP ? P_JUMP : P_UNLESS;
        break;
      case O_TEXT: {
        const char *end = left.n ? memchr(left.p, MARK, left.n) : NULL;
        Str piece = {left.p, end ? (size_t)(end - left.p) : left.n};
        left = from(left, piece.n);
        step->type = P_TEXT;
        step->text = piece;
        step->may_double = piece.n && i && *piece.p == ' ' && place[i] == IN_TEXT;
        break;
      }
    }
  }
  if (left.n) return NULL;

  // Links
  Plan *plan = alloc(sizeof(Plan));
  *plan = (Plan){steps, count, l, {0}, 0, source};
  for (size_t i = 0; rewrite_links && i < count; i++) {
    if (steps[i].type != P_TEXT) continue;
    Str rest = steps[i].text;
    Buf out = {0};
    int is_href;
    for (const char *at; (at = next_link(rest, &is_href));) {
      add(&out, (Str){rest.p, at - rest.p});
      rest = from(rest, at - rest.p);
      const char *close = memchr(rest.p, '"', rest.n);
      Str link = {rest.p, close ? (size_t)(close - rest.p) : rest.n};
      if (has_space(link)) return NULL;
      if (close) {
        // A relative one depends on the page
        if (link.n && *link.p != '/' && !is_untouched(link)) return NULL;
        size_t start = out.n;
        put_link(&out, link, &pages[0], l, is_href);
        push(&plan->links, text("%.*s", (int)(out.n - start), out.p + start));
        push(&plan->links, link);
      } else if (!is_untouched(link)) {
        // The whole link is a value
        if (link.n || i + 2 >= count || steps[i + 1].type != P_PUT || steps[i + 2].type != P_TEXT || marked[i + 2] ||
            !starts(steps[i + 2].text, S("\""))) {
          return NULL;
        }
        steps[i + 1].type = P_LINK;
        steps[i + 1].is_href = is_href;
      } else {
        add(&out, link);
      }
      rest = from(rest, link.n);
    }
    add(&out, rest);
    steps[i].text = as_str(out);
  }
  find_stretches(plan);
  return plan;
}

// ---- Menus
//
// `{{ if item.path == page.path }}` for each of 1,000 items is a thousand questions
// for each page, to which one answer is yes. So a stretch of texts and of such tests
// is made once as if no value was ever the same. A page looks its values up, and
// only goes through the tests that are about one of them.

#define MOST_ASKED 4 // different values: page.path, nav.section…
typedef struct { size_t step, at, next, next_at; } Test; // the steps of it and of some text after it; and where both are in `text`
typedef struct Stretch {
  size_t end;
  Str text;
  Test *tests;
  int asked;
  Value values[MOST_ASKED];
  Names with[MOST_ASKED];          // what they are compared with
  struct { uint32_t *tests; size_t count, room; } *about[MOST_ASKED]; // the tests with that one, in order
} Stretch;

static Str value_of(Value *v, Now *now);
// Steps that are texts and tests. Without `now` no value is the same as another.
static void run_steps(Step *steps, size_t i, size_t end, Now *now, Buf *out) {
  for (; i < end; i++) {
    Step *step = &steps[i];
    if (step->type == P_TEXT) {
      add(out, step->may_double && (!out->n || out->p[out->n - 1] == ' ') ? from(step->text, 1) : step->text);
    } else if (step->type == P_JUMP || (now ? same(value_of(&step->a, now), value_of(&step->b, now)) : 0) == step->differs) {
      i = step->to - 1;
    }
  }
}

static int is_same_value(Value *a, Value *b) { return a->kind == b->kind && a->locale == b->locale && same(a->text, b->text); }
// Whether a test is of a value with a known text; `which`: of the values that are asked for
static int is_simple_test(Stretch *s, Step *step, int *which, Str *with) {
  if (step->type != P_UNLESS || step->differs == 2 || step->a.prefix.n || step->b.prefix.n) return 0;
  Value *value = step->a.kind == CONSTANT ? &step->b : &step->a, *other = value == &step->a ? &step->b : &step->a;
  if (value->kind == CONSTANT || value->kind == F_TAGS || other->kind != CONSTANT) return 0;
  for (*which = 0; *which < s->asked; ++*which) if (is_same_value(&s->values[*which], value)) break;
  if (*which == MOST_ASKED) return 0;
  if (*which == s->asked) s->values[s->asked++] = *value;
  *with = other->text;
  return 1;
}
static void add_test(Stretch *s, int which, Str with, uint32_t test) {
  int at = found_in(&s->with[which], with);
  if (at < 0) {
    at = s->with[which].list.count;
    add_name(&s->with[which], with);
    if (!(at & (at - 1))) s->about[which] = realloc(s->about[which], (at ? 2 * at : 1) * sizeof(**s->about));
    memset(&s->about[which][at], 0, sizeof(**s->about));
  }
  __typeof__(*s->about) about = &s->about[which][at];
  if (about->count && about->tests[about->count - 1] == test) return;
  if (about->count == about->room) about->tests = realloc(about->tests, (about->room = about->room * 2 + 1) * sizeof(uint32_t));
  about->tests[about->count++] = test;
}

// A stretch starts after a text, so that the character before it is known
static void find_stretches(Plan *plan) {
  Step *steps = plan->steps;
  size_t *jumped = alloc((plan->count + 1) * sizeof(size_t)); // from where first, + 1
  for (size_t i = 0; i < plan->count; i++) if ((steps[i].type == P_JUMP || steps[i].type == P_UNLESS) && !jumped[steps[i].to]) jumped[steps[i].to] = i + 1;
  for (size_t start = 1, i; start < plan->count; start = i + 1) {
    i = start;
    if (steps[start].type != P_UNLESS || steps[start - 1].type != P_TEXT || steps[start - 1].text.n < 2 || jumped[start]) continue;
    Stretch s = {0};
    size_t count = 0, room = 0;
    Buf out = {0};
    add_char(&out, steps[start - 1].text.p[steps[start - 1].text.n - 1]);
    while (i < plan->count && !(jumped[i] && jumped[i] <= start)) {
      size_t end = i + 1, from = i;
      if (steps[i].type == P_UNLESS) {
        int which, fits = 1;
        Str with;
        end = steps[i].to;
        for (size_t k = i; k < end && fits; k++) { // it, what is in it, and in its `else`
          fits = steps[k].type == P_TEXT || steps[k].type == P_JUMP || is_simple_test(&s, &steps[k], &which, &with);
          if (steps[k].type == P_JUMP || steps[k].type == P_UNLESS) end = steps[k].to > end ? steps[k].to : end;
        }
        if (!fits) break;
        if (count == room) s.tests = realloc(s.tests, (room = room * 2 + 16) * sizeof(Test));
        for (size_t k = i; k < end; k++) if (is_simple_test(&s, &steps[k], &which, &with)) add_test(&s, which, with, count);
        s.tests[count++] = (Test){.step = i, .at = out.n - 1};
      } else if (steps[i].type != P_TEXT) {
        break;
      }
      run_steps(steps, from, end, NULL, &out);
      // After two characters it is known again what comes before the next
      if (steps[i].type == P_TEXT && steps[i].text.n > 1) for (size_t k = count; k-- && !s.tests[k].next;) s.tests[k].next = end, s.tests[k].next_at = out.n - 1;
      i = end;
    }
    if (count < 4) continue;
    s.end = i, s.text = from(as_str(out), 1);
    for (size_t k = count; k-- && !s.tests[k].next;) s.tests[k].next = i, s.tests[k].next_at = s.text.n;
    *(steps[start].stretch = alloc(sizeof(Stretch))) = s;
  }
}
static void add_stretch(Step *steps, size_t start, Now *now, Buf *out) {
  Stretch *s = steps[start].stretch;
  const uint32_t *next[MOST_ASKED], *end[MOST_ASKED];
  for (int v = 0; v < s->asked; v++) {
    int at = found_in(&s->with[v], value_of(&s->values[v], now));
    next[v] = at < 0 ? NULL : s->about[v][at].tests, end[v] = at < 0 ? NULL : next[v] + s->about[v][at].count;
  }
  size_t at = 0, step = start; // all before is there
  for (;;) {
    int first = -1;
    for (int v = 0; v < s->asked; v++) if (next[v] < end[v] && (first < 0 || *next[v] < *next[first])) first = v;
    if (first < 0) break;
    Test *test = &s->tests[*next[first]++];
    if (test->next <= step) continue;
    if (test->step > step) add(out, (Str){s->text.p + at, test->at - at}), step = test->step;
    run_steps(steps, step, test->next, now, out);
    step = test->next, at = test->next_at;
  }
  add(out, from(s->text, at));
}

// ---- A page's text

static Str plain_html(Worker *w, Str source) {
  Text *text = &w->text;
  if (!text->has_plain) {
    text->plain.n = 0;
    reserve(&text->plain, MD_ROOM(source.n));
    text->plain.n = md_complete(w->markdown, source.p, source.n, text->plain.p);
    text->has_plain = 1;
    if (highlights || draws) change_code(&text->plain, &text->other, &text->shifts, &text->shift_count, &text->shift_room);
    if (rewrite_links) change_images(&text->plain, text->key, &text->other, &text->shifts, &text->shift_count, &text->shift_room);
  }
  return as_str(text->plain);
}

static void add_body_link(Text *text, size_t at, size_t size, int is_href) {
  if (text->count == text->room) text->links = realloc(text->links, (text->room = text->room * 2 + 16) * sizeof(struct Link));
  text->links[text->count++] = (struct Link){at, size, is_href};
}

static void shift_links(Text *text) {
  for (size_t i = text->count, k = text->shift_count; i--;) {
    while (k && text->shifts[k - 1].at > text->links[i].at) k--;
    if (k) text->links[i].at += text->shifts[k - 1].more;
  }
}

static void convert(Worker *w, Str source, Str key) {
  Text *text = &w->text;
  text->key = key;
  text->html.n = text->count = text->has_plain = text->is_ready = 0;
  reserve(&text->html, MD_ROOM(source.n));
  size_t n = md_fast(w->markdown, source.p, source.n, text->html.p), count;
  if (n != (size_t)-1) {
    text->html.n = n;
    text->is_ready = n > 0;
    const MdLink *links = md_links(w->markdown, &count);
    for (size_t i = 0; i < count; i++) add_body_link(text, links[i].at, links[i].size, links[i].is_href);
    if ((highlights || draws) && change_code(&text->html, &text->other, &text->shifts, &text->shift_count, &text->shift_room)) shift_links(text);
    if (rewrite_links && change_images(&text->html, key, &text->other, &text->shifts, &text->shift_count, &text->shift_room)) shift_links(text);
    return;
  }
  Str plain = plain_html(w, source);
  if (place_at_end(plain) != IN_TEXT || !ends(plain, S("\n"))) return;
  reserve(&text->html, plain.n + 1);
  text->html.n = minify_html(plain, text->html.p);
  Str rest = as_str(text->html);
  if (!rest.n) return;
  int is_href;
  for (const char *at; (at = next_link(rest, &is_href));) {
    rest = from(rest, at - rest.p);
    const char *close = memchr(rest.p, '"', rest.n);
    if (!close || has_space((Str){at, close - at})) return;
    add_body_link(text, at - text->html.p, close - at, is_href);
    rest = from(rest, close - at);
  }
  text->is_ready = 1;
}

// ---- Following a plan

static Str value_of(Value *v, Now *now) { // without the prefix
  switch (v->kind) {
    case F_TITLE: return now->title;
    case F_KEY: return now->page->key;
    case F_PATH: return address(now->page, now->l);
    case F_HERE: return address(now->page, v->locale);
    case F_TOC: return now->toc;
    case F_TAGS: return tag_links(now->fields, now->l);
    case F_NAV: return nav_value(v->text, now->page, now->l);
    case F_DATA: return field(now->fields, v->text);
    case F_SECTION: {
      Str s = now->page->key;
      const char *slash = memchr(s.p, '/', s.n);
      if (slash) s.n = slash - s.p;
      return s;
    }
    default: return v->text;
  }
}

// Whether spaces around it stay as they are, and it has none to minify
static int is_plain(Str s) {
  if (!s.n || blank(*s.p) || blank(s.p[s.n - 1])) return 0;
  for (size_t i = 1; i < s.n; i++) if (blank(s.p[i]) && (s.p[i] != ' ' || s.p[i - 1] == ' ')) return 0;
  return 1;
}

// Writes the page to w->small. 0: it has to be made the plain way.
static int follow(Plan *plan, Worker *w, Now *now) {
  Text *text = &w->text;
  Buf *out = &w->small, *scratch = &w->html;
  if (!text->is_ready) return 0;
  size_t links = w->links.count;
  out->n = 0;
  for (size_t i = 0; i < plan->count; i++) {
    Step *step = &plan->steps[i];
    if (step->stretch) { add_stretch(plan->steps, i, now, out), i = step->stretch->end - 1; continue; }
    switch (step->type) {
      case P_TEXT:
        add(out, step->may_double && (!out->n || out->p[out->n - 1] == ' ') ? from(step->text, 1) : step->text);
        break;
      case P_BODY: {
        size_t at = 0;
        for (size_t k = 0; rewrite_links && k < text->count; k++) {
          struct Link *link = &text->links[k];
          add(out, (Str){text->html.p + at, link->at - at});
          put_url(w, out, (Str){text->html.p + link->at, link->size}, now->page, now->l, link->is_href);
          at = link->at + link->size;
        }
        add(out, from(as_str(text->html), at));
        break;
      }
      case P_PUT: {
        size_t start = out->n;
        put(out, &step->a, now, step->is_raw);
        Str value = {out->p + start, out->n - start};
        if (step->in_text && value.n && !is_plain(value)) goto no;
        // Nothing, or an equals sign: a quote after it would start something else
        if (step->in_tag && (!value.n || has_space(value) || memchr(value.p, '=', value.n))) goto no;
        break;
      }
      case P_LINK:
        scratch->n = 0;
        put(scratch, &step->a, now, 0);
        if (has_space(as_str(*scratch))) goto no;
        put_url(w, out, as_str(*scratch), now->page, now->l, step->is_href);
        break;
      case P_JUMP:
        i = step->to - 1;
        break;
      case P_UNLESS: {
        if (step->a.prefix.n || step->b.prefix.n) goto no;
        Str a = value_of(&step->a, now), b = value_of(&step->b, now);
        if (!(step->differs == 2 ? is_true(a) : same(a, b) != step->differs)) i = step->to - 1;
        break;
      }
    }
  }
  if (!SET_ONCE(plan->links_checked)) {
    for (size_t i = 0; i < plan->links.count; i += 2) check_link(w, plan->links.items[i], plan->links.items[i + 1], plan->source);
  }
  if (out->n && out->p[out->n - 1] == ' ') out->n--;
  return 1;
no:
  w->links.count = links;
  return 0;
}
