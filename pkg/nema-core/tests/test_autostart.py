import os
import stat
import subprocess
import tempfile
import unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
TOOL = os.path.join(ROOT, "build", "bin", "nema-autostart")


class Sandbox(unittest.TestCase):
    """A fake system: component folders and a PATH with the programs that are 'installed'."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        t = self.tmp.name
        self.nema, self.etc, self.home, self.bin = (os.path.join(t, d) for d in ("nema", "etc", "home", "bin"))
        for d in (self.nema, self.etc, os.path.join(self.home, "autostart"), self.bin):
            os.makedirs(d)
        self.env = {"PATH": self.bin, "XDG_CURRENT_DESKTOP": "Nema:IceWM", "XDG_CONFIG_DIRS": self.etc,
                    "XDG_CONFIG_HOME": self.home, "NEMA_COMPONENTS_DIR": self.nema,
                    "XDG_CACHE_HOME": os.path.join(t, "cache")}
        os.makedirs(self.etc + "/autostart")

    def tearDown(self):
        self.tmp.cleanup()

    def program(self, name, body="sleep 30"):
        path = os.path.join(self.bin, name)
        with open(path, "w") as handle:
            handle.write("#!/bin/sh\n" + body + "\n")
        os.chmod(path, 0o755)
        return path

    def component(self, where, cid, exec_, **keys):
        folder = {"nema": self.nema, "etc": self.etc + "/autostart", "home": self.home + "/autostart"}[where]
        lines = ["[Desktop Entry]", "Type=Application", "Name=" + cid, "Exec=" + exec_]
        lines += ["%s=%s" % (k.replace("_", "-"), v) for k, v in keys.items()]
        with open(os.path.join(folder, cid + ".desktop"), "w") as handle:
            handle.write("\n".join(lines) + "\n")

    def tool(self, *args, disabled=()):
        env = dict(self.env, NEMA_DISABLE=" ".join(disabled))
        return subprocess.run([TOOL] + list(args), env=env, capture_output=True, text=True, timeout=30)

    def listing(self, disabled=()):
        """(start?, id, reason) for every component, in start order."""
        rows = []
        for line in self.tool("--list", disabled=disabled).stdout.splitlines():
            words = line.split(None, 6)        # start|skip id prio N phase N reason
            rows.append((words[0] == "start", words[1], words[6] if len(words) > 6 else ""))
        return rows

    def started(self, disabled=()):
        return {cid for ok, cid, _ in self.listing(disabled) if ok}

    def reasons(self, disabled=()):
        return {cid: reason for ok, cid, reason in self.listing(disabled) if not ok}


class Plan(Sandbox):
    def test_a_new_component_starts_with_no_other_change(self):
        self.program("xyz-new-tool")
        self.component("etc", "xyz", "xyz-new-tool --flag %U", OnlyShowIn="Nema;")
        self.assertEqual(self.started(), {"xyz"})

    def test_panel_replaces_the_fallbacks(self):
        for p in ("nema-panel", "dunst", "volumeicon", "nm-applet"):
            self.program(p)
        self.component("etc", "nema-panel", "nema-panel", X_Nema_Provides="taskbar;notifications;tray;volume",
                       X_Nema_Priority=100, X_Nema_Phase=1)
        self.component("nema", "dunst", "dunst", X_Nema_Provides="notifications", X_Nema_Priority=10, X_Nema_Phase=1)
        self.component("nema", "volumeicon", "volumeicon", X_Nema_Provides="volume", X_Nema_Priority=10)
        self.component("nema", "nm-applet", "nm-applet", X_Nema_Provides="network-applet")
        self.assertEqual(self.started(), {"nema-panel", "nm-applet"})
        self.assertIn("provided by nema-panel", self.reasons()["dunst"])

    def test_fallback_runs_when_the_panel_is_not_installed(self):
        for p in ("dunst", "volumeicon"):
            self.program(p)
        self.component("etc", "nema-panel", "nema-panel", X_Nema_Provides="notifications;volume", X_Nema_Priority=100)
        self.component("nema", "dunst", "dunst", X_Nema_Provides="notifications", X_Nema_Priority=10)
        self.component("nema", "volumeicon", "volumeicon", X_Nema_Provides="volume", X_Nema_Priority=10)
        self.assertEqual(self.started(), {"dunst", "volumeicon"})
        self.assertIn("not installed", self.reasons()["nema-panel"])

    def test_unknown_programs_get_their_capability_from_the_table(self):
        self.program("picom")
        self.program("nema-picom")
        self.component("nema", "nema-compositor", "nema-picom", X_Nema_Provides="compositor", X_Nema_Priority=60)
        self.component("etc", "picom", "picom")            # the distribution's own autostart file
        self.assertEqual(self.started(), {"nema-compositor"})

    def test_disable_by_id_program_or_capability(self):
        self.program("dunst")
        self.component("nema", "nema-dunst", "dunst", X_Nema_Provides="notifications")
        for word in ("nema-dunst", "dunst", "notifications"):
            self.assertEqual(self.started([word]), set(), word)
        self.assertEqual(self.started(), {"nema-dunst"})

    def test_conditions(self):
        for p in ("a", "b", "c", "d", "e"):
            self.program(p)
        self.component("etc", "only-gnome", "a", OnlyShowIn="GNOME;")
        self.component("etc", "not-icewm", "b", NotShowIn="IceWM;")
        self.component("etc", "hidden", "c", Hidden="true")
        self.component("etc", "disabled", "d", X_GNOME_Autostart_enabled="false")
        self.component("etc", "needs-missing", "e", TryExec="nothing-here")
        self.component("etc", "fine", "a")
        self.component("etc", "missing-exec", "no-such-program")
        self.assertEqual(self.started(), {"fine"})

    def test_user_file_overrides_the_system_one(self):
        self.program("a")
        self.component("etc", "thing", "a")
        self.assertEqual(self.started(), {"thing"})
        self.component("home", "thing", "a", Hidden="true")
        self.assertEqual(self.started(), set())

    def test_phase_and_priority_order(self):
        for p in ("a", "b", "c", "d"):
            self.program(p)
        self.component("etc", "late", "d", X_Nema_Phase=3)
        self.component("etc", "early", "b", X_Nema_Phase=0)
        self.component("etc", "mid-high", "c", X_Nema_Priority=90)
        self.component("etc", "mid-low", "a", X_Nema_Priority=10)
        order = [cid for ok, cid, _ in self.listing() if ok]
        self.assertEqual(order, ["early", "mid-high", "mid-low", "late"])

    def test_same_command_is_not_started_twice(self):
        self.program("a")
        self.component("etc", "one", "a --x")
        self.component("etc", "two", "a --x")
        self.assertEqual(len(self.started()), 1)

    def test_provides_capability(self):
        self.program("nema-panel")
        self.component("etc", "nema-panel", "nema-panel", X_Nema_Provides="taskbar")
        self.assertEqual(self.tool("--provides", "taskbar").returncode, 0)
        self.assertEqual(self.tool("--provides", "taskbar", disabled=["nema-panel"]).returncode, 1)
        self.assertEqual(self.tool("--provides", "filemanager").returncode, 1)

    def test_damaged_files_do_not_break_the_plan(self):
        with open(self.etc + "/autostart/garbage.desktop", "wb") as handle:
            handle.write(b"\xff\xfe not a desktop file \x00")
        self.program("a")
        self.component("etc", "fine", "a")
        self.assertEqual(self.started(), {"fine"})


if __name__ == "__main__":
    unittest.main()
