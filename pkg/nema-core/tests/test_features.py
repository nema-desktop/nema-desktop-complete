"""Drag-to-snap (nema-edge-snap) and the task manager (nema-taskmgr)."""
import ast
import importlib.machinery
import importlib.util
import os
import shutil
import signal
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "bin")
DATA = os.path.join(ROOT, "data")


def load(name, path=None):
    loader = importlib.machinery.SourceFileLoader(name.replace("-", "_"), path or os.path.join(BIN, name))
    spec = importlib.util.spec_from_loader(loader.name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


edge = load("nema-edge-snap")
tm = load("nema-taskmgr")
na = load("nema-autostart")

ONE = [(0, 0, 1920, 1080)]
TWO = [(0, 0, 1920, 1080), (1920, 0, 1920, 1080)]


class EdgeZones(unittest.TestCase):
    def zone(self, x, y, mons=ONE):
        return edge.zone_for(x, y, mons)[0]

    def test_halves_maximize_and_corners(self):
        self.assertEqual(self.zone(0, 500), "left")
        self.assertEqual(self.zone(1919, 500), "right")
        self.assertEqual(self.zone(960, 0), "maximize")
        self.assertEqual(self.zone(0, 0), "topleft")
        self.assertEqual(self.zone(1919, 0), "topright")
        self.assertEqual(self.zone(0, 1079), "bottomleft")
        self.assertEqual(self.zone(1919, 1079), "bottomright")

    def test_corner_zone_is_an_arm_along_the_edge(self):
        self.assertEqual(self.zone(0, edge.CORNER - 1), "topleft")
        self.assertEqual(self.zone(0, edge.CORNER), "left")
        self.assertEqual(self.zone(edge.CORNER - 1, 0), "topleft")
        self.assertEqual(self.zone(edge.CORNER, 0), "maximize")
        self.assertEqual(self.zone(0, 1080 - edge.CORNER), "bottomleft")

    def test_nothing_in_the_middle_nor_on_the_bottom_edge(self):
        self.assertIsNone(self.zone(960, 500))
        self.assertIsNone(self.zone(edge.EDGE, 500))
        self.assertIsNone(self.zone(500, edge.EDGE))
        self.assertIsNone(self.zone(960, 1079), "the bottom edge is the panel, not a snap")
        self.assertIsNone(self.zone(-5, 500))
        self.assertIsNone(self.zone(5000, 5000))

    def test_only_the_outer_edges_of_several_monitors_count(self):
        self.assertEqual(self.zone(0, 500, TWO), "left")
        self.assertEqual(self.zone(3839, 500, TWO), "right")
        self.assertIsNone(self.zone(1919, 500, TWO), "the line between two monitors is not an edge")
        self.assertIsNone(self.zone(1920, 500, TWO))
        self.assertEqual(self.zone(2880, 0, TWO), "maximize")
        self.assertEqual(self.zone(1920 + 1919, 0, TWO), "topright")
        action, mon = edge.zone_for(3839, 500, TWO)
        self.assertEqual(mon, TWO[1], "the second monitor's area is what gets snapped to")

    def test_preview_matches_what_nema_snap_does(self):
        snap = edge.load_snap()
        area = (0, 0, 1920, 1050)
        self.assertEqual(snap.snap_rect("left", area), (0, 0, 960, 1050))
        self.assertEqual(snap.snap_rect("topright", area), (960, 0, 960, 525))


class Documented(unittest.TestCase):
    def test_component_runs_only_in_the_nema_session_and_can_be_disabled(self):
        tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, tmp, True)
        comps = os.path.join(tmp, "nema")
        bindir = os.path.join(tmp, "bin")
        for d in (comps, bindir, os.path.join(tmp, "etc"), os.path.join(tmp, "home")):
            os.makedirs(d)
        shutil.copy(os.path.join(DATA, "autostart", "nema-edge-snap.desktop"), comps)
        path = os.path.join(bindir, "nema-edge-snap")
        with open(path, "w") as f:
            f.write("#!/bin/sh\n")
        os.chmod(path, 0o755)
        env = {"PATH": bindir, "XDG_CURRENT_DESKTOP": "Nema:IceWM", "XDG_CONFIG_DIRS": os.path.join(tmp, "etc"),
               "XDG_CONFIG_HOME": os.path.join(tmp, "home"), "NEMA_COMPONENTS_DIR": comps,
               "XDG_CACHE_HOME": os.path.join(tmp, "cache")}

        def verdict(env, disabled=()):
            return {c.id: ok for c, ok, _ in na.plan(na.collect(env), env, list(disabled))}["nema-edge-snap"]
        self.assertTrue(verdict(env))
        self.assertFalse(verdict(env, ["edge-snap"]))
        self.assertFalse(verdict(dict(env, XDG_CURRENT_DESKTOP="XFCE")))

    def test_shortcut_and_start_menu_entry(self):
        with open(os.path.join(DATA, "defaults", "icewm", "keys")) as f:
            keys = f.read()
        self.assertIn('key "Ctrl+Shift+Escape" nema-taskmgr', keys)
        with open(os.path.join(DATA, "applications", "nema-taskmgr.desktop"), encoding="utf-8") as f:
            entry = f.read()
        for line in ("Exec=nema-taskmgr", "TryExec=nema-taskmgr", "Categories=System;Monitor;", "Name[ar]="):
            self.assertIn(line, entry)

    def test_every_message_of_the_task_manager_has_an_arabic_translation(self):
        with open(os.path.join(BIN, "nema-taskmgr"), encoding="utf-8") as f:
            tree = ast.parse(f.read())
        wanted = {n.args[0].value for n in ast.walk(tree)
                  if isinstance(n, ast.Call) and isinstance(n.func, ast.Name) and n.func.id == "T"
                  and n.args and isinstance(n.args[0], ast.Constant)}
        table = {}
        with open(os.path.join(DATA, "i18n", "ar.tsv"), encoding="utf-8") as f:
            for line in f.read().split("\n"):
                if line and not line.startswith("#") and "\t" in line:
                    k, v = line.split("\t", 1)
                    table[k] = v
        self.assertGreater(len(wanted), 10)
        for text in wanted:
            self.assertIn(text, table, "no Arabic for: " + text)
            self.assertEqual(text.count("%s"), table[text].count("%s"), text)

    def test_make_install_ships_both(self):
        dest = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, dest, True)
        r = subprocess.run(["make", "-C", ROOT, "DESTDIR=" + dest, "PREFIX=/usr", "install"],
                           capture_output=True, text=True, timeout=120)
        self.assertEqual(r.returncode, 0, r.stderr)
        for tool in ("nema-edge-snap", "nema-taskmgr"):
            self.assertTrue(os.access(os.path.join(dest, "usr", "bin", tool), os.X_OK), tool)
        found = {n for _d, _s, names in os.walk(dest) for n in names}
        self.assertIn("nema-edge-snap.desktop", found)
        self.assertIn("nema-taskmgr.desktop", found)


def fake_proc(tmp, pid, comm, utime, stime, rss_pages, argv0=None):
    d = os.path.join(tmp, str(pid))
    os.makedirs(d)
    rest = ["S", "1", str(pid), str(pid), "0", "-1", "4194304", "100", "0", "0", "0", str(utime), str(stime),
            "0", "0", "20", "0", "1", "0", "5000", "1000000", str(rss_pages)]
    with open(os.path.join(d, "stat"), "w") as f:
        f.write("%d (%s) %s\n" % (pid, comm, " ".join(rest)))
    with open(os.path.join(d, "cmdline"), "wb") as f:
        f.write((argv0 or comm).encode() + b"\0--flag\0")
    return d


class TaskManager(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.tmp, True)

    def test_reading_a_process_whose_name_has_spaces_and_parentheses(self):
        fake_proc(self.tmp, 100, "Web Content (x) y", 30, 12, 250)
        p = tm.read_process(self.tmp, 100)
        self.assertEqual(p["name"], "Web Content (x) y")
        self.assertEqual(p["ticks"], 42)
        self.assertEqual(p["rss"], 250 * tm.PAGE)
        self.assertEqual(p["uid"], os.getuid())

    def test_long_names_are_taken_from_the_command_line(self):
        fake_proc(self.tmp, 7, "firefox-bin-long", 1, 1, 10, argv0="/usr/lib/firefox/firefox-bin-longer-name")
        self.assertEqual(tm.read_process(self.tmp, 7)["name"], "firefox-bin-longer-name")

    def test_vanished_or_broken_processes_are_skipped(self):
        self.assertIsNone(tm.read_process(self.tmp, 999))
        os.makedirs(os.path.join(self.tmp, "5"))
        with open(os.path.join(self.tmp, "5", "stat"), "w") as f:
            f.write("5 (broken")
        self.assertIsNone(tm.read_process(self.tmp, 5))
        fake_proc(self.tmp, 6, "ok", 1, 1, 1)
        os.makedirs(os.path.join(self.tmp, "self"))
        self.assertEqual(list(tm.read_processes(self.tmp)), [6])

    def test_cpu_percent(self):
        prev = {"ticks": 100}
        cur = {"ticks": 100 + tm.CLK}  # one second of CPU ...
        self.assertAlmostEqual(tm.cpu_percent(prev, cur, 2.0), 50.0)  # ... in two seconds
        self.assertEqual(tm.cpu_percent(None, cur, 2.0), 0.0)
        self.assertEqual(tm.cpu_percent(prev, cur, 0), 0.0)
        self.assertEqual(tm.cpu_percent({"ticks": 500}, cur, 2.0), 0.0, "never negative")

    def test_machine_totals(self):
        with open(os.path.join(self.tmp, "stat"), "w") as f:
            f.write("cpu  100 0 100 700 100 0 0 0 0 0\ncpu0 1 1 1 1 1 1 1 1 1 1\n")
        with open(os.path.join(self.tmp, "meminfo"), "w") as f:
            f.write("MemTotal:       4000000 kB\nMemFree:         100000 kB\nMemAvailable:   1000000 kB\n")
        self.assertEqual(tm.read_cpu_times(self.tmp), (200, 1000))
        self.assertEqual(tm.read_memory(self.tmp), (3000000 * 1024, 4000000 * 1024))
        self.assertEqual(tm.read_memory(os.path.join(self.tmp, "none")), (0, 0))

    def test_human_sizes(self):
        self.assertEqual(tm.human(512), "512 B")
        self.assertEqual(tm.human(2048), "2.0 KB")
        self.assertEqual(tm.human(5 * 1024 * 1024), "5.0 MB")
        self.assertEqual(tm.human(3 * 1024 ** 3), "3.0 GB")

    def test_it_reads_the_real_proc_too(self):
        procs = tm.read_processes()
        self.assertIn(os.getpid(), procs)
        self.assertGreater(procs[os.getpid()]["rss"], 0)

    def test_ending_a_task_politely_and_by_force(self):
        for force, expected in ((False, -signal.SIGTERM), (True, -signal.SIGKILL)):
            child = subprocess.Popen(["sleep", "60"])
            self.addCleanup(child.kill)
            tm.terminate(child.pid, force)
            self.assertEqual(child.wait(timeout=10), expected)

    def test_it_never_ends_init_or_itself(self):
        for pid in (1, os.getpid()):
            with self.assertRaises(ValueError):
                tm.terminate(pid)
            with self.assertRaises(ValueError):
                tm.terminate(pid, True)

    def test_the_window_builds_when_a_display_exists(self):
        try:
            import gi
            gi.require_version("Gtk", "3.0")
            from gi.repository import Gtk
            ok = Gtk.init_check()[0]
        except (ImportError, ValueError):
            ok = False
        if not ok:
            self.skipTest("no graphical session")
        proc = subprocess.Popen(["python3", "-W", "ignore", os.path.join(BIN, "nema-taskmgr")],
                                env=dict(os.environ, NEMA_SHARE=DATA), stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, text=True)
        self.addCleanup(lambda: proc.poll() is None and proc.kill())
        try:
            proc.wait(timeout=3)
            self.fail("the task manager exited by itself: " + proc.stderr.read())
        except subprocess.TimeoutExpired:
            pass  # still running with its window open
        proc.terminate()
        _out, err = proc.communicate(timeout=10)
        self.assertNotIn("Traceback", err)


if __name__ == "__main__":
    unittest.main()
