"""Drag-to-snap (nema-edge-snap) and the task manager (nema-taskmgr)."""
import os
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "bin")
DATA = os.path.join(ROOT, "data")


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
            env = dict(env, NEMA_DISABLE=" ".join(disabled))
            out = subprocess.run([os.path.join(ROOT, "build", "bin", "nema-autostart"), "--list"], env=env,
                                 capture_output=True, text=True, timeout=30).stdout
            return {line.split()[1]: line.split()[0] == "start" for line in out.splitlines()}["nema-edge-snap"]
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
        with open(os.path.join(ROOT, "src", "tools", "nema-taskmgr.c"), encoding="utf-8") as f:
            code = f.read()
        wanted = set(re.findall(r'\btr\("((?:[^"\\]|\\.)*)",', code))
        wanted |= set(re.findall(r'add_column\("([^"]+)"', code)) - {"PID"}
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


if __name__ == "__main__":
    unittest.main()
