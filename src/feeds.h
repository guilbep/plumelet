// feeds.h: `"feeds": ["blog"]` in site.json makes an RSS feed of the pages in
// src/pages/blog, in each language: /en/blog/feed.xml. Included by extras.h.
#define MOST_IN_FEED 50 // the newest

static Json *feeds(void) {
  Json *all = get(settings, S("feeds"));
  return all && all->type == '[' ? all->child : NULL;
}
static Str feed_path(Str folder, int l) { // an address, with %20 for a space
  Str path = GLUE(bases[l], S("/"), folder, S("/feed.xml"));
  return address(&(Page){.path = &path}, 0);
}
static void check_feeds(void) {
  Json *all = get(settings, S("feeds"));
  if (all && all->type != '[') fail("site.json: feeds are the folders that get one: \"feeds\": [\"blog\"]");
  for (Json *f = feeds(); f; f = f->next) {
    if (!is_text(f) || !f->text.n || starts(f->text, S("/")) || ends(f->text, S("/")) || find_text(f->text.p, f->text.n, "..", 2)) fail("site.json: a feed is a folder in src/pages: \"blog\"");
    if (!site_url.n) fail("site.json: feeds need a `siteUrl`, as the links in them are whole addresses");
  }
}
static int is_in_feed(Page *page, int l) {
  for (Json *f = feeds(); f && page->markdown[l] && page->file[l].n; f = f->next) {
    if (page->key.n > f->text.n && page->key.p[f->text.n] == '/' && starts(page->key, f->text)) return 1;
  }
  return 0;
}
static void mix_feeds(uint64_t *stamp) { // those pages: the feed is made again with them
  for (size_t i = 0; feeds() && i < page_count; i++) {
    for (int l = 0; l < locale_count; l++) {
      uint64_t before = stamps_before[i * locale_count + l];
      if (is_in_feed(&pages[i], l)) mix(stamp, before && as_before(S("src/pages/"), pages[i].file[l]) ? before : look_at_source(i, l, NULL).stamp);
    }
  }
}

static void add_xml(Buf *b, Str s) { // most control characters cannot be in XML at all
  Buf copy = {0};
  for (size_t i = 0; i < s.n; i++) add_char(&copy, (unsigned char)s.p[i] < 32 ? ' ' : s.p[i]);
  add_escaped(b, as_str(copy));
}

static void add_page_address(Buf *b, Str path) { // whole, and only of what a URL has: not all readers mend others
  add_xml(b, site_url);
  for (size_t i = 0; i < path.n; i++) {
    unsigned char c = path.p[i];
    if (c >= 128) add(b, text("%%%02X", c));
    else if (c == '&') add(b, S("&amp;"));
    else add_char(b, c);
  }
}

// `2027-01-31`, also with a time: `2027-01-31T08:30:00+01:00`; as mail has it
static Str mail_date(Str date) {
  int year, month, day, hour = 0, minute = 0, second = 0, used = 0;
  char zone[7] = "Z";
  char *s = zero_ended(date);
  if (sscanf(s, "%4d-%2d-%2d%n", &year, &month, &day, &used) != 3 || year < 1000 || month < 1 || month > 12 || day < 1 || day > 31) return S("");
  if (s[used] == 'T' || s[used] == 't' || s[used] == ' ') {
    s += used + 1;
    if (sscanf(s, "%2d:%2d%n", &hour, &minute, &used) != 2) return S("");
    if (sscanf(s += used, ":%2d%n", &second, &used) == 1) s += used;
    if (*s == '.') for (s++; *s >= '0' && *s <= '9';) s++;
    sscanf(s, " %6s", zone);
  } else if (s[used]) {
    return S("");
  }
  if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60) return S("");
  int far = 0, more = 0;
  if ((*zone == '+' || *zone == '-') && (sscanf(zone + 1, "%2d:%2d", &far, &more) == 2 || sscanf(zone + 1, "%2d%2d", &far, &more) == 2) && far >= 0 && more >= 0) {
    if (*zone == '-') far = -far, more = -more;
  } else if (strcmp(zone, "Z") && strcmp(zone, "z")) {
    return S("");
  }
  struct tm at = {.tm_year = year - 1900, .tm_mon = month - 1, .tm_mday = day, .tm_hour = hour, .tm_min = minute, .tm_sec = second};
  time_t when = timegm(&at) - (far * 60 + more) * 60;
  static const char *const DAYS[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  static const char *const MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  if (!gmtime_r(&when, &at)) return S("");
  return text("%s, %02d %s %04d %02d:%02d:%02d GMT", DAYS[at.tm_wday], at.tm_mday, MONTHS[at.tm_mon], at.tm_year + 1900, at.tm_hour, at.tm_min, at.tm_sec);
}

static void make_feeds(void) {
  for (Json *f = feeds(); f; f = f->next) {
    for (int l = 0; l < locale_count; l++) {
      Items list = pages_in(f->text, l);
      Str name = translation(l, "site.name", "meta.title", site_url), path = feed_path(f->text, l);
      Page *home = find_page(f->text);
      if (!home || !home->path[l].n) home = find_page(GLUE(f->text, S("/index")));
      if (!home || !home->path[l].n) home = find_page(S("index"));
      Buf b = {0};
      add(&b, S("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<rss version=\"2.0\" xmlns:atom=\"http://www.w3.org/2005/Atom\">\n<channel>\n<title>"));
      add_xml(&b, name);
      if (feeds()->next) add(&b, S(": ")), add_xml(&b, f->text);
      add(&b, S("</title>\n<link>")), add_page_address(&b, home && home->path[l].n ? address(home, l) : bases[l]);
      add(&b, S("</link>\n<description>")), add_xml(&b, translation(l, "site.description", "meta.description", name));
      add(&b, S("</description>\n<language>")), add_xml(&b, locales[l]);
      add(&b, S("</language>\n<atom:link href=\"")), add_page_address(&b, path), add(&b, S("\" rel=\"self\" type=\"application/rss+xml\"/>\n"));
      for (size_t i = 0, count = 0; i < list.count && count < MOST_IN_FEED; i++) {
        Item *item = &list.items[i];
        if (!item->path.n || ends(item->key, S("/index"))) continue;
        Str date = mail_date(item->date), about = field(&item->data, S("description"));
        count++;
        add(&b, S("<item>\n<title>")), add_xml(&b, item->title), add(&b, S("</title>\n<link>")), add_page_address(&b, item->path);
        add(&b, S("</link>\n<guid>")), add_page_address(&b, item->path), add(&b, S("</guid>\n"));
        if (date.n) add(&b, S("<pubDate>")), add(&b, date), add(&b, S("</pubDate>\n"));
        if (about.n) add(&b, S("<description>")), add_xml(&b, about), add(&b, S("</description>\n"));
        Str names = field(&item->data, S("tags"));
        for (Str tag; next_tag(&names, &tag);) add(&b, S("<category>")), add_xml(&b, tag), add(&b, S("</category>\n"));
        add(&b, S("</item>\n"));
      }
      add(&b, S("</channel>\n</rss>\n"));
      write_extra(GLUE(S("dist"), bases[l], S("/"), f->text, S("/feed.xml")).p, as_str(b));
    }
  }
}
