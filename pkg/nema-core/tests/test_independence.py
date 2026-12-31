"""Nema Desktop depends on no other desktop: Nema Files is the file manager and draws the icons.

Also: the right-click entries "Open as Administrator" that Nema Files shows (its own .action files).
"""
import glob
import os
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

AUTOSTART = os.path.join(ROOT, "build", "bin", "nema-autostart")


def text_files():
    for folder, dirs, names in os.walk(ROOT):
        dirs[:] = [d for d in dirs if d not in (".git", "__pycache__", "tests", "assets")]
        for name in names:
            path = os.path.join(folder, name)
            if name == "CHANGELOG.md" or name.endswith((".png", ".svg", ".xpm", ".zip", ".mo")):
                continue
            yield path


class Independence(unittest.TestCase):
    def test_no_other_desktop_is_named_anywhere(self):
        pattern = re.compile(r"\b(nemo|thunar|pcmanfm|dolphin|nautilus|caja)\b", re.I)
        for path in text_files():
            try:
                with open(path, encoding="utf-8") as f:
                    text = f.read()
            except (UnicodeDecodeError, OSError):
                continue
            self.assertIsNone(pattern.search(text), "%s names another desktop's file manager" % path)

    def test_start_favorites_name_no_other_desktop(self):
        path = os.path.join(ROOT, "..", "nema-start", "nema_start", "core.py")
        if not os.path.exists(path):
            self.skipTest("nema-start sources are not next to nema-core")
        with open(path, encoding="utf-8") as f:
            self.assertNotRegex(f.read(), r"\b(nemo|thunar|pcmanfm|dolphin|nautilus|caja)\b")

    def test_packaging_needs_nema_files_and_no_nemo(self):
        with open(os.path.join(ROOT, "PKGBUILD")) as f:
            pkg = f.read()
        depends = pkg[pkg.index("depends=("):pkg.index("makedepends")]
        self.assertIn("'nema-files'", depends)
        self.assertNotIn("nemo", pkg)

    def run_open(self, programs):
        tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, tmp, True)
        for name in programs:
            path = os.path.join(tmp, name)
            with open(path, "w") as f:
                f.write('#!/bin/sh\necho "%s $*" > "%s/ran"\n' % (name, tmp))
            os.chmod(path, 0o755)
        env = {"PATH": tmp + ":/usr/bin:/bin", "HOME": tmp, "NEMA_CONF": tmp}
        r = subprocess.run(["/bin/sh", os.path.join(ROOT, "bin", "nema-open"), "files", "/some/where"],
                           env=env, capture_output=True, text=True, timeout=30)
        ran = os.path.join(tmp, "ran")
        return r, open(ran).read().strip() if os.path.exists(ran) else None

    def test_nema_open_files_calls_nema_files(self):
        r, ran = self.run_open(["nema-files"])
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(ran, "nema-files /some/where")

    def test_nema_open_files_never_falls_back_to_another_file_manager(self):
        r, ran = self.run_open(["nemo", "thunar", "pcmanfm", "dolphin"])
        self.assertEqual(r.returncode, 1)
        self.assertIsNone(ran)

    def test_nema_open_terminal_has_no_generic_alternative(self):
        with open(os.path.join(ROOT, "bin", "nema-open")) as f:
            self.assertNotIn("x-terminal-emulator", f.read())


class DesktopIcons(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.nema = os.path.join(self.tmp, "nema")
        self.bin = os.path.join(self.tmp, "bin")
        for d in (self.nema, self.bin, os.path.join(self.tmp, "etc"), os.path.join(self.tmp, "home")):
            os.makedirs(d)
        shutil.copy(os.path.join(ROOT, "data", "autostart", "nema-desktop-icons.desktop"), self.nema)
        self.env = {"PATH": self.bin, "XDG_CURRENT_DESKTOP": "Nema:IceWM", "XDG_CONFIG_DIRS": os.path.join(self.tmp, "etc"),
                    "XDG_CONFIG_HOME": os.path.join(self.tmp, "home"), "NEMA_COMPONENTS_DIR": self.nema,
                    "XDG_CACHE_HOME": os.path.join(self.tmp, "cache")}

    def tool(self, *args):
        return subprocess.run([AUTOSTART] + list(args), env=self.env, capture_output=True, text=True, timeout=30)

    def verdict(self):
        """(start?, reason) of the desktop icons component."""
        for line in self.tool("--list").stdout.splitlines():
            words = line.split(None, 6)
            if words[1] == "nema-desktop-icons":
                return words[0] == "start", words[6] if len(words) > 6 else ""
        self.fail("nema-desktop-icons is not listed")

    def test_nema_files_draws_the_desktop_in_the_nema_session(self):
        path = os.path.join(self.bin, "nema-files")
        with open(path, "w") as f:
            f.write("#!/bin/sh\n")
        os.chmod(path, 0o755)
        ok, why = self.verdict()
        self.assertTrue(ok, why)
        with open(os.path.join(self.nema, "nema-desktop-icons.desktop"), encoding="utf-8") as f:
            self.assertIn("\nExec=nema-files --desktop\n", f.read())
        self.assertEqual(self.tool("--provides", "desktop-icons").returncode, 0)

    def test_nothing_starts_when_nema_files_is_missing(self):
        ok, why = self.verdict()
        self.assertFalse(ok)
        self.assertIn("nema-files", why)


class FilesActions(unittest.TestCase):
    """The .action files Nema Files reads from /usr/share/nema-files/actions (README of nema-files)."""

    def load(self):
        out = {}
        for path in glob.glob(os.path.join(ROOT, "data", "nema-files-actions", "*.action")):
            keys = {}
            for line in open(path, encoding="utf-8"):
                line = line.rstrip("\n")
                if "=" in line and not line.startswith("["):
                    k, v = line.split("=", 1)
                    keys[k] = v
            out[os.path.basename(path)] = keys
        return out

    def test_three_actions_with_the_right_scope(self):
        a = self.load()
        self.assertEqual(set(a), {"nema-admin-open.action", "nema-admin-here.action", "nema-admin-edit.action"})
        o, h, e = a["nema-admin-open.action"], a["nema-admin-here.action"], a["nema-admin-edit.action"]
        self.assertEqual((o["Exec"], o["Selection"], o["Folder"]), ("nema-admin files %f", "one", "yes"))
        self.assertEqual((h["Exec"], h["Selection"]), ("nema-admin files %d", "none"))
        self.assertEqual((e["Exec"], e["Selection"], e["Folder"]), ("nema-admin edit %F", "any", "no"))
        for keys in a.values():
            self.assertEqual(keys["TryExec"], "nema-admin")
            self.assertIn("Name[ar]", keys)


if __name__ == "__main__":
    unittest.main()
