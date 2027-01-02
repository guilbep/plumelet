// dev.h: `plumelet dev`: builds, serves dist/ on this machine alone, builds again
// at each change, and has the open pages follow. Included by plumelet.c.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#if defined(__linux__) && !defined(POLL_FILES)
#include <sys/inotify.h>
#endif

#define CONNECTIONS 128

// At the end of each page that is served, after `let site_version = "…";`.
//
// After a build the page gets its new self, and compares. When only stylesheets
// are others, they take the place of the old ones: what was typed, opened or
// scrolled to stays. When nothing is, nothing happens.
static const char LIVE[] =
  "  const text = async () => {\n"
  "    const answer = await fetch(location.href);\n"
  "    return answer.text();\n"
  "  };\n"
  "  const versionOf = (page) => /site_version = \"(\\w+)\"/.exec(page)?.[1];\n"
  "  const plain = (page) => page.replace(/site_version = \"\\w+\"/, '').replace(/(\\/assets\\/styles\\/[^\"' )>]*)\\.[0-9a-f]{8}\\.css/g, '$1');\n"
  "  const styles = (root) => [...root.querySelectorAll('link[rel=stylesheet]')];\n"
  "  let page = text(), lost;\n"
  "  const update = async () => {\n"
  "    const [old, now] = [await page, await text()];\n"
  "    if (versionOf(old) !== site_version || plain(old) !== plain(now)) return location.reload();\n"
  "    page = now;\n"
  "    site_version = versionOf(now);\n"
  "    document.getElementById('site-error')?.remove();\n"
  "    const next = styles(new DOMParser().parseFromString(now, 'text/html'));\n"
  "    styles(document).filter((link) => !link.leaves).forEach((link, i) => {\n"
  "      const href = next[i]?.getAttribute('href');\n"
  "      if (!href || href === link.getAttribute('href')) return;\n"
  "      const other = link.cloneNode();\n"
  "      other.href = href;\n"
  "      link.leaves = true;\n"
  "      other.onload = other.onerror = () => link.remove();\n" // not before: the page would be bare for a moment
  "      link.after(other);\n"
  "    });\n"
  "  };\n"
  "  const events = new EventSource('/.plumelet/events');\n"
  "  events.onopen = () => lost && location.reload();\n"
  "  events.onerror = () => { lost = true; };\n"
  "  let last = Promise.resolve();\n" // one at a time
  "  events.onmessage = ({ data }) => {\n"
  "    if (data === 'reload') return location.reload();\n"
  "    if (data === 'changed') return last = last.then(update).catch(() => location.reload());\n"
  "    const box = document.getElementById('site-error') ?? document.body.appendChild(document.createElement('pre'));\n"
  "    box.id = 'site-error';\n"
  "    box.style = 'position:fixed;inset:auto 0 0;margin:0;padding:1rem;background:#b00020;color:#fff;white-space:pre-wrap;z-index:99999';\n"
  "    box.textContent = data;\n"
  "  };\n"
  "})();</script>";

static int is_preview; // `plumelet preview`: dist/ as it is, and no more

typedef struct { int fd, listens; size_t n; char request[8192]; } Connection;
static Connection connections[CONNECTIONS];
static Str build_error;

static void send_all(int fd, Str s) {
  while (s.n) {
    ssize_t n = send(fd, s.p, s.n, MSG_NOSIGNAL);
    if (n <= 0) return;
    s = from(s, n);
  }
}
static void send_event(int fd, Str message) {
  Buf b = {0};
  while (message.n) add(&b, S("data: ")), add(&b, next_line(&message)), add_char(&b, '\n');
  add_char(&b, '\n');
  send_all(fd, as_str(b));
  free(b.p);
}

static const char *type_of(Str path) {
  static const char *TYPES[][2] = {
    {".html", "text/html; charset=utf-8"}, {".css", "text/css; charset=utf-8"}, {".js", "text/javascript; charset=utf-8"},
    {".mjs", "text/javascript; charset=utf-8"}, {".json", "application/json"}, {".xml", "application/xml"},
    {".webmanifest", "application/manifest+json"}, {".svg", "image/svg+xml"}, {".png", "image/png"}, {".jpg", "image/jpeg"},
    {".jpeg", "image/jpeg"}, {".webp", "image/webp"}, {".avif", "image/avif"}, {".gif", "image/gif"}, {".ico", "image/x-icon"},
    {".woff2", "font/woff2"}, {".woff", "font/woff"}, {".txt", "text/plain; charset=utf-8"}, {".md", "text/plain; charset=utf-8"},
    {".pdf", "application/pdf"}, {".mp4", "video/mp4"}, {".wasm", "application/wasm"},
  };
  for (size_t i = 0; i < sizeof(TYPES) / sizeof(*TYPES); i++) if (ends(path, str(TYPES[i][0]))) return TYPES[i][1];
  return "application/octet-stream";
}

// The file for a path, as static hosts find it; none: an empty text
static Str served_file(Str path) {
  Str name = decoded(path);
  if (!starts(name, S("/")) || memchr(name.p, 0, name.n) || find_text(name.p, name.n, "..", 2)) return S("");
  static const char *ENDS[] = {"", ".html", "/index.html", "index.html"};
  for (int i = 0; i < 4; i++) {
    Str file = GLUE(S("dist"), name, str(ENDS[i]));
    if (modified(file.p)) return file;
  }
  return S("");
}

// Only for names of this machine: another site cannot have its name lead here
static int is_local(Str request) {
  const char *host = strcasestr(request.p, "\r\nhost:");
  if (!host) return 0;
  Str name = trim(from((Str){host + 7, strcspn(host + 7, "\r")}, 0));
  const char *port = *name.p == '[' ? memchr(name.p, ']', name.n) : memchr(name.p, ':', name.n);
  if (port) name.n = port - name.p + (*name.p == '[');
  return same(name, S("localhost")) || same(name, S("127.0.0.1")) || same(name, S("[::1]")) || ends(name, S(".localhost"));
}

static void answer(Connection *c) { // c->request is complete
  Str request = {c->request, c->n}, line = next_line(&request), method = word(&line), path = word(&line);
  int is_head = same(method, S("HEAD"));
  const char *query = memchr(path.p, '?', path.n);
  if (query) path.n = query - path.p;
  const char *status = "200 OK";
  Buf body = {0};
  Str file = S("x.txt");
  if (!is_local((Str){c->request, c->n})) {
    status = "403 Forbidden";
    add(&body, S("This server is for this machine alone.\n"));
  } else if (!is_head && !same(method, S("GET"))) {
    status = "405 Method Not Allowed";
  } else if (same(path, S("/.plumelet/events")) && !is_preview) {
    send_all(c->fd, S("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-store\r\n\r\n"));
    c->listens = 1;
    if (build_error.n) send_event(c->fd, build_error);
    return;
  } else {
    file = served_file(path);
    if (!file.n) {
      status = "404 Not Found";
      size_t n = 1;
      while (n < path.n && path.p[n] != '/') n++; // the one of the language
      file = GLUE(S("dist"), (Str){path.p, path.n ? n : 0}, S("/404.html"));
      if (find_text(path.p, path.n, "..", 2) || !modified(file.p)) file = S("x.html"), add(&body, S("<p>There is no such page.</p>"));
    }
    if (!body.n) read_into(&body, file.p, 0);
    if (ends(file, S(".html")) && !is_preview) {
      Str script = text("<script>(() => {\n  let site_version = \"%016llx\";\n%s", (unsigned long long)hash(as_str(body)), LIVE);
      add(&body, script);
      free((char *)script.p);
    }
  }
  Str head = text("HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n", status,
                  type_of(file), body.n);
  send_all(c->fd, head);
  if (!is_head) send_all(c->fd, as_str(body));
  free((char *)head.p);
  free(body.p);
  shutdown(c->fd, SHUT_WR);
  close(c->fd);
  c->fd = -1;
}

static int build(void), changed(void);
static int can_tell; // whether changes come with the name of the file, for all files
static void watch_all(void);
static int is_whole; // the last changes are files that were written and closed: no more is to come
static int is_told(const char *folder) { // whether something in it changed, or may have
  for (size_t i = 0; i < told.list.count; i++) if (starts(told.list.items[i], str(folder))) return 1;
  return !all_told;
}

// The files of public/ have no hash in their name: a page does not show that
// they changed
static uint64_t dates_in(const char *folder) {
  uint64_t all = 0;
  List list = sorted_files(folder, 1);
  for (size_t i = 0; i < list.count; i++) {
    Str path = text("%s/%.*s", folder, ARG(list.items[i]));
    all = (all ^ hash(list.items[i])) * 1099511628211u + (uint64_t)modified(path.p);
    free((char *)path.p);
  }
  free(list.items);
  return all;
}

// In a process of its own, which may fail, and frees its memory by ending
static void build_apart(int again) { // again: it may be tried once more
  static pid_t last_child;
  if (last_child) waitpid(last_child, NULL, 0), last_child = 0;
  int ends[2];
  if (pipe(ends)) fail("%s", strerror(errno));
  fflush(stdout);
  pid_t child = fork();
  if (child < 0) fail("%s", strerror(errno));
  if (!child) {
    dup2(ends[1], 2);
    close(ends[0]);
    int problems = build();
    // All is written: nobody has to wait until the memory of this process is gone
    fflush(NULL);
    char end[2] = {0, problems ? 'p' : 'b'};
    (void)!write(ends[1], end, 2);
    _exit(0);
  }
  close(ends[1]);
  Buf errors = {0};
  ssize_t n;
  do {
    reserve(&errors, 4096);
    n = read(ends[0], errors.p + errors.n, 4096);
    if (n > 0) errors.n += n;
  } while (n > 0 && !(errors.n > 1 && !errors.p[errors.n - 2]));
  close(ends[0]);
  // A zero, and how it ended: 'b': built, 'p': with problems that are errors here
  int is_complete = errors.n > 1 && !errors.p[errors.n - 2], status = !is_complete || errors.p[errors.n - 1] == 'p';
  if (is_complete) errors.n -= 2, last_child = child;
  else waitpid(child, NULL, 0);
  if (!is_complete && again) { // an editor may be in the middle of its steps
    usleep(20000);
    if (changed()) return free(errors.p), build_apart(1);
  }
  fwrite(errors.p, 1, errors.n, stderr);
  free((char *)build_error.p);
  build_error = (Str){0};
  if (status) build_error = errors.n ? as_str(errors) : text("The build failed: see the terminal.");
  else free(errors.p);
  static uint64_t public_files;
  uint64_t before = public_files;
  if (is_told("public/")) public_files = dates_in("public");
  // What is told from here on is since this build
  state_stamp = stamp_of(STATE, &(int64_t){0});
  all_told = !status && can_tell;
  for (size_t i = 0; i < told.list.count; i++) free((char *)told.list.items[i].p);
  told = (Names){.list = {told.list.items, 0, told.list.room}, .at = told.at, .room = told.room};
  if (told.room) memset(told.at, 0, told.room * sizeof(*told.at));
  Str event = status ? build_error : before == public_files ? S("changed") : S("reload");
  for (int i = 0; i < CONNECTIONS; i++) {
    if (connections[i].fd >= 0 && connections[i].listens) send_event(connections[i].fd, event);
  }
}

// ---- Changes

#if defined(__linux__) && !defined(POLL_FILES)
static int watcher = -1, root_watch;
static char **watched; // the folder of each watch
static int watched_room;
#define CHANGES (IN_CLOSE_WRITE | IN_MOVE | IN_DELETE | IN_CREATE | IN_ONLYDIR)
static void watch(Str folder, uint32_t changes) {
  int id = inotify_add_watch(watcher, folder.p, changes);
  if (id < 0) { if (errno == ENOSPC) can_tell = 0; return; } // more folders than the system allows
  if (id >= watched_room) {
    watched = realloc(watched, (id + 64) * 2 * sizeof(*watched));
    memset(watched + watched_room, 0, ((id + 64) * 2 - watched_room) * sizeof(*watched));
    watched_room = (id + 64) * 2;
  }
  free(watched[id]);
  watched[id] = strdup(folder.p);
  DIR *d = opendir(folder.p);
  if (!d) return;
  for (struct dirent *e; (e = readdir(d));) {
    if (e->d_name[0] == '.' || (e->d_type != DT_DIR && e->d_type != DT_LNK && e->d_type != DT_UNKNOWN)) continue;
    char *path;
    if (asprintf(&path, "%.*s/%s", ARG(folder), e->d_name) < 0) break;
    // A link to a file: nobody tells when that one changes
    struct stat s;
    if (e->d_type != DT_DIR && !lstat(path, &s) && S_ISLNK(s.st_mode) && (stat(path, &s) || !S_ISDIR(s.st_mode))) can_tell = 0;
    watch(str(path), changes);
    free(path);
  }
  closedir(d);
}
static void watch_all(void) { // again when there may be other folders
  if (watcher < 0) {
    watcher = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    root_watch = inotify_add_watch(watcher, ".", IN_CLOSE_WRITE | IN_MOVE | IN_DELETE | IN_CREATE);
  }
  can_tell = 1;
  watch(S("src"), CHANGES);
  watch(S("public"), CHANGES);
  watch(S("dist"), IN_MOVED_FROM | IN_DELETE | IN_CREATE | IN_ONLYDIR); // what is deleted there is made again
}
static int changed(void) {
  _Alignas(struct inotify_event) char buffer[16384];
  int some = 0, folders = 0;
  is_whole = 1;
  for (ssize_t n; (n = read(watcher, buffer, sizeof(buffer))) > 0;) {
    for (char *p = buffer; p < buffer + n;) {
      struct inotify_event *event = (void *)p;
      p += sizeof(*event) + event->len;
      const char *folder = event->wd >= 0 && event->wd < watched_room ? watched[event->wd] : NULL, *name = event->len ? event->name : "";
      if (event->wd == root_watch) { // next to src/ only these: dist/ is there too
        if (event->mask != IN_CREATE) some |= !strcmp(name, "routes.config.json") || !strcmp(name, "site.json"); // it gets its text next
        folders |= (event->mask & IN_ISDIR) != 0;
      } else if (folder && (!strcmp(folder, "dist") || !strncmp(folder, "dist/", 5))) {
        folders |= (event->mask & IN_ISDIR) != 0;
        if (event->mask & (IN_MOVED_FROM | IN_DELETE)) all_told = 0;
      } else {
        some = 1;
        Str path = text("%s/%s", folder ? folder : "", name);
        struct stat s;
        if (!(event->mask & (IN_CLOSE_WRITE | IN_MOVED_TO)) || stat(path.p, &s) || !s.st_size) is_whole = 0;
        // Too many at once, a folder, or a link, which may be one to a folder
        if (!folder || !*name || event->mask & IN_ISDIR || (!lstat(path.p, &s) && !S_ISREG(s.st_mode))) folders = 1;
        else if (found_in(&told, path) < 0) { add_name(&told, path); continue; }
        free((char *)path.p);
      }
    }
  }
  if (folders) all_told = 0, watch_all();
  return some;
}
#define PAUSE -1
#else
// By looking at the dates of all files, four times a second
static const int watcher = -1;
#define PAUSE 250
static uint64_t look(void) {
  uint64_t all = (uint64_t)modified("routes.config.json") * 31 + (uint64_t)modified("site.json");
  return all * 31 * 31 + dates_in("src") * 31 + dates_in("public");
}
static void watch_all(void) {}
static int changed(void) {
  static uint64_t last;
  uint64_t now = look();
  int some = last && now != last;
  last = now;
  return some;
}
#endif

static int serve(int port) { // -1: the first free one from 5173, or 4173
  signal(SIGPIPE, SIG_IGN);
  int server = socket(AF_INET, SOCK_STREAM, 0), yes = 1;
  struct sockaddr_in address = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t size = sizeof(address);
  setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  int first = port >= 0 ? port : is_preview ? 4173 : 5173, last = port >= 0 ? port : first + 20, taken = -1;
  for (int p = first; p <= last && taken; p++) address.sin_port = htons(port = p), taken = bind(server, (void *)&address, size);
  if (taken || listen(server, 64)) fail("port %d: %s", port, strerror(errno));
  getsockname(server, (void *)&address, &size);
  for (int i = 0; i < CONNECTIONS; i++) connections[i].fd = -1;
  if (!is_preview) {
    watch_all();
    changed();
    build_apart(0);
  }
  printf("http://localhost:%d\n", ntohs(address.sin_port));
  fflush(stdout);
  for (;;) {
    struct pollfd polls[CONNECTIONS + 2] = {{server, POLLIN, 0}, {is_preview ? -1 : watcher, POLLIN, 0}};
    for (int i = 0; i < CONNECTIONS; i++) polls[i + 2] = (struct pollfd){connections[i].fd, POLLIN, 0};
    int ready = poll(polls, CONNECTIONS + 2, is_preview ? -1 : PAUSE);
    if (!is_preview && (ready == 0 || polls[1].revents) && changed()) {
      // Some save in several steps: until it is quiet for a moment
      while (!is_whole) {
        usleep(1000);
        if (!changed()) break;
      }
      build_apart(1);
    }
    if (polls[0].revents) {
      int fd = accept(server, NULL, NULL), i = 0;
      while (i < CONNECTIONS && connections[i].fd >= 0) i++;
      struct timeval wait = {.tv_sec = 5};
      if (fd >= 0) setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof(wait));
      if (fd >= 0 && i == CONNECTIONS) close(fd);
      else if (fd >= 0) connections[i].fd = fd, connections[i].n = connections[i].listens = 0;
    }
    for (int i = 0; i < CONNECTIONS; i++) {
      Connection *c = &connections[i];
      if (!polls[i + 2].revents || polls[i + 2].fd != c->fd || c->fd < 0) continue;
      ssize_t n = recv(c->fd, c->request + c->n, sizeof(c->request) - 1 - c->n, MSG_DONTWAIT);
      if (n <= 0 || c->listens) {
        if (n <= 0) close(c->fd), c->fd = -1;
        continue;
      }
      c->request[c->n += n] = 0;
      if (strstr(c->request, "\r\n\r\n")) answer(c);
      else if (c->n == sizeof(c->request) - 1) close(c->fd), c->fd = -1;
    }
  }
}
