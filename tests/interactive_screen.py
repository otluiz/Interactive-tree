#!/usr/bin/env python3
"""Drives tree --interactive in a pseudo-terminal.

Usage: make -C tree && tests/interactive_screen.py [path of the tree binary]
"""
import base64, fcntl, os, pty, re, select, shutil, signal, struct, subprocess, sys, tempfile, termios, time, traceback

TREE = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else
                       os.path.join(os.path.dirname(__file__), "../tree/tree"))
ENV = {"PATH": os.environ["PATH"], "TERM": "xterm-256color", "COLORTERM": "truecolor",
       "LC_ALL": "C.UTF-8", "LS_COLORS": "di=01;34:ln=01;36"}
DARK, LIGHT = "\033[48;2;85;107;47m", "\033[48;2;180;238;180m"
ESCAPE = re.compile(r"\033(?:\][^\033\a]*(?:\033\\|\a)|\[[^@-~]*[@-~]|[ -/]+[0-~])")
ENV.update({k: v for k, v in os.environ.items() if k.endswith("SAN_OPTIONS")})  # for sanitizer builds
failed = 0


def check(name, ok, detail=""):
    global failed
    failed += not ok
    print("ok  " if ok else "FAIL", name, "" if ok else detail, flush=True)


def plain(s):
    return ESCAPE.sub("", s)


def bare(lines):
    """Remove what the normal listing does not have: marks and the empty note."""
    return [re.sub(r"[▸▾] |(?:(?<=[-q] )|(?<=^)|(?<=\]  ))[-+] ", "", line, count=1).removesuffix("  [empty]")
            for line in lines]


class Session:
    def __init__(self, *args, rows=200, cols=300, env=None):
        self.master, self.slave = pty.openpty()
        self.resize(rows, cols)
        self.before = termios.tcgetattr(self.slave)
        self.proc = subprocess.Popen([TREE, "--interactive", *args], stdin=self.slave, stdout=self.slave,
                                     stderr=self.slave, env={**ENV, **(env or {})}, start_new_session=True,
                                     preexec_fn=lambda: fcntl.ioctl(0, termios.TIOCSCTTY, 0))
        self.out, self.lines = "", {}
        self.wait(lambda: "\033[0;7m" in self.out)

    def resize(self, rows, cols):
        fcntl.ioctl(self.master, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))

    def wait(self, done=None, timeout=5):
        """Read until done() holds and the output pauses."""
        raw, end = b"", time.time() + timeout
        while time.time() < end:
            if select.select([self.master], [], [], 0.05)[0]:
                raw += os.read(self.master, 1 << 20)
                self.out = raw.decode(errors="replace")
            elif done is None or done():
                break
        for row, text in re.findall(r"\033\[(\d+);1H(.*?)(?=\033\[\d+;1H|\Z)", self.out, re.S):
            self.lines[int(row)] = text

    def send(self, s):
        os.write(self.master, s.encode())
        self.wait()

    def text(self, row):
        return plain(self.lines.get(row, ""))

    def screen(self):
        return [self.text(r) for r in sorted(self.lines)[:-1] if self.text(r)]

    def status(self):
        return self.text(max(self.lines))

    def row_of(self, name):
        return next(r for r in self.lines if self.text(r).endswith(name))

    def finish(self, action):
        action()
        self.wait(lambda: self.proc.poll() is not None)
        self.proc.wait(5)
        return ("\033[?1003l" in self.out and "\033[?1049l" in self.out
                and termios.tcgetattr(self.slave) == self.before)

    def quit(self):
        return self.finish(lambda: os.write(self.master, b"q"))


def move(x, y): return f"\033[<35;{x};{y}M"
def click(x, y): return f"\033[<0;{x};{y}M\033[<0;{x};{y}m"


def right(x, y): return f"\033[<2;{x};{y}M\033[<2;{x};{y}m"


def double(x, y): return click(x, y) * 2


def listing(*args):
    out = subprocess.run([TREE, "--noreport", *args], env=ENV, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    return plain(out.stdout.decode()).splitlines()


def files(spec):
    for name in spec:
        os.makedirs(os.path.dirname(name) or ".", exist_ok=True)
        if not name.endswith("/"):
            open(name, "w").close()


def write(name, text):
    with open(name, "w") as f:
        f.write(text)


def make_files():
    files(["r/alpha/deep/z.txt", "r/alpha/keep.o", "r/alpha/x.o", "r/beta/one", "r/beta/two", "r/.hid/h",
           "r/ação.txt", "r/日本.txt", "r/new\nline", "r/sp ace", "r/z", "s/only"])
    os.symlink("alpha", "r/link")
    write("r/.gitignore", "*.o\n")
    write("r/alpha/.gitignore", "!keep.o\n")
    write("r/.info", "z\n\tfirst\n\tsecond\nbeta\n\tsingle\n")
    write("ignore", "one\n")


def test_listing():
    # Everything open, the screen must equal the normal listing.
    for args in ([], ["-a"], ["-d"], ["-f"], ["-F"], ["-C"], ["-A"], ["-i"], ["-Q"], ["-p", "-h"], ["-p", "--metafirst"],
                 ["--gitignore"], ["--gitfile=ignore"], ["--gitfile=ignore", "--gitignore"], ["--info"],
                 ["--info", "-p"], ["--dirsfirst", "-r"], ["-U"], ["-I", "beta"], ["-P", "*.txt"], ["-x"],
                 ["--filelimit", "2"], ["--charset=ascii"], ["--compress=3"], ["--hyperlink"], ["-L", "2"], ["-L", "1"]):
        cmd = [*(args if "-L" in args else ["-L", "9", *args]), "r", "s"]
        s = Session(*cmd)
        want = listing(*cmd)
        got = bare(s.screen())
        check("same as listing: " + " ".join(args), got == want, f"\n{got}\n{want}")
        s.quit()
    s = Session("r/")
    check("one level by default", bare(s.screen()) == listing("-L", "1", "r/"), s.screen())
    s.quit()


def test_mouse():
    s = Session("r", "s")
    y = s.row_of("ação.txt")
    s.send(move(5, y))
    check("hover highlights the name", f"── {DARK}ação.txt\033[0m" in s.lines[y].replace("\u00a0", " "), repr(s.lines[y]))
    s.send(move(12, y))
    check("last column is part of the name", DARK in s.lines[y])
    s.send(move(13, y))
    check("one column after is not", DARK not in s.lines[y])
    s.send(move(4, y))
    check("nor the connector", DARK not in s.lines[y])
    y = s.row_of("日本.txt")
    s.send(move(12, y))
    check("wide characters", DARK in s.lines[y])
    s.send(click(12, y))
    check("click selects the path", s.status() == "Selected: r/日本.txt", s.status())
    s.send(click(200, y))
    check("click outside keeps the selection", s.status() == "Selected: r/日本.txt", s.status())
    s.send(click(5, s.row_of("only")))
    check("second root", s.status() == "Selected: s/only", s.status())
    s.send(click(6, s.row_of("new\\012line"))[:7])
    s.send(click(6, s.row_of("new\\012line"))[7:])
    check("event split in two reads, name escaped", s.status() == "Selected: r/new\\012line", s.status())
    s.send("\033]11;rgb:ffff/ffff/ffff\033\\" + move(5, s.row_of("only")))
    check("light background", LIGHT in s.lines[s.row_of("only")])
    check("q restores the terminal", s.quit() and s.proc.returncode == 0)

    s = Session("--info", "r")
    s.send(click(8, s.row_of("first")))
    check("comment lines are not files", s.status().startswith("Click"), s.status())
    s.quit()


def test_open_close():
    s = Session("r")
    first = s.screen()
    check("marks", [t for t in first if "▸" in t or "▾" in t] == ["▾ r", "├── ▸ alpha", "├── ▸ beta"], first)
    s.send(click(8, s.row_of("alpha")))
    check("a click opens one level", [t.replace("\u00a0", " ") for t in s.screen()[1:5]] ==
          ["├── ▾ alpha", "│   ├── ▸ deep", "│   ├── keep.o", "│   └── x.o"] and s.screen()[5:] == first[2:], s.screen())
    s.send(click(9, s.row_of("deep")))
    check("and the next one", s.text(4).endswith("└── z.txt"), s.screen())
    s.send(click(5, s.row_of("alpha")))
    check("a click on the mark closes it", s.screen() == first and s.status() == "Selected: r/alpha", s.screen())
    files(["r/alpha/new"])
    s.send(click(8, s.row_of("alpha")))
    check("reopened one level, with new files", any("▸ deep" in t for t in s.screen())
          and any(t.endswith(" new") for t in s.screen()), s.screen())
    os.remove("r/alpha/new")
    s.send(click(8, s.row_of("alpha")))
    s.send(click(6, s.row_of("link -> alpha")))
    check("a link is only selected", s.screen() == first and s.status() == "Selected: r/link", s.screen())
    s.send(click(3, 1))
    check("the first directory closes", s.screen() == ["▸ r"], s.screen())
    s.send(click(3, 1) + click(3, 1) + click(3, 1))
    check("three clicks in one read", s.screen() == first, s.screen())
    s.quit()

    for args in ([], ["--gitignore"], ["--info", "-a"], ["-l"], ["--charset=ascii"]):
        s = Session(*args, "r")
        while closed := [r for r in sorted(s.lines) if re.search(r"▸ |-- \+ ", s.text(r)) and " link" not in s.text(r)]:
            s.send(click(s.text(closed[0]).index("▸" if "▸" in s.text(closed[0]) else "+") + 1, closed[0]))
        want = listing(*(a for a in args if a != "-l"), "r")
        check("all opened by clicks: " + " ".join(args), bare(s.screen()) == want, f"\n{s.screen()}\n{want}")
        s.quit()

    os.symlink("..", "r/beta/up")
    s = Session("-l", "r/beta")
    for depth in range(3):
        s.send(click(4 * (2 * depth + 1) + 1, s.row_of("▸ up -> ..")))
        s.send(click(4 * (2 * depth + 2) + 1, s.row_of("▸ beta")))
    check("-l opens links, also in a loop", s.status() == "Selected: r/beta" + "/up/beta" * 3, s.status())
    s.quit()
    os.remove("r/beta/up")


def test_editor():
    os.mkdir("bin")
    for name in ("fake", "editor"):
        write(f"bin/{name}", f"""#!/bin/sh
{{ echo "{name}"; for a; do echo "<$a>"; done; stty -a | grep -ow -e '-*icanon' -e '-*echo'; }} >> "$LOG"
""")
        os.chmod(f"bin/{name}", 0o755)
    log = os.path.abspath("log")
    env = {"LOG": log, "PATH": os.path.abspath("bin") + ":" + ENV["PATH"], "EDITOR": "fake -x"}

    def edited():
        text = open(log).read().split("\n")[:-1] if os.path.exists(log) else []
        write(log, "")
        return text

    names = ["plain", "it's $(touch oops) \"q\"", "ação"]
    files(["e/" + n for n in names] + ["e/other", "e/secret"])
    write("e/binary", "a\0b")
    os.mkfifo("e/pipe")
    s = Session("e", env=env)
    for name in names:
        s.send(double(6, next(r for r in s.lines if name[:4] in s.text(r))))
        s.wait(lambda: os.path.exists(log) and os.path.getsize(log))
        got = edited()
        check("double click edits: " + name, got == ["fake", "<-x>", f"<e/{name}>", "icanon", "echo"], got)
    check("the path is not run by the shell", not os.path.exists("oops"))
    s.wait(lambda: s.out.endswith("\033[0m"))
    check("the tree is back", s.status() == "Selected: e/ação" and len(s.screen()) == 8, s.status())
    y, other = s.row_of("plain"), s.row_of("other")
    s.send(click(6, y))
    time.sleep(0.6)
    s.send(click(6, y))
    s.send(click(6, other) + click(6, y))
    s.send("\033[<0;6;%dM" % y)
    check("no editor for slow clicks, two files or before the release", edited() == [])
    s.send("\033[<0;6;%dm" % y)
    s.wait(lambda: os.path.getsize(log))
    check("editor after the release", edited()[:1] == ["fake"])
    s.send(double(6, s.row_of("binary")))
    check("binary file", s.status() == "Not opened: Binary file" and edited() == [], s.status())
    s.send(double(6, s.row_of("pipe")))
    check("not a regular file", s.status() == "Not opened: Not a regular file", s.status())
    s.send(click(6, other))
    check("the message goes away", s.status() == "Selected: e/other", s.status())
    if os.getuid() != 0:
        os.chmod("e/secret", 0)
        s.send(double(6, s.row_of("secret")))
        check("unreadable file", s.status() == "Not opened: Permission denied", s.status())
    check("q restores the terminal after editing", s.quit() and s.proc.returncode == 0)

    files(["-d/file"])
    for args, extra, want in ((["e"], {"VISUAL": "fake -v"}, ["fake", "<-v>", "<e/plain>"]),
                              (["e"], {"EDITOR": ""}, ["editor", "<e/plain>"]),
                              (["--", "-d"], {"EDITOR": "fake"}, ["fake", "<./-d/file>"])):
        s = Session(*args, env={**env, **extra})
        s.send(double(6, s.row_of("file" if "-d" in args else "plain")))
        s.wait(lambda: os.path.getsize(log))
        got = edited()
        check(f"editor choice: {extra} {args}", got[:len(want)] == want, got)
        s.quit()
    s = Session("e", env={**env, "EDITOR": "no-such-editor"})
    s.send(double(6, s.row_of("plain")))
    s.wait(lambda: "status 127" in s.status())
    check("missing editor", s.status().startswith("The editor failed (status 127)"), s.status())
    s.quit()


def test_menu():
    os.mkdir("bin")
    log = os.path.abspath("log")

    def program(name, body):
        write(f"bin/{name}", "#!/bin/sh\n" + body)
        os.chmod(f"bin/{name}", 0o755)

    def logged():
        end = time.time() + 5
        while time.time() < end and not os.path.exists(log):
            time.sleep(0.02)
        text = open(log).read() if os.path.exists(log) else ""
        if text:
            os.remove(log)
        return text

    def menu(s, name):
        """Right click on name; returns {label: row} of the menu."""
        y = s.row_of(name)
        s.out = ""
        s.send(right(6, y))
        frame = s.out[s.out.rindex("\033[1;1H"):]
        return {plain(t).strip(): int(row) for row, col, t in
                re.findall(r"\033\[(\d+);(\d+)H(.*?)(?=\033\[\d+;\d+H|\Z)", frame, re.S) if col != "1"}

    program("fake", 'echo "edit $1" > "$LOG.new"; mv "$LOG.new" "$LOG"\n')
    program("nano", 'echo "nano $1" > "$LOG.new"; mv "$LOG.new" "$LOG"\n')
    program("xdg-open", 'echo "open $1" > "$LOG.new"; mv "$LOG.new" "$LOG"; sleep 3\n')
    files(["m/dir/in", "m/file", "m/tail"])
    os.symlink("dir", "m/link")
    env = {"LOG": log, "PATH": os.path.abspath("bin") + ":" + ENV["PATH"], "EDITOR": "fake", "DISPLAY": ":99",
           "WAYLAND_DISPLAY": ""}
    here = os.getcwd()

    s = Session("m", rows=12, cols=80, env=env)
    items = menu(s, "file")
    check("menu of a file", items == {"Edit here (fake)": 4, "Open in a window": 5, "Copy path": 6, "Edit here (nano)": 7}, items)
    s.out = ""
    s.send(move(8, 5))
    check("the item under the mouse is highlighted", f"\033[5;6H\033[0;7m\033[0m{DARK} Open in a" in s.out, repr(s.out[-900:]))
    s.send(click(8, 4))
    check("open in the editor", logged() == "edit m/file\n")
    s.send(click(8, menu(s, "file")["Edit here (nano)"]))
    check("open in nano", logged() == "nano m/file\n")
    items = menu(s, "file")
    start = time.time()
    s.send(click(8, items["Open in a window"]))
    check("open with the default program, without waiting", logged() == f"open {here}/m/file\n"
          and time.time() - start < 2 and s.status() == "Opening with the default program", s.status())

    items = menu(s, "dir")
    check("menu of a directory", list(items) == ["Open", "Open in the file manager", "Copy path"], items)
    s.send(click(8, items["Open"]))
    check("open a directory", any(t.endswith("in") for t in s.screen()) and s.status() == "Selected: m/dir", s.screen())
    items = menu(s, "dir")
    check("close it", list(items)[0] == "Close", items)
    s.send(click(8, items["Close"]))
    check("closed", not any(t.endswith("in") for t in s.screen()), s.screen())
    s.send(click(8, menu(s, "dir")["Open in the file manager"]))
    check("open in the file manager", logged() == f"open {here}/m/dir\n")
    items = menu(s, "link -> dir")
    check("menu of a link to a directory", list(items) == ["Open in the file manager", "Copy path"], items)

    before = s.screen()
    s.send(click(60, 2))
    check("a click outside only closes the menu", "Copy path" not in "".join(s.screen()), before)
    for name, keys in (("escape", "\033"), ("the wheel", "\033[<65;5;5M")):
        menu(s, "file")
        s.out = ""
        s.send(keys)
        s.wait(lambda: "\033[1;1H" in s.out)
        check(f"{name} closes the menu", "\033[1;1H" in s.out and "Copy path" not in s.out)
    y = menu(s, "file")["Edit here (fake)"]
    s.send(f"\033[<0;8;{y}M\033[<0;60;9m")
    check("releasing outside does nothing", not os.path.exists(log))
    s.send("\033")
    s.wait(lambda: False, 0.3)

    # Copying: to both selections with a clipboard program, else with the terminal.
    program("xclip", 'cat > "$LOG.$2"\n')
    s.out = ""
    s.send(click(8, menu(s, "file")["Copy path"]))
    check("copy with xclip", all(open(f"{log}.{i}").read() == f"{here}/m/file" for i in ("primary", "clipboard"))
          and "\033]52" not in s.out and s.status() == f"Copied: {here}/m/file"[:80], s.status())
    check("q restores the terminal after the menu", s.quit() and s.proc.returncode == 0)

    # The menu names the editor that will open.
    os.symlink("fake", "bin/editor")
    for extra, want in (({"EDITOR": "emacs -nw"}, "emacs -nw"), ({"EDITOR": "a", "VISUAL": "b"}, "b"),
                        ({"EDITOR": ""}, "fake"), ({"EDITOR": "x" * 60}, "x" * 40)):
        s = Session("m", env={**env, **extra})
        items = menu(s, "file")
        check(f"editor name: {extra}", list(items)[0] == f"Edit here ({want})", items)
        s.quit()

    # nano is offered once, and only if it is installed.
    for extra, want in (({"EDITOR": "nano"}, 1), ({"EDITOR": "/usr/bin/nano -l"}, 1), ({"EDITOR": "nanox"}, 2),
                        ({"PATH": os.path.abspath("m")}, 1)):
        s = Session("m", env={**env, **extra})
        items = menu(s, "file")
        check(f"one nano: {extra}", sum("Edit here" in i for i in items) == want, items)
        s.quit()

    # Without a clipboard program, or if it fails.
    program("xclip", "exit 1\n")
    for extra, want in (({"PATH": os.path.abspath("m")}, "Not sure it was copied, install xclip: /"),
                        ({"PATH": os.path.abspath("m"), "WAYLAND_DISPLAY": "w"}, "Not sure it was copied, install wl-clipboard: /"),
                        ({"DISPLAY": ""}, "Not sure it was copied: /"), ({}, "Not sure it was copied: /")):
        s = Session("m", env={**env, "WAYLAND_DISPLAY": "", **extra})
        items = menu(s, "file")
        s.out = ""
        s.send(click(8, items["Copy path"]))
        copied = re.search(r"\033\]52;c;([^\033]*)\033", s.out)
        check(f"copy with the terminal: {extra}", copied and base64.b64decode(copied[1]).decode() == f"{here}/m/file"
              and s.status().startswith(want), s.status())
        s.quit()

    # Without room below or to the right, and without a desktop.
    s = Session("m", rows=6, cols=33, env={**env, "DISPLAY": ""})
    items = menu(s, "tail")
    check("menu above the name", max(items.values()) < s.row_of("tail"), items)
    s.quit()
    s = Session("m", env={k: v for k, v in env.items() if "DISPLAY" not in k})
    s.send(click(8, menu(s, "file")["Open in a window"]))
    check("no desktop", s.status() == "Not opened: no graphical session", s.status())
    s.quit()
    s = Session("m", env={**env, "PATH": os.path.abspath("m")})
    s.send(click(8, menu(s, "file")["Open in a window"]))
    check("no xdg-open", s.status() == "Not opened: xdg-open: No such file or directory", s.status())
    s.quit()


def test_scroll():
    files([f"big/{i:03}-{'n' * 60}" for i in range(100)])
    s = Session("big", rows=11, cols=30)
    check("lines are cut", all(len(t) <= 30 for t in s.screen()) and len(s.screen()) == 10, s.screen())
    check("cut at the edge", len(s.text(2)) == 30, s.text(2))
    s.send("\033[<65;5;5M")
    check("wheel down", "002-" in s.text(1), s.text(1))
    s.send("\033[<65;5;5M" * 60 + click(6, 10))
    check("stops at the end", "099-" in s.text(10) and "099-" in s.status(), s.status())
    s.send("\033[<64;5;5M" * 60)
    check("stops at the start", s.text(1) == "▾ big", s.text(1))
    s.send("\033[<65;5;5M" * 60)
    s.send("\033[<64;5;5M" * 60 + click(3, 1))
    check("closing a scrolled tree", s.screen() == ["▸ big"], s.screen())
    s.send(click(3, 1))
    s.resize(21, 80)
    s.lines = {}
    s.wait(lambda: len(s.lines) == 0 and "\033[21;1H" in s.out)
    check("resize", len(s.screen()) == 20 and len(s.text(2)) == 68, (len(s.screen()), s.text(2)))
    check("SIGTERM restores the terminal", s.finish(lambda: s.proc.send_signal(signal.SIGTERM))
          and s.proc.returncode == -signal.SIGTERM, s.proc.returncode)


def test_no_content():
    os.mkdir("empty")
    s = Session("empty", "missing")
    check("empty and missing", s.screen() == ["▾ empty  [empty]", "missing  [error opening dir]"], s.screen())
    check("control-C restores the terminal", s.finish(lambda: os.write(s.master, b"\3")))
    if os.getuid() != 0:
        files(["nox/f"])
        os.chmod("nox", 0o444)
        s = Session("nox")
        check("no search permission", s.screen() == ["▾ nox  [error opening dir]"], s.screen())
        s.quit()
        os.chmod("nox", 0o755)


def run(test):
    """Run test in a child process, in a new directory.  Returns the child's id."""
    pid = os.fork()
    if pid:
        return pid
    work = tempfile.mkdtemp()
    try:
        os.chdir(work)
        make_files()
        test()
    except Exception:
        check(test.__name__, False, traceback.format_exc())
    finally:
        os.chdir("/")
        shutil.rmtree(work)
    sys.stdout.flush()
    os._exit(failed != 0)


if __name__ == "__main__":
    pids = [run(t) for t in (test_listing, test_mouse, test_open_close, test_editor, test_menu,
                                test_scroll, test_no_content)]
    bad = sum(os.waitpid(pid, 0)[1] != 0 for pid in pids)
    print(f"{bad} of {len(pids)} parts failed")
    sys.exit(bad != 0)
