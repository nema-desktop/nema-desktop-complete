import importlib.machinery
import importlib.util
import os
import stat
import sys
import tempfile
import time
import unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
loader = importlib.machinery.SourceFileLoader("nema_autostart", os.path.join(ROOT, "bin", "nema-autostart"))
spec = importlib.util.spec_from_loader("nema_autostart", loader)
na = importlib.util.module_from_spec(spec)
loader.exec_module(na)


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

    def started(self, disabled=()):
        return {c.id for c, ok, _ in na.plan(na.collect(self.env), self.env, list(disabled)) if ok}

    def reasons(self, disabled=()):
        return {c.id: r for c, ok, r in na.plan(na.collect(self.env), self.env, list(disabled)) if not ok}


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
        order = [c.id for c, ok, _ in na.plan(na.collect(self.env), self.env, []) if ok]
        self.assertEqual(order, ["early", "mid-high", "mid-low", "late"])

    def test_same_command_is_not_started_twice(self):
        self.program("a")
        self.component("etc", "one", "a --x")
        self.component("etc", "two", "a --x")
        self.assertEqual(len(self.started()), 1)

    def test_provides_capability(self):
        self.program("nema-panel")
        self.component("etc", "nema-panel", "nema-panel", X_Nema_Provides="taskbar")
        self.assertTrue(na.provides_capability("taskbar", self.env, []))
        self.assertFalse(na.provides_capability("taskbar", self.env, ["nema-panel"]))
        self.assertFalse(na.provides_capability("filemanager", self.env, []))

    def test_exec_parsing(self):
        self.assertEqual(na.exec_argv('/usr/bin/foo --a "b c" %U %%x %i'), ["/usr/bin/foo", "--a", "b c", "%x"])
        self.assertEqual(na.exec_argv("broken 'quote"), [])
        self.assertEqual(na.exec_argv(""), [])

    def test_damaged_files_do_not_break_the_plan(self):
        with open(self.etc + "/autostart/garbage.desktop", "wb") as handle:
            handle.write(b"\xff\xfe not a desktop file \x00")
        self.program("a")
        self.component("etc", "fine", "a")
        self.assertEqual(self.started(), {"fine"})


class FakeProc:
    def __init__(self, codes):
        self.codes, self.pid = list(codes), 1000

    def poll(self):
        return self.codes.pop(0) if self.codes else None


class Supervision(Sandbox):
    def runner(self, procs):
        clock = {"t": 0.0}
        spawned = []

        def spawn(comp):
            proc = procs.pop(0) if procs else FakeProc([])
            spawned.append(comp.id)
            return proc

        class Log:
            mode = "a"
            def write(self, text): pass
            def flush(self): pass

        runner = na.Runner(self.env, Log(), clock=lambda: clock["t"], spawn=spawn)
        return runner, clock, spawned

    def test_a_crashing_component_is_restarted_then_given_up(self):
        self.program("a")
        self.component("etc", "svc", "a", X_Nema_Restart="true")
        comp, ok, reason = na.plan(na.collect(self.env), self.env, [])[0]
        crashing = [FakeProc([1]) for _ in range(10)]
        runner, clock, spawned = self.runner(crashing)
        runner.add(comp, ok, reason)
        for _ in range(10):
            clock["t"] += 1
            runner.tick()
        self.assertEqual(len(spawned), na.RESTART_LIMIT)
        self.assertEqual(runner.status()["svc"]["state"], "gave up")

    def test_a_stable_component_is_restarted_forever(self):
        self.program("a")
        self.component("etc", "svc", "a", X_Nema_Restart="true")
        comp, ok, reason = na.plan(na.collect(self.env), self.env, [])[0]
        runner, clock, spawned = self.runner([FakeProc([1]) for _ in range(20)])
        runner.add(comp, ok, reason)
        for _ in range(12):
            clock["t"] += 100                     # crashes far apart: never "too fast"
            runner.tick()
        self.assertGreater(len(spawned), na.RESTART_LIMIT)
        self.assertEqual(runner.status()["svc"]["state"], "running")

    def test_components_without_restart_are_left_alone(self):
        self.program("a")
        self.component("etc", "oneshot", "a")
        comp, ok, reason = na.plan(na.collect(self.env), self.env, [])[0]
        runner, clock, spawned = self.runner([FakeProc([0])])
        runner.add(comp, ok, reason)
        runner.tick()
        self.assertEqual(spawned, ["oneshot"])
        self.assertEqual(runner.status()["oneshot"]["state"], "exited")

    def test_a_component_that_cannot_start_does_not_stop_the_others(self):
        self.program("a")
        self.program("b")
        self.component("etc", "x-bad", "a")
        self.component("etc", "y-good", "b")
        plans = na.plan(na.collect(self.env), self.env, [])

        def spawn(comp):
            if comp.id == "x-bad":
                raise OSError("boom")
            return FakeProc([])

        class Log:
            mode = "a"
            def write(self, t): pass
            def flush(self): pass

        runner = na.Runner(self.env, Log(), spawn=spawn)
        for comp, ok, reason in plans:
            runner.add(comp, ok, reason)
        status = runner.status()
        self.assertEqual(status["x-bad"]["state"], "failed")
        self.assertEqual(status["y-good"]["state"], "running")

    def test_real_processes(self):
        self.program("quick", "exit 3")
        self.program("steady", "sleep 5")
        self.component("etc", "quick", "quick", X_Nema_Restart="true")
        self.component("etc", "steady", "steady")
        os.makedirs(na.cache_dir(self.env), exist_ok=True)
        with open(os.path.join(na.cache_dir(self.env), "apps.log"), "a") as log:
            runner = na.Runner(self.env, log)
            for comp, ok, reason in na.plan(na.collect(self.env), self.env, []):
                runner.add(comp, ok, reason)
            for _ in range(30):
                time.sleep(0.1)
                runner.tick()
            status = runner.status()
            for item in runner.items.values():
                if item["proc"]:
                    item["proc"].kill()
        self.assertEqual(status["steady"]["state"], "running")
        self.assertEqual(status["quick"]["state"], "gave up")
        self.assertEqual(status["quick"]["restarts"], na.RESTART_LIMIT - 1)


if __name__ == "__main__":
    unittest.main()
