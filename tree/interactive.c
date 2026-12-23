/* $Copyright: $
 * Copyright (c) 2026 by Othon Oliveira
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */
#include "tree.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>

extern struct Flags flag;
extern FILE *outfile;
extern int *dirs;
extern const char *charset;
extern ssize_t Level;
extern int (*topsort)(struct _info **, struct _info **);
extern struct ignorefile *filterstack;
extern struct infofile *infostack;
extern char realbasepath[PATH_MAX];
extern size_t dirpathoffset;

#define WHEEL_ROWS 3
#define DOUBLE_CLICK_MS 500

struct node {
  struct _info *info;		/* NULL if the directory given does not exist */
  char *name;
  struct node *parent, *kids;
  size_t nkids;
  char *err;
  bool last, open;
};

/* A screen line: a node, or line - 1 of its --info comment. */
struct row {
  struct node *node;
  size_t line;
};

static struct node *roots;
static size_t nroots;
static struct row *rows;
static size_t nrows, maxrows, top;
static int height, width;	/* of the area used by the tree */
static int mousex, mousey;	/* 1-based, 0 until the mouse moves */
static struct node *hover, *selected;
static struct node *clicked, *opening;	/* last click, and second click still pressed */
static long long clicktime;
static char message[512];		/* shown on the last line until the next click */
static bool lightbg, dirty;

/* The menu of the right button, closed if it has no items: */
#define MENU_ITEMS 4
static struct {
  struct node *node;
  struct {
    const char *label;
    void (*action)(struct node *);
  } items[MENU_ITEMS];
  int count, x, y, width, pressed;
} menu;

static int tty = -1;
static bool active;
static struct termios saved;
static volatile sig_atomic_t stopped, resized;

/* ---- Nodes ---- */

static char *node_path(const struct node *n)
{
  char *dir, *path;
  size_t len;

  if (n->parent == NULL) return scopy(n->name);
  dir = node_path(n->parent);
  len = strlen(dir);
  path = xmalloc(len + strlen(n->name) + 2);
  sprintf(path, "%s%s%s", dir, len && dir[len-1] == '/' ? "" : "/", n->name);
  free(dir);
  return path;
}

/* Push the .gitignore and .info files that apply inside n.  Returns n's own .info. */
static struct infofile *push_dirs(const struct node *n)
{
  struct ignorefile *ig = NULL;
  struct infofile *inf = NULL;
  char *path;

  if (n->parent != NULL) push_dirs(n->parent);
  path = node_path(n);
  push_files(path, &ig, &inf, n->parent == NULL);
  free(path);
  return inf;
}

static void load(struct node *n)
{
  struct ignorefile *igbase = filterstack;	/* --gitfile and --infofile stay */
  struct infofile *infbase = infostack;
  struct _info **dir;
  char *path = node_path(n), msg[80];
  ssize_t count;
  size_t i;

  dir = read_dir(path, &count, push_dirs(n) != NULL);
  while (filterstack != igbase) pop_filterstack();
  while (infostack != infbase) pop_infostack();

  /* Without search permission entries are read but cannot be examined: */
  if (count < 0 || (count == 0 && access(path, X_OK) < 0)) n->err = scopy("error opening dir");
  else if (flag.flimit > 0 && count > flag.flimit) {
    sprintf(msg, "%zd entries exceeds filelimit, not opening dir", count);
    n->err = scopy(msg);
    free_dir(dir);
  } else if (count == 0) n->err = scopy("empty");
  else {
    n->nkids = (size_t)count;
    if (topsort) qsort(dir, n->nkids, sizeof(*dir), (int (*)(const void *, const void *))topsort);
    n->kids = xmalloc(n->nkids * sizeof(*n->kids));
    for (i = 0; i < n->nkids; i++)
      n->kids[i] = (struct node){ .info = dir[i], .name = dir[i]->name, .parent = n, .last = i+1 == n->nkids };
    free(dir);
  }
  free(path);
}

static bool can_open(const struct node *n)
{
  const struct node *root = n;

  while (root->parent != NULL) root = root->parent;
  if (n->info == NULL || !n->info->isdir) return false;
  return n == root || ((n->info->lnk == NULL || flag.l)
      && !(flag.xdev && n->info->dev != root->info->ldev));
}

static void open_levels(struct node *n, ssize_t levels)
{
  size_t i;

  load(n);
  n->open = true;
  if (levels <= 1) return;
  /* Links are left closed, they may lead back to a parent: */
  for (i = 0; i < n->nkids; i++)
    if (can_open(&n->kids[i]) && n->kids[i].info->lnk == NULL) open_levels(&n->kids[i], levels - 1);
}

/* Forget the contents of n, so that opening it again shows what is there then. */
static void close_node(struct node *n)
{
  struct _info **dir;
  size_t i;

  if (n->nkids > 0) {
    dir = xmalloc((n->nkids + 1) * sizeof(*dir));
    for (i = 0; i < n->nkids; i++) {
      close_node(&n->kids[i]);
      dir[i] = n->kids[i].info;
    }
    dir[i] = NULL;
    free_dir(dir);
    free(n->kids);
  }
  free(n->err);
  n->kids = NULL;
  n->nkids = 0;
  n->err = NULL;
  n->open = false;
}

static void new_roots(char **dirname)
{
  struct stat st;
  size_t i, len;

  for (nroots = 0; dirname[nroots] != NULL; nroots++);
  roots = xmalloc(nroots * sizeof(*roots));
  for (i = 0; i < nroots; i++) {
    if (flag.f)
      for (len = strlen(dirname[i]); len > 1 && dirname[i][len-1] == '/'; ) dirname[i][--len] = '\0';
    roots[i] = (struct node){ .name = dirname[i], .open = true };
    if (lstat(dirname[i], &st) < 0) roots[i].err = scopy("error opening dir");
    else {
      roots[i].info = xmalloc(sizeof(struct _info));
      *roots[i].info = *stat2info(&st);
      roots[i].info->name = "";
      roots[i].info->isdir = stat(dirname[i], &st) == 0 && S_ISDIR(st.st_mode);
      open_levels(&roots[i], Level + 1);
    }
  }
}

static void add_row(struct node *n, size_t line)
{
  if (nrows == maxrows) rows = xrealloc(rows, (maxrows += 1024) * sizeof(*rows));
  rows[nrows++] = (struct row){ n, line };
}

static void add_rows(struct node *n)
{
  size_t i;

  add_row(n, 0);
  if (n->info && n->info->comment)
    for (i = 0; n->info->comment[i] != NULL; i++) add_row(n, i+1);
  if (n->open) for (i = 0; i < n->nkids; i++) add_rows(&n->kids[i]);
}

static void set_rows(void)
{
  size_t i;

  nrows = 0;
  for (i = 0; i < nroots; i++) add_rows(&roots[i]);
}

static void toggle(struct node *n)
{
  if (n->open) close_node(n);
  else open_levels(n, 1);
  hover = clicked = NULL;	/* may have been freed */
  menu.count = 0;
  set_rows();
  dirty = true;
}

/* ---- Drawing ---- */

/* Shows that a click opens or closes the directory. */
static const char *mark(const struct node *n)
{
  bool utf8 = charset && (!strcasecmp(charset, "UTF-8") || !strcasecmp(charset, "utf8"));

  if (!can_open(n)) return "";
  if (n->open) return utf8 ? "\342\226\276 " : "- ";
  return utf8 ? "\342\226\270 " : "+ ";
}

static FILE *memstream(char **buf, size_t *len)
{
  FILE *fp = open_memstream(buf, len);

  if (fp == NULL) {
    fprintf(stderr, "tree: virtual memory exhausted.\n");
    exit(EXIT_FAILURE);
  }
  return fp;
}

/*
 * Draw a row in memory with the functions of the normal listing, which write to
 * outfile.  The mark and file name are between the offsets *from and *to.
 */
static char *render(const struct row *r, size_t *from, size_t *to)
{
  struct node *n = r->node;
  const struct node *a;
  FILE *save = outfile;
  char *buf, *path = node_path(n), *dir = n->parent ? node_path(n->parent) : scopy(n->name);
  char meta[512];
  size_t len, lines;
  int level = 0, i;

  for (a = n; a->parent != NULL; a = a->parent) level++;
  dirs[level+1] = 0;
  for (i = level; n->parent != NULL && i > 0; i--, n = n->parent) dirs[i] = n->last ? 2 : 1;
  if (flag.hyper) {	/* n is now the root */
    dirpathoffset = strlen(n->name);
    if (realpath(n->name, realbasepath) == NULL) {
      realbasepath[0] = '\0';
      dirpathoffset = 0;
    }
  }
  n = r->node;

  outfile = memstream(&buf, &len);
  *from = *to = 0;
  if (r->line > 0) {
    for (lines = 0; n->info->comment[lines] != NULL; lines++);
    if (flag.metafirst && *fillinfo(meta, n->info) == '[') fprintf(outfile, "%*s", (int)strlen(meta) + 2, "");
    dirs[level+1] = 1;
    indent(level);
    printcomment(r->line - 1, lines, n->info->comment[r->line - 1]);
  } else {
    unix_printinfo(dir, n->info, level);
    fflush(outfile);
    *from = len;
    fputs(mark(n), outfile);
    unix_printfile(dir, flag.f ? path : n->name, n->info, 0);
    fflush(outfile);
    *to = len;
    if (n->open && n->err) unix_error(n->err);
  }
  fclose(outfile);
  outfile = save;
  free(path);
  free(dir);
  return buf;
}

static const char *skip_escape(const char *s, const char *end)
{
  if (++s == end) return s;
  if (*s == ']') {		/* OSC, ends in BEL or ESC \ */
    while (++s < end && *s != '\a' && *s != '\033');
    if (s < end && *s == '\033') s++;
  } else if (*s == '[') {	/* CSI */
    while (++s < end && !(*s >= '@' && *s <= '~'));
  } else while (s < end && *s >= ' ' && *s <= '/') s++;
  return s < end ? s+1 : end;
}

/*
 * Write the part of s that fits in the screen, starting at column col, and
 * return the column where s ends.  Only measures if out is NULL.
 */
static int put_text(FILE *out, const char *s, const char *end, int col, bool escapes)
{
  const char *next;
  mbstate_t st;
  wchar_t wc;
  size_t n;
  int w;

  memset(&st, 0, sizeof(st));
  for (; s < end; s = next) {
    if (*s == '\033') {
      next = skip_escape(s, end);
      if (out && escapes) fwrite(s, 1, (size_t)(next - s), out);
      continue;
    }
    n = mbrtowc(&wc, s, (size_t)(end - s), &st);
    if (n == 0 || n > (size_t)(end - s)) {
      memset(&st, 0, sizeof(st));
      n = 1;
      w = 1;
    } else w = wcwidth(wc);
    next = s + n;
    if (w < 0) continue;	/* control character */
    if (out && col + w <= width) fwrite(s, 1, n, out);
    col += w;
  }
  return col;
}

static struct node *node_at(int x, int y)
{
  size_t i = top + (size_t)y - 1, from, to;
  char *text;
  int start, end;

  if (x < 1 || y < 1 || y > height || i >= nrows) return NULL;
  text = render(&rows[i], &from, &to);
  start = put_text(NULL, text, text + from, 0, false);
  end = put_text(NULL, text + from, text + to, start, false);
  free(text);
  return x > start && x <= end ? rows[i].node : NULL;
}

/* The item of the menu at a screen position, or -1. */
static int menu_item(int x, int y)
{
  int i = y - menu.y;

  return i >= 0 && i < menu.count && x >= menu.x && x < menu.x + menu.width ? i : -1;
}

/* The node to highlight. */
static struct node *hovered(void)
{
  return menu.count > 0 ? menu.node : node_at(mousex, mousey);
}

/* The colors of the Emacs highlight face, darkolivegreen or darkseagreen2: */
static const char *highlight(void)
{
  const char *term = getenv("TERM"), *ct = getenv("COLORTERM");

  if (flag.nocolor || getenv("NO_COLOR")) return "\033[7m";
  if (ct && (!strcmp(ct, "truecolor") || !strcmp(ct, "24bit")))
    return lightbg ? "\033[48;2;180;238;180m" : "\033[48;2;85;107;47m";
  if (term && strstr(term, "256color")) return lightbg ? "\033[48;5;157m" : "\033[48;5;58m";
  return "\033[30;42m";
}

static void put(const char *s, size_t len)
{
  ssize_t n;

  while (len > 0) {
    if ((n = write(tty, s, len)) < 0) {
      if (errno == EINTR) continue;
      return;
    }
    s += n;
    len -= (size_t)n;
  }
}

static void scroll_to(size_t row)
{
  size_t last = nrows > (size_t)height ? nrows - (size_t)height : 0;

  top = row < last ? row : last;
}

static void draw_menu(FILE *out)
{
  const char *on = flag.nocolor || getenv("NO_COLOR") ? "\033[0;1m" : highlight(), *label;
  int i, col;

  for (i = 0; i < menu.count; i++) {
    label = menu.items[i].label;
    fprintf(out, "\033[%d;%dH\033[0;7m", menu.y + i, menu.x);
    if (i == menu_item(mousex, mousey)) fprintf(out, "\033[0m%s", on);
    col = put_text(out, " ", " " + 1, menu.x - 1, false);
    for (col = put_text(out, label, strchr(label, '\0'), col, false); col < menu.x - 1 + menu.width; col++)
      put_text(out, " ", " " + 1, col, false);
  }
  fputs("\033[0m", out);
}

static void draw(void)
{
  FILE *out, *save = outfile;
  char *buf, *text, *path;
  size_t len, tlen, from, to, i;
  int y, col;

  scroll_to(top);	/* the size may have changed */
  hover = hovered();

  out = memstream(&buf, &len);
  for (y = 0; y < height; y++) {
    /* Clear first: clearing after a full line would erase its last column. */
    fprintf(out, "\033[%d;1H\033[0m\033[K", y+1);
    if ((i = top + (size_t)y) >= nrows) continue;
    text = render(&rows[i], &from, &to);
    col = put_text(out, text, text + from, 0, true);
    if (rows[i].line == 0 && rows[i].node == hover) {
      fputs(highlight(), out);
      col = put_text(out, text + from, text + to, col, false);
      fputs("\033[0m", out);
    } else col = put_text(out, text + from, text + to, col, true);
    put_text(out, text + to, strchr(text, '\0'), col, true);
    free(text);
  }

  draw_menu(out);

  outfile = memstream(&text, &tlen);
  if (*message) fputs(message, outfile);
  else if (selected) {
    path = node_path(selected);
    fputs("Selected: ", outfile);
    printit(path);
    free(path);
  } else fputs("Click a directory to open or close it, right click for a menu, q to quit", outfile);
  fclose(outfile);
  outfile = save;
  fprintf(out, "\033[%d;1H\033[0;7m\033[K", height+1);
  put_text(out, text, text + tlen, 0, false);
  fputs("\033[0m", out);
  free(text);

  fclose(out);
  put(buf, len);
  free(buf);
}

/* ---- Terminal ---- */

static void on_stop(int sig)
{
  stopped = sig;
}

static void on_resize(int sig)
{
  UNUSED(sig);
  resized = 1;
}

static void restore_terminal(void)
{
  static const char seq[] = "\033[?1003l\033[?1006l\033[?7h\033[0m\033[?25h\033[?1049l";
  const struct timespec wait = { .tv_nsec = 50000000 };

  if (!active) return;
  active = false;
  put(seq, sizeof(seq) - 1);
  /* Mouse events already on their way must not reach the shell or the editor: */
  tcdrain(tty);
  nanosleep(&wait, NULL);
  tcsetattr(tty, TCSAFLUSH, &saved);
}

static void enter_screen(void)
{
  /* Alternate screen, no cursor or line wrap, all mouse events; ask the background color: */
  static const char seq[] = "\033[?1049h\033[?25l\033[?7l\033[?1003h\033[?1006h\033]11;?\033\\";
  struct termios raw = saved;

  raw.c_iflag &= (tcflag_t)~(ICRNL | IXON);
  raw.c_lflag &= (tcflag_t)~(ECHO | ICANON | ISIG | IEXTEN);
  raw.c_cc[VMIN] = 1;
  raw.c_cc[VTIME] = 0;
  active = true;
  tcsetattr(tty, TCSAFLUSH, &raw);
  put(seq, sizeof(seq) - 1);
}

static void setup_terminal(void)
{
  struct sigaction stop = { .sa_handler = on_stop }, resize = { .sa_handler = on_resize };

  if ((tty = open("/dev/tty", O_RDWR | O_CLOEXEC)) < 0 || tcgetattr(tty, &saved) < 0) {
    fprintf(stderr, "tree: --interactive requires a terminal.\n");
    exit(EXIT_FAILURE);
  }
  sigaction(SIGINT, &stop, NULL);
  sigaction(SIGTERM, &stop, NULL);
  sigaction(SIGHUP, &stop, NULL);
  sigaction(SIGWINCH, &resize, NULL);
  atexit(restore_terminal);
  enter_screen();
}

static void get_size(void)
{
  struct winsize ws;

  if (ioctl(tty, TIOCGWINSZ, &ws) < 0 || ws.ws_row == 0 || ws.ws_col == 0) {
    ws.ws_row = 24;
    ws.ws_col = 80;
  }
  height = ws.ws_row > 1 ? ws.ws_row - 1 : 1;	/* the last line is the status */
  width = ws.ws_col;
}

/* ---- Editor ---- */

/* Why path should not be opened in a text editor, or NULL. */
static const char *not_text(const char *path)
{
  struct stat st;
  char buf[8000];
  ssize_t n;
  int fd;

  if (stat(path, &st) < 0) return strerror(errno);
  if (!S_ISREG(st.st_mode)) return "Not a regular file";
  if ((fd = open(path, O_RDONLY | O_CLOEXEC)) < 0) return strerror(errno);
  n = read(fd, buf, sizeof(buf));
  close(fd);
  if (n < 0) return strerror(errno);
  return memchr(buf, '\0', (size_t)n) ? "Binary file" : NULL;
}

#define DEFAULT_EDITOR "$(command -v editor || command -v nano || echo vi)"

/* The editor chosen by the user, or NULL. */
static const char *user_editor(void)
{
  const char *editor = getenv("VISUAL");

  if (editor == NULL || *editor == '\0') editor = getenv("EDITOR");
  return editor && *editor ? editor : NULL;
}

/* What to call the editor in the menu.  On Debian "editor" is a link to the real one. */
static const char *editor_name(void)
{
  static char name[64];
  FILE *fp;

  if (user_editor() != NULL) return user_editor();
  if (*name == '\0') {
    strcpy(name, "default");
    if ((fp = popen("basename \"$(readlink -f \"" DEFAULT_EDITOR "\")\" 2>/dev/null", "r")) != NULL) {
      if (fgets(name, sizeof(name), fp) == NULL || *name == '\n') strcpy(name, "default");
      pclose(fp);
    }
    name[strcspn(name, "\n")] = '\0';
  }
  return name;
}

/* Whether to offer nano too: it is installed, and is not the editor already. */
static bool offer_nano(void)
{
  static int installed = -1;
  const char *name = editor_name(), *p;
  size_t len = strcspn(name, " ");

  for (p = name + len; p > name && p[-1] != '/'; p--);
  if (name + len - p == 4 && !strncmp(p, "nano", 4)) return false;
  if (installed < 0) installed = system("command -v nano >/dev/null 2>&1") == 0;
  return installed;
}

/* Run editor on path and wait for it.  Returns its exit status. */
static int run_editor(const char *editor, const char *path)
{
  struct sigaction ignore = { .sa_handler = SIG_IGN }, oldint, oldquit;
  char *command;
  int status = -1;
  pid_t pid;

  /* The editor may have arguments, so the shell splits it, but not the path: */
  command = xmalloc(strlen(editor) + sizeof(" \"$1\""));
  sprintf(command, "%s \"$1\"", editor);

  sigaction(SIGINT, &ignore, &oldint);
  sigaction(SIGQUIT, &ignore, &oldquit);
  if ((pid = fork()) == 0) {
    signal(SIGINT, SIG_DFL);
    signal(SIGQUIT, SIG_DFL);
    dup2(tty, STDIN_FILENO);
    execl("/bin/sh", "sh", "-c", command, "sh", path, (char *)NULL);
    _exit(127);
  }
  if (pid > 0) while (waitpid(pid, &status, 0) < 0 && errno == EINTR);
  sigaction(SIGINT, &oldint, NULL);
  sigaction(SIGQUIT, &oldquit, NULL);
  free(command);
  return pid > 0 && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void edit_with(const char *editor, struct node *n)
{
  char *name = node_path(n), *path;
  const char *problem;
  int status;

  /* Do not let the editor take the path for an option: */
  path = xmalloc(strlen(name) + 3);
  sprintf(path, "%s%s", *name == '-' ? "./" : "", name);
  free(name);

  if ((problem = not_text(path)) != NULL) snprintf(message, sizeof(message), "Not opened: %s", problem);
  else {
    restore_terminal();
    status = run_editor(editor, path);
    enter_screen();
    resized = 1;
    if (status != 0) snprintf(message, sizeof(message), "The editor failed (status %d), check $VISUAL and $EDITOR", status);
  }
  free(path);
  dirty = true;
}

static void edit(struct node *n)
{
  edit_with(user_editor() ? user_editor() : DEFAULT_EDITOR, n);
}

static void edit_nano(struct node *n)
{
  edit_with("nano", n);
}

/* ---- Menu ---- */

static char *absolute_path(const struct node *n)
{
  char *path = node_path(n), *cwd, *full;

  if (*path == '/') return path;
  if ((cwd = getcwd(NULL, 0)) == NULL) return path;
  full = xmalloc(strlen(cwd) + strlen(path) + 2);
  if (!strcmp(path, ".")) strcpy(full, cwd);
  else sprintf(full, "%s/%s", strcmp(cwd, "/") ? cwd : "", strncmp(path, "./", 2) ? path : path + 2);
  free(cwd);
  free(path);
  return full;
}

/* Open with the program of the desktop, without waiting for it. */
static void open_default(struct node *n)
{
  char *path;
  int fds[2], null, error = 0;
  pid_t pid;

  dirty = true;
  if (getenv("DISPLAY") == NULL && getenv("WAYLAND_DISPLAY") == NULL) {
    snprintf(message, sizeof(message), "Not opened: no graphical session");
    return;
  }
  if (pipe2(fds, O_CLOEXEC) < 0) {
    snprintf(message, sizeof(message), "Not opened: %s", strerror(errno));
    return;
  }
  path = absolute_path(n);
  /* The child leaves at once, so that init and not tree waits for the program: */
  if ((pid = fork()) == 0) {
    if (fork() != 0) _exit(0);
    setsid();
    if ((null = open("/dev/null", O_RDWR)) >= 0) {
      dup2(null, STDIN_FILENO);
      dup2(null, STDOUT_FILENO);
      dup2(null, STDERR_FILENO);
    }
    execlp("xdg-open", "xdg-open", path, (char *)NULL);
    error = errno;
    if (write(fds[1], &error, sizeof(error)) < 0) _exit(126);
    _exit(127);
  }
  if (pid < 0) error = errno;
  close(fds[1]);
  /* Ends without data if xdg-open could run: */
  if (pid > 0) {
    while (waitpid(pid, NULL, 0) < 0 && errno == EINTR);
    while (read(fds[0], &error, sizeof(error)) < 0 && errno == EINTR);
  }
  close(fds[0]);
  free(path);
  if (error) snprintf(message, sizeof(message), "Not opened: xdg-open: %s", strerror(error));
  else snprintf(message, sizeof(message), "Opening with the default program");
}

/* Ask the terminal to copy, with OSC 52.  Works over ssh, but some terminals ignore it. */
static void terminal_copy(const char *s)
{
  static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const unsigned char *p = (const unsigned char *)s;
  size_t len = strlen(s), i, size;
  unsigned long bits;
  char *buf;
  FILE *out = memstream(&buf, &size);

  fputs("\033]52;c;", out);
  for (i = 0; i < len; i += 3) {
    bits = (unsigned long)p[i] << 16;
    if (i+1 < len) bits |= (unsigned long)p[i+1] << 8;
    if (i+2 < len) bits |= p[i+2];
    fputc(digits[bits >> 18], out);
    fputc(digits[bits >> 12 & 63], out);
    fputc(i+1 < len ? digits[bits >> 6 & 63] : '=', out);
    fputc(i+2 < len ? digits[bits & 63] : '=', out);
  }
  fputs("\033\\", out);
  fclose(out);
  put(buf, size);
  free(buf);
}

/* Copy to both selections of the desktop: xterm pastes from the primary one. */
static void copy_path(struct node *n)
{
  static const char command[] =
    "exec >/dev/null 2>&1; has() { command -v \"$1\"; }; path() { printf %s \"$TREE_PATH\"; }\n"
    "if [ \"$WAYLAND_DISPLAY\" ] && has wl-copy; then path | wl-copy --primary; path | wl-copy\n"
    "elif [ \"$DISPLAY\" ] && has xclip; then path | xclip -selection primary; path | xclip -selection clipboard\n"
    "elif [ \"$DISPLAY\" ] && has xsel; then path | xsel -ip; path | xsel -ib\n"
    "elif [ \"$WAYLAND_DISPLAY\" ]; then exit 8\n"
    "elif [ \"$DISPLAY\" ]; then exit 9\n"
    "else exit 1; fi";
  char *path = absolute_path(n);
  int status;

  setenv("TREE_PATH", path, 1);
  status = system(command);
  unsetenv("TREE_PATH");
  status = status != -1 && WIFEXITED(status) ? WEXITSTATUS(status) : 1;
  if (status != 0) terminal_copy(path);
  snprintf(message, sizeof(message), "%s%s: %s", status == 0 ? "Copied" : "Not sure it was copied",
	   status == 8 ? ", install wl-clipboard" : status == 9 ? ", install xclip" : "", path);
  free(path);
  dirty = true;
}

static void add_item(const char *label, void (*action)(struct node *))
{
  int width_needed = put_text(NULL, label, strchr(label, '\0'), 0, false) + 2;

  menu.items[menu.count].label = label;
  menu.items[menu.count++].action = action;
  if (menu.width < width_needed) menu.width = width_needed;
}

static void open_menu(struct node *n, int x, int y)
{
  static char edit_label[64];

  menu.node = selected = n;
  menu.count = menu.width = 0;
  menu.pressed = -1;
  if (can_open(n)) add_item(n->open ? "Close" : "Open", toggle);
  if (n->info != NULL) {
    if (!n->info->isdir) {
      snprintf(edit_label, sizeof(edit_label), "Edit here (%.40s)", editor_name());
      add_item(edit_label, edit);
    }
    add_item(n->info->isdir ? "Open in the file manager" : "Open in a window", open_default);
  }
  add_item("Copy path", copy_path);
  if (n->info != NULL && !n->info->isdir && offer_nano()) add_item("Edit here (nano)", edit_nano);

  /* Below the name, or above it if there is no room: */
  menu.x = x + menu.width - 1 <= width ? x : width - menu.width + 1;
  if (menu.x < 1) menu.x = 1;
  menu.y = y + menu.count <= height ? y + 1 : y - menu.count;
  if (menu.y < 1) menu.y = 1;
  *message = '\0';
  clicked = NULL;
  dirty = true;
}

static void close_menu(void)
{
  if (menu.count > 0) dirty = true;
  menu.count = 0;
}

/* The left button while the menu is open. */
static void click_menu(int item, bool press)
{
  if (press) {
    menu.pressed = item;
    if (item < 0) close_menu();
  } else if (item >= 0 && item == menu.pressed) {
    close_menu();
    menu.items[item].action(menu.node);
  }
}

/* ---- Events ---- */

static long long now_ms(void)
{
  struct timespec t;

  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static void click(struct node *n, bool press)
{
  if (!press) {
    /* Wait for the release, or the editor could receive it: */
    if (opening != NULL && n == opening) edit(n);
    opening = NULL;
    return;
  }
  if (n == NULL) return;
  if (*message) dirty = true;
  *message = '\0';
  selected = n;
  if (can_open(n)) toggle(n);
  else if (n == clicked && now_ms() - clicktime <= DOUBLE_CLICK_MS) {
    opening = n;
    clicked = NULL;
  } else {
    clicked = n;
    clicktime = now_ms();
  }
}

/* Reply to the background query: ESC ] 11 ; rgb:R/G/B, 1 to 4 hex digits each. */
static void background(const char *s)
{
  const char *rgb = strstr(s, "rgb:");
  unsigned int r, g, b, max;

  if (rgb == NULL || sscanf(rgb, "rgb:%4x/%4x/%4x", &r, &g, &b) != 3) return;
  max = (1U << (4 * strcspn(rgb+4, "/"))) - 1;
  lightbg = r + g + b > max * 3 / 2;
}

static void mouse(int button, int x, int y, bool press)
{
  struct node *n;

  switch (button & ~28) {	/* ignore shift, meta and control */
  case 64:
    close_menu();
    scroll_to(top > WHEEL_ROWS ? top - WHEEL_ROWS : 0);
    break;
  case 65:
    close_menu();
    scroll_to(top + WHEEL_ROWS);
    break;
  case 0:
    if (menu.count > 0) click_menu(menu_item(x, y), press);
    else click(node_at(x, y), press);
    break;
  case 2:
    if (!press) break;
    close_menu();
    if ((n = node_at(x, y)) != NULL) open_menu(n, x, y);
    break;
  }
  if (menu.count > 0 && menu_item(x, y) != menu_item(mousex, mousey)) dirty = true;
  mousex = x;
  mousey = y;
}

/* Handle the first event in s.  Returns its length, or 0 if it is incomplete. */
static size_t event(const char *s, size_t len)
{
  const char *end;
  int button, x, y;
  char action;

  if (*s == 'q' || *s == 3) stopped = -1;	/* 3 is control-C */
  if (*s != '\033') return 1;
  if (len < 2) return 0;
  if (s[1] == ']') {
    end = s + 2 + strcspn(s + 2, "\a\033");
    if (*end == '\0' || (*end == '\033' && end[1] == '\0')) return len > 64 ? len : 0;
    background(s);
    return (size_t)(end - s) + (*end == '\033' ? 2 : 1);
  }
  if (s[1] != '[') return 1;
  for (end = s + 2; *end && !(*end >= '@' && *end <= '~'); end++);
  if (*end == '\0') return len > 64 ? len : 0;
  if (sscanf(s, "\033[<%d;%d;%d%c", &button, &x, &y, &action) == 4) mouse(button, x, y, action == 'M');
  return (size_t)(end - s) + 1;
}

static void loop(void)
{
  struct pollfd p = { .events = POLLIN };
  char buf[4096];
  size_t len = 0, used, n, oldtop;
  struct node *oldselected;
  bool oldbg;
  ssize_t got;
  int ready;

  p.fd = tty;
  resized = 1;
  while (!stopped) {
    if (resized) {
      resized = 0;
      get_size();
      menu.count = 0;
      dirty = true;
    }
    if (dirty) draw();
    dirty = false;

    /* The timeout covers a signal that arrives just before poll(), and tells
       the escape key from the start of an event: */
    if ((ready = poll(&p, 1, len > 0 ? 50 : 1000)) <= 0) {
      if (ready == 0 && len == 1) {
	close_menu();
	len = 0;
      }
      continue;
    }
    if ((got = read(tty, buf + len, sizeof(buf) - 1 - len)) <= 0) {
      if (got < 0 && errno == EINTR) continue;
      return;
    }
    len += (size_t)got;
    /* A NUL would end the string early, and no event has one: */
    for (n = 0; n < len; n++) if (buf[n] == '\0') buf[n] = ' ';
    buf[len] = '\0';

    oldtop = top;
    oldselected = selected;
    oldbg = lightbg;
    for (used = 0; used < len && !stopped && (n = event(buf + used, len - used)) > 0; used += n);
    memmove(buf, buf + used, len -= used);
    if (top != oldtop || selected != oldselected || lightbg != oldbg || hovered() != hover)
      dirty = true;
  }
}

void interactive(char **dirname)
{
  new_roots(dirname);
  set_rows();

  setup_terminal();
  loop();
  restore_terminal();
  if (stopped > 0) {
    signal(stopped, SIG_DFL);
    raise(stopped);
  }
}
