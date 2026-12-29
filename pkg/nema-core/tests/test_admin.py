"""Tests for nema-admin (Nema 1.5): administrator access through pkexec, and its menu entries.

Nema uses only its own programs by default; nothing of another desktop is called or shipped.

pkexec itself is replaced by a recording stand-in: these tests prove what Nema asks polkit to run
and in which environment. They cannot prove the real password window; see README, "Not yet verified".
"""
import ast
import configparser
import glob
import importlib.machinery
import importlib.util
import os
import shutil
import stat
import subprocess
import tempfile
import textwrap
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "bin")
DATA = os.path.join(ROOT, "data")
TOOL = os.path.join(BIN, "nema-admin")


def load_tool():
    loader = importlib.machinery.SourceFileLoader("nema_admin", TOOL)
    spec = importlib.util.spec_from_loader(loader.name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.home = os.path.join(self.tmp, "home")
        self.conf = os.path.join(self.tmp, "conf")
        self.cache = os.path.join(self.tmp, "cache")
        self.fakebin = os.path.join(self.tmp, "fakebin")
        self.proc = os.path.join(self.tmp, "proc")
        for d in (self.home, self.conf, self.fakebin, self.proc):
            os.makedirs(d)
        self.out = os.path.join(self.tmp, "pkexec.out")
        self.notes = os.path.join(self.tmp, "notify.out")
        # PATH holds only the fake programs and Nema's own: the real system is never consulted.
        self.env = {"PATH": "%s:%s" % (self.fakebin, BIN), "HOME": self.home, "NEMA_CONF": self.conf,
                    "NEMA_CACHE": self.cache, "NEMA_SHARE": DATA, "NEMA_ADMIN_PROC": self.proc,
                    "XDG_DATA_DIRS": os.path.join(self.tmp, "share"), "XDG_DATA_HOME": os.path.join(self.tmp, "local"),
                    "NEMA_ADMIN_EUID": "1000", "FAKE_OUT": self.out, "FAKE_NOTES": self.notes, "DISPLAY": ":9"}
        self.fake("pkexec", 'printf "%s\\n" "$@" > "$FAKE_OUT"\nexit "${FAKE_RC:-0}"\n')
        self.fake("notify-send", 'printf "%s\\n" "$*" >> "$FAKE_NOTES"\n')
        self.fake("nema-polkit-agent", "exit 1\n")  # never start a real agent
        for name in ("nema-files", "xterm"):
            self.fake(name, "exit 0\n")
        self.agent(True)

    def fake(self, name, script):
        path = os.path.join(self.fakebin, name)
        with open(path, "w") as f:
            f.write("#!/bin/sh\n" + textwrap.dedent(script))
        os.chmod(path, 0o755)
        return path

    def agent(self, present, name="polkit-gnome-authentication-agent-1"):
        pid = os.path.join(self.proc, "4242")
        shutil.rmtree(pid, True)
        if present:
            os.makedirs(pid)
            with open(os.path.join(pid, "cmdline"), "wb") as f:
                f.write(("/usr/lib/polkit-gnome/%s\0" % name).encode())

    def run_tool(self, *args, env=None, **kw):
        e = dict(self.env)
        e.update(env or {})
        for k in [k for k, v in e.items() if v is None]:
            del e[k]
        return subprocess.run([TOOL] + list(args), env=e, capture_output=True, text=True, timeout=60, **kw)

    def pkexec_args(self):
        with open(self.out) as f:
            return f.read().split("\n")[:-1]

    def pkexec_called(self):
        return os.path.exists(self.out)

    def write_conf(self, text):
        with open(os.path.join(self.conf, "nema.conf"), "w") as f:
            f.write(text)


class Command(Base):
    def test_gui_program_runs_through_pkexec_with_a_clean_environment(self):
        self.fake("myapp", "exit 0\n")
        r = self.run_tool("run", "myapp", "--flag", env={"LD_PRELOAD": "/tmp/evil.so", "EVIL": "1",
                                                         "XAUTHORITY": "/tmp/xa", "LANG": "ar_EG.UTF-8"})
        self.assertEqual(r.returncode, 0, r.stderr)
        args = self.pkexec_args()
        self.assertTrue(args[0].endswith("env"))
        assigned = []
        for a in args[1:]:
            if "=" not in a or a.startswith("/"):
                break
            assigned.append(a)
        names = {a.split("=")[0] for a in assigned}
        self.assertEqual(names, {"DISPLAY", "XAUTHORITY", "LANG", "NO_AT_BRIDGE"})
        self.assertNotIn("evil", " ".join(args))
        self.assertIn("XAUTHORITY=/tmp/xa", args)
        prog = args[1 + len(assigned):]
        self.assertEqual(prog, [os.path.join(self.fakebin, "myapp"), "--flag"], "absolute path, arguments kept")

    def test_xauthority_defaults_to_the_home_file_when_it_exists(self):
        self.fake("myapp", "exit 0\n")
        self.run_tool("--dry-run", "run", "myapp")
        r = self.run_tool("--dry-run", "run", "myapp")
        self.assertNotIn("XAUTHORITY", r.stdout)
        open(os.path.join(self.home, ".Xauthority"), "w").close()
        r = self.run_tool("--dry-run", "run", "myapp")
        self.assertIn("XAUTHORITY=" + os.path.join(self.home, ".Xauthority"), r.stdout)

    def test_private_dbus_session_when_available_and_switchable(self):
        self.fake("myapp", "exit 0\n")
        self.assertNotIn("dbus-run-session", self.run_tool("--dry-run", "run", "myapp").stdout)
        self.fake("dbus-run-session", "exit 0\n")
        out = self.run_tool("--dry-run", "run", "myapp").stdout
        self.assertRegex(out, r"dbus-run-session -- \S*myapp")
        self.write_conf("NEMA_ADMIN_DBUS=0\n")
        self.assertNotIn("dbus-run-session", self.run_tool("--dry-run", "run", "myapp").stdout)

    def test_dry_run_never_calls_pkexec_or_logs(self):
        self.fake("myapp", "exit 0\n")
        r = self.run_tool("--dry-run", "run", "myapp")
        self.assertEqual(r.returncode, 0)
        self.assertIn("pkexec", r.stdout)
        self.assertFalse(self.pkexec_called())
        self.assertFalse(os.path.exists(os.path.join(self.cache, "admin.log")))

    def test_unknown_program_never_reaches_pkexec(self):
        r = self.run_tool("run", "no-such-program")
        self.assertEqual(r.returncode, 2)
        self.assertIn("Program not found", r.stderr)
        self.assertFalse(self.pkexec_called())

    def test_usage_errors(self):
        self.assertEqual(self.run_tool().returncode, 2)
        self.assertEqual(self.run_tool("frobnicate").returncode, 2)
        self.assertEqual(self.run_tool("--nope", "files").returncode, 2)
        self.assertEqual(self.run_tool("run").returncode, 2)
        self.assertEqual(self.run_tool("edit").returncode, 2)
        self.assertEqual(self.run_tool("terminal", "x").returncode, 2)
        self.assertEqual(self.run_tool("--help").returncode, 0)

    def test_root_runs_the_program_directly(self):
        tool = load_tool()
        self.assertEqual(tool.privileged(["/bin/true", "a"], euid=0), ["/bin/true", "a"])

    def test_log_records_the_command(self):
        self.fake("myapp", "exit 0\n")
        self.run_tool("run", "myapp", "one two")
        log = open(os.path.join(self.cache, "admin.log")).read()
        self.assertIn("myapp 'one two'", log)

    def test_switched_off_in_the_config(self):
        self.fake("myapp", "exit 0\n")
        self.write_conf('NEMA_ADMIN="0"\n')
        r = self.run_tool("run", "myapp")
        self.assertEqual(r.returncode, 3)
        self.assertIn("switched off", r.stderr)
        self.assertFalse(self.pkexec_called())
        self.assertEqual(self.run_tool("run", "myapp", env={"NEMA_ADMIN": "1"}).returncode, 0)


class Environment(Base):
    def setUp(self):
        super().setUp()
        self.fake("myapp", "exit 0\n")

    def test_no_graphical_session(self):
        r = self.run_tool("run", "myapp", env={"DISPLAY": None})
        self.assertEqual(r.returncode, 3)
        self.assertIn("DISPLAY", r.stderr)
        self.assertFalse(self.pkexec_called())

    def test_no_pkexec(self):
        os.remove(os.path.join(self.fakebin, "pkexec"))
        r = self.run_tool("run", "myapp")
        self.assertEqual(r.returncode, 3)
        self.assertIn("polkit", r.stderr)

    def test_no_agent_fails_fast_instead_of_hanging(self):
        self.agent(False)
        r = self.run_tool("run", "myapp")
        self.assertEqual(r.returncode, 3)
        self.assertIn("authentication agent", r.stderr)
        self.assertFalse(self.pkexec_called())

    def test_agent_is_started_on_demand(self):
        self.agent(False)
        os.makedirs(os.path.join(self.proc, "777"))  # the stand-in agent "appears" by writing its command line
        self.fake("nema-polkit-agent", "printf 'xfce-polkit\\0' > %s/777/cmdline\nexit 0\n" % self.proc)
        r = self.run_tool("run", "myapp")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertTrue(self.pkexec_called())

    def test_agent_detection(self):
        tool = load_tool()
        me = os.getuid()
        self.assertTrue(tool.agent_running(self.proc, me))
        self.assertFalse(tool.agent_running(self.proc, me + 1), "an agent of another user does not count")
        self.agent(True, "lxpolkit")
        self.assertTrue(tool.agent_running(self.proc, me))
        self.agent(False)
        self.assertFalse(tool.agent_running(self.proc, me))
        # an interpreter running the agent script
        os.makedirs(os.path.join(self.proc, "55"))
        with open(os.path.join(self.proc, "55", "cmdline"), "wb") as f:
            f.write(b"/usr/bin/python3\0/usr/bin/xfce-polkit\0")
        self.assertTrue(tool.agent_running(self.proc, me))
        self.assertFalse(tool.agent_running(os.path.join(self.tmp, "missing"), me))

    def test_failed_authentication_is_reported_but_cancelling_is_quiet(self):
        r = self.run_tool("run", "myapp", env={"FAKE_RC": "127"})
        self.assertEqual(r.returncode, 127)
        self.assertTrue(os.path.exists(self.notes) and "administrator" in open(self.notes).read().lower())
        os.remove(self.notes)
        r = self.run_tool("run", "myapp", env={"FAKE_RC": "126"})
        self.assertEqual(r.returncode, 126)
        self.assertFalse(os.path.exists(self.notes), "dismissing the password window is not an error")

    def test_messages_are_translated(self):
        r = self.run_tool("run", "no-such-program", env={"NEMA_LANG": "ar"})
        self.assertIn("البرنامج غير موجود", r.stderr)

    def test_check_reports_and_exit_status(self):
        r = self.run_tool("check")
        self.assertEqual(r.returncode, 0, r.stdout)
        self.assertIn("pkexec", r.stdout)
        self.assertIn("authentication agent is running", r.stdout)
        os.remove(os.path.join(self.fakebin, "pkexec"))
        self.agent(False)
        r = self.run_tool("check")
        self.assertEqual(r.returncode, 3)
        self.assertIn("MISSING", r.stdout)


class Folders(Base):
    def test_files_opens_the_home_folder_by_default(self):
        out = self.run_tool("--dry-run", "files").stdout
        self.assertIn(os.path.join(self.fakebin, "nema-files"), out)
        self.assertTrue(out.strip().endswith(self.home))

    def test_files_opens_the_given_folder_resolved(self):
        target = os.path.join(self.tmp, "real dir")
        os.makedirs(target)
        link = os.path.join(self.tmp, "link")
        os.symlink(target, link)
        out = self.run_tool("--dry-run", "files", link).stdout
        self.assertIn("'%s'" % target, out)

    def test_files_refuses_a_missing_folder(self):
        r = self.run_tool("files", os.path.join(self.tmp, "nope"))
        self.assertEqual(r.returncode, 2)
        self.assertFalse(self.pkexec_called())

    def test_the_file_manager_is_always_nema_files(self):
        self.fake("my-fm", "exit 0\n")
        self.write_conf('NEMA_FILE_MANAGER="my-fm"\n')  # not a setting any more
        out = self.run_tool("--dry-run", "files").stdout
        self.assertIn("nema-files", out)
        self.assertNotIn("my-fm", out)

    def test_no_file_manager(self):
        os.remove(os.path.join(self.fakebin, "nema-files"))
        r = self.run_tool("files")
        self.assertEqual(r.returncode, 2)
        self.assertIn("No file manager", r.stderr)

    def test_terminal(self):
        out = self.run_tool("--dry-run", "terminal").stdout
        self.assertTrue(out.strip().endswith("xterm"))
        os.remove(os.path.join(self.fakebin, "xterm"))
        self.assertEqual(self.run_tool("terminal").returncode, 2)


class Editing(Base):
    def setUp(self):
        super().setUp()
        self.fake("myedit", "exit 0\n")
        self.write_conf('NEMA_EDITOR="myedit"\n')

    def make(self, name, text="x"):
        path = os.path.join(self.tmp, name)
        with open(path, "w") as f:
            f.write(text)
        return path

    def test_edit_passes_absolute_resolved_paths(self):
        real = self.make("real.conf")
        link = os.path.join(self.tmp, "link.conf")
        os.symlink(real, link)
        out = self.run_tool("--dry-run", "edit", link).stdout
        self.assertTrue(out.strip().endswith(real))
        self.assertIn(os.path.join(self.fakebin, "myedit"), out)

    def test_a_name_starting_with_a_dash_cannot_become_an_option(self):
        self.make("-rf")
        out = self.run_tool("--dry-run", "edit", "-rf", cwd=self.tmp).stdout
        self.assertTrue(out.strip().endswith(os.path.join(os.path.realpath(self.tmp), "-rf")))

    def test_new_file_in_an_existing_folder_is_allowed(self):
        out = self.run_tool("--dry-run", "edit", os.path.join(self.tmp, "new.conf"))
        self.assertEqual(out.returncode, 0, out.stderr)

    def test_refused_targets(self):
        for target in (self.tmp, "/dev/null", os.path.join(self.tmp, "no", "such", "file")):
            r = self.run_tool("edit", target)
            self.assertEqual(r.returncode, 2, target)
        self.assertFalse(self.pkexec_called())

    def test_no_editor(self):
        self.write_conf("")
        r = self.run_tool("edit", self.make("a"))
        self.assertEqual(r.returncode, 2)
        self.assertIn("NEMA_EDITOR", r.stderr)

    def test_the_configured_editor_is_used(self):
        self.assertIn("myedit", self.run_tool("--dry-run", "edit", self.make("a")).stdout)

    def test_programs_of_other_desktops_are_never_picked_on_their_own(self):
        for name in ("nemo", "thunar", "pcmanfm", "dolphin", "xed", "gedit", "pluma", "mousepad", "kate"):
            self.fake(name, "exit 0\n")
        self.write_conf("")
        os.remove(os.path.join(self.fakebin, "nema-files"))
        self.assertEqual(self.run_tool("files").returncode, 2)
        self.assertEqual(self.run_tool("edit", self.make("a")).returncode, 2)
        self.assertFalse(self.pkexec_called())

    def test_open_sends_folders_and_files_where_they_belong(self):
        folder = os.path.join(self.tmp, "folder")
        os.makedirs(folder)
        f1, f2 = self.make("one"), self.make("two")
        lines = self.run_tool("--dry-run", "open", folder, f1, f2).stdout.strip().split("\n")
        self.assertEqual(len(lines), 2)
        self.assertIn("nema-files", lines[0])
        self.assertTrue(lines[0].endswith(folder))
        self.assertIn("myedit", lines[1])
        self.assertTrue(lines[1].endswith("%s %s" % (f1, f2)), "all files go to one editor")

    def test_open_runs_each_step(self):
        folder = os.path.join(self.tmp, "folder")
        os.makedirs(folder)
        r = self.run_tool("open", folder, self.make("one"), env={"FAKE_RC": "0"})
        self.assertEqual(r.returncode, 0, r.stderr)
        log = open(os.path.join(self.cache, "admin.log")).read().strip().split("\n")
        self.assertEqual(len(log), 2)


class Applications(Base):
    def desktop(self, name, body, where=None):
        d = where or os.path.join(self.tmp, "share", "applications")
        os.makedirs(d, exist_ok=True)
        path = os.path.join(d, name)
        with open(path, "w") as f:
            f.write("[Desktop Entry]\nType=Application\nName=Test\n" + body)
        return path

    def test_exec_line_is_parsed_without_field_codes(self):
        self.fake("viewer", "exit 0\n")
        self.desktop("viewer.desktop", 'Exec=viewer --new-window "%c" --pct 100%% %U %f\n')
        out = self.run_tool("--dry-run", "app", "viewer").stdout.strip()
        self.assertTrue(out.endswith(os.path.join(self.fakebin, "viewer") + " --new-window '' --pct 100%"), out)

    def test_by_id_and_by_path(self):
        self.fake("viewer", "exit 0\n")
        path = self.desktop("viewer.desktop", "Exec=viewer\n")
        for target in ("viewer", "viewer.desktop", path):
            r = self.run_tool("--dry-run", "app", target)
            self.assertEqual(r.returncode, 0, (target, r.stderr))

    def test_quoted_program_path_with_spaces(self):
        d = os.path.join(self.tmp, "my apps")
        os.makedirs(d)
        prog = os.path.join(d, "tool")
        open(prog, "w").write("#!/bin/sh\n")
        os.chmod(prog, 0o755)
        self.desktop("tool.desktop", 'Exec="%s" %%F\n' % prog)
        self.assertIn(prog, self.run_tool("--dry-run", "app", "tool").stdout)

    def test_refusals(self):
        self.desktop("term.desktop", "Exec=xterm\nTerminal=true\n")
        self.desktop("gone.desktop", "Exec=gone-program\nTryExec=gone-program\n")
        self.desktop("empty.desktop", "Comment=nothing\n")
        self.desktop("missing-bin.desktop", "Exec=gone-program\n")
        for target in ("term", "gone", "empty", "missing-bin", "does-not-exist"):
            r = self.run_tool("app", target)
            self.assertEqual(r.returncode, 2, (target, r.stdout, r.stderr))
        self.assertFalse(self.pkexec_called())
        r = self.run_tool("app", "term", env={"NEMA_LANG": "ar"})
        self.assertIn("طرفية", r.stderr)

    def test_a_real_run_goes_through_pkexec(self):
        self.fake("viewer", "exit 0\n")
        self.desktop("viewer.desktop", "Exec=viewer %U\n")
        self.assertEqual(self.run_tool("app", "viewer").returncode, 0)
        self.assertEqual(self.pkexec_args()[-1], os.path.join(self.fakebin, "viewer"))


class Shipped(unittest.TestCase):
    """The files around the tool: menus, actions, translations, packaging."""

    def test_every_message_has_an_arabic_translation(self):
        tree = ast.parse(open(TOOL, encoding="utf-8").read())
        wanted = set()
        for node in ast.walk(tree):
            if isinstance(node, ast.Call) and isinstance(node.func, ast.Name):
                if node.func.id == "T" and node.args and isinstance(node.args[0], ast.Constant):
                    wanted.add(node.args[0].value)
                if node.func.id == "first_program" and isinstance(node.args[2], ast.Constant):
                    wanted.add(node.args[2].value)
        wanted.discard("")  # `check` only asks whether a program exists
        table = {}
        for line in open(os.path.join(DATA, "i18n", "ar.tsv"), encoding="utf-8").read().split("\n"):
            if line and not line.startswith("#") and "\t" in line:
                k, v = line.split("\t", 1)
                table[k] = v
        self.assertGreater(len(wanted), 10)
        for text in wanted:
            self.assertIn(text, table, "no Arabic for: " + text)
            self.assertEqual(text.count("%s"), table[text].count("%s"), text)

    def parse(self, path):
        cp = configparser.RawConfigParser(strict=False, interpolation=None, delimiters=("=",))
        cp.optionxform = str
        cp.read(path, encoding="utf-8")
        return cp

    def test_no_file_manager_actions_of_another_desktop_are_shipped(self):
        self.assertFalse(os.path.exists(os.path.join(DATA, "nemo-actions")))
        self.assertNotIn("nemo/actions", open(os.path.join(ROOT, "Makefile")).read())
        tool = load_tool()
        for name in ("nemo", "thunar", "pcmanfm", "dolphin", "xed", "gedit", "pluma", "mousepad", "kate"):
            for group in (tool.FILE_MANAGERS, tool.TERMINALS, tool.EDITORS):
                self.assertNotIn(name, group)

    def test_start_menu_entries(self):
        files = glob.glob(os.path.join(DATA, "applications", "nema-admin-*.desktop"))
        self.assertEqual(len(files), 2)
        for path in files:
            e = self.parse(path)["Desktop Entry"]
            self.assertTrue(e["Exec"].startswith("nema-admin "))
            self.assertEqual(e["TryExec"], "nema-admin")
            self.assertTrue(e["Categories"].endswith(";"))
            self.assertIn("System", e["Categories"].split(";"), "listed under System in Nema Start")
            self.assertIn("Name[ar]", e)
            self.assertIn("sudo", e["Keywords"])
            self.assertNotIn("NoDisplay", e)

    def test_shortcut_and_classic_menu(self):
        keys = open(os.path.join(DATA, "defaults", "icewm", "keys")).read()
        self.assertIn('key "Super+Shift+e"    nema-admin files', keys)
        menu = open(os.path.join(DATA, "defaults", "icewm", "menu")).read()
        self.assertIn("nema-admin files", menu)
        self.assertIn("nema-admin terminal", menu)

    def test_nema_start_has_the_context_menu_item(self):
        pkg = os.path.join(ROOT, "..", "nema-start", "nema_start")
        if not os.path.isdir(pkg):
            self.skipTest("nema-start sources are not next to nema-core")
        with open(os.path.join(pkg, "ui.py"), encoding="utf-8") as f:
            src = f.read()
        with open(os.path.join(pkg, "i18n.py"), encoding="utf-8") as f:
            self.assertIn('"admin": ("Run as administrator", "تشغيل كمسؤول")', f.read())
        self.assertIn('["nema-admin", "app", filename]', src)
        self.assertIn('shutil.which("nema-admin")', src)

    def test_packaging(self):
        make = open(os.path.join(ROOT, "Makefile")).read()
        for tool in ("nema-admin", "nema-edge-snap", "nema-taskmgr"):
            self.assertRegex(make, r"nema-t [^\n]*\b%s\b" % tool)
        pkg = open(os.path.join(ROOT, "PKGBUILD")).read()
        self.assertIn("'polkit'", pkg)
        self.assertIn("pkgver=0.0.1beta1", pkg)
        self.assertTrue(os.access(TOOL, os.X_OK))

    def test_make_install_puts_everything_in_place(self):
        dest = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, dest, True)
        r = subprocess.run(["make", "-C", ROOT, "DESTDIR=" + dest, "PREFIX=/usr", "install"],
                           capture_output=True, text=True, timeout=120)
        self.assertEqual(r.returncode, 0, r.stderr)
        tool = os.path.join(dest, "usr", "bin", "nema-admin")
        self.assertTrue(os.stat(tool).st_mode & stat.S_IXUSR)
        for rel in ("share/applications/nema-admin-files.desktop", "share/applications/nema-admin-terminal.desktop",
                    "share/nema-files/actions/nema-admin-open.action", "share/nema-files/actions/nema-admin-here.action",
                    "share/nema-files/actions/nema-admin-edit.action"):
            self.assertTrue(os.path.isfile(os.path.join(dest, "usr", rel)), rel)

    def test_nema_open_knows_the_editor_kind(self):
        self.assertIn("editor)", open(os.path.join(BIN, "nema-open")).read())


if __name__ == "__main__":
    unittest.main()
