import os
import subprocess
import tempfile
import unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
SCRIPT = os.path.join(ROOT, "bin", "nema-hide-wm-sessions")

ICEWM = "[Desktop Entry]\nName=IceWM Session\nComment=Ice Window Manager\nExec=icewm-session\nTryExec=icewm-session\nType=Application\n"
NEMA = "[Desktop Entry]\nName=Nema Desktop\nExec=nema-launch\nType=Application\nDesktopNames=Nema;IceWM\n"
OPENBOX = "[Desktop Entry]\nName=Openbox\nExec=openbox-session\nType=Application\n"


class HideSessions(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = self.tmp.name
        self.env = dict(os.environ, NEMA_XSESSIONS_DIR=self.dir)

    def tearDown(self):
        self.tmp.cleanup()

    def put(self, name, text):
        with open(os.path.join(self.dir, name), "w") as handle:
            handle.write(text)

    def read(self, name):
        with open(os.path.join(self.dir, name)) as handle:
            return handle.read()

    def run_script(self, *args):
        return subprocess.run([SCRIPT, *args], env=self.env, capture_output=True, text=True)

    def test_hides_icewm_only(self):
        self.put("icewm-session.desktop", ICEWM)
        self.put("icewm.desktop", ICEWM.replace("icewm-session", "/usr/bin/icewm"))
        self.put("nema-desktop.desktop", NEMA)
        self.put("openbox.desktop", OPENBOX)
        self.run_script()
        for name in ("icewm-session.desktop", "icewm.desktop"):
            text = self.read(name)
            self.assertIn("NoDisplay=true", text)
            self.assertIn("Hidden=true", text)
        self.assertEqual(self.read("nema-desktop.desktop"), NEMA)
        self.assertEqual(self.read("openbox.desktop"), OPENBOX)

    def test_idempotent(self):
        self.put("icewm-session.desktop", ICEWM)
        self.run_script()
        once = self.read("icewm-session.desktop")
        out = self.run_script().stdout
        self.assertEqual(self.read("icewm-session.desktop"), once)
        self.assertIn("already hidden", out)
        self.assertEqual(once.count("NoDisplay="), 1)

    def test_restore_is_exact(self):
        self.put("icewm-session.desktop", ICEWM)
        self.run_script()
        self.run_script("--restore")
        self.assertEqual(self.read("icewm-session.desktop"), ICEWM)

    def test_existing_flags_are_replaced_and_restored(self):
        original = ICEWM.replace("Type=Application\n", "Type=Application\nNoDisplay=false\nHidden=false\n")
        self.put("icewm-session.desktop", original)
        self.run_script()
        text = self.read("icewm-session.desktop")
        self.assertEqual(text.count("\nNoDisplay=true"), 1)
        self.assertNotIn("\nNoDisplay=false", text)
        self.run_script("--restore")
        self.assertEqual(self.read("icewm-session.desktop"), original)

    def test_file_that_was_already_hidden_by_someone_else_is_left_alone(self):
        text = ICEWM + "NoDisplay=true\n"
        self.put("icewm-session.desktop", text)
        self.run_script()
        self.assertEqual(self.read("icewm-session.desktop"), text)
        self.run_script("--restore")
        self.assertEqual(self.read("icewm-session.desktop"), text)

    def test_reapplied_after_icewm_upgrade(self):
        self.put("icewm-session.desktop", ICEWM)
        self.run_script()
        self.put("icewm-session.desktop", ICEWM)          # the package rewrote its file
        self.run_script()
        self.assertIn("NoDisplay=true", self.read("icewm-session.desktop"))

    def test_status_counts_visible_sessions(self):
        self.put("icewm-session.desktop", ICEWM)
        self.put("nema-desktop.desktop", NEMA)
        r = self.run_script("--status")
        self.assertEqual(r.returncode, 1)
        self.assertIn("VISIBLE", r.stdout)
        self.run_script()
        r = self.run_script("--status")
        self.assertEqual(r.returncode, 0)
        self.assertIn("hidden", r.stdout)

    def test_missing_directory_is_not_an_error(self):
        self.env["NEMA_XSESSIONS_DIR"] = os.path.join(self.dir, "nope")
        self.assertEqual(self.run_script().returncode, 0)

    def test_no_trailing_newline_and_crlf_free(self):
        self.put("icewm-session.desktop", ICEWM.rstrip("\n"))
        self.run_script()
        self.run_script("--restore")
        self.assertEqual(self.read("icewm-session.desktop").rstrip("\n"), ICEWM.rstrip("\n"))


if __name__ == "__main__":
    unittest.main()
