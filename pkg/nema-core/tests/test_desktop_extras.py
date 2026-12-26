import importlib.machinery
import importlib.util
import os
import subprocess
import sys
import tempfile
import unittest

BIN = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "bin")


def load(name):
    loader = importlib.machinery.SourceFileLoader(name.replace("-", "_"), os.path.join(BIN, name))
    module = importlib.util.module_from_spec(importlib.util.spec_from_loader(loader.name, loader))
    loader.exec_module(module)
    return module


class Extras(unittest.TestCase):
    def test_lid_values_are_checked_and_idle_conf_keeps_other_lines(self):
        c = load("nema-control")
        self.assertEqual(c.lid_command("suspend", "ignore")[-2:], ["suspend", "ignore"])
        self.assertRaises(ValueError, c.lid_command, "x; rm -rf /", "lock")
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "idle.conf")
            c.set_key(path, "lock_seconds", 300)
            c.set_key(path, "battery_lock_seconds", 120)
            c.set_key(path, "battery_lock_seconds", 60)
            self.assertEqual(c.get_key(path, "battery_lock_seconds", "0"), "60")
            with open(path) as f:
                self.assertEqual(f.read(), "lock_seconds=300\nbattery_lock_seconds=60\n")

    def test_new_shortcuts_reach_old_users_once(self):
        with tempfile.TemporaryDirectory() as d:
            share, conf = os.path.join(d, "share"), os.path.join(d, "conf")
            for base in (os.path.join(share, "defaults", "icewm"), os.path.join(conf, "icewm")):
                os.makedirs(base)
            keys = os.path.join(conf, "icewm", "keys")
            with open(os.path.join(share, "defaults", "icewm", "keys"), "w") as f:
                f.write('key "Super+e" nema-files\nkey "Super+v" nema-clipboard show\n')
            with open(keys, "w") as f:
                f.write('key "Super+e" my-own-program\n')
            env = dict(os.environ, NEMA_CONF=conf, NEMA_SHARE=share)
            run = lambda: subprocess.run([sys.executable, os.path.join(BIN, "nema-fix"), "--quiet"], env=env, check=True)
            run()
            with open(keys) as f:
                text = f.read()
            self.assertIn("my-own-program", text)
            self.assertIn("Super+v", text)
            with open(keys, "w") as f:
                f.write('key "Super+e" my-own-program\n')     # the user removes Super+v
            run()
            with open(keys) as f:
                self.assertNotIn("Super+v", f.read())

    def test_software_commands_are_safe(self):
        s = load("nema-software")
        out = "extra/vlc 3.0-1 [installed]\n    Player\nextra/gimp 3.0-1\n    Editor\n"
        self.assertEqual(s.parse_search(out), [("vlc", "3.0-1", True, "Player"), ("gimp", "3.0-1", False, "Editor")])
        self.assertEqual(s.command("install", "gtk3", "pacman")[-2:], ["--", "gtk3"])
        for bad in ("-Sy", "a b", "x;rm", ""):
            self.assertRaises(ValueError, s.command, "install", bad, "pacman")
        for action in ("install", "remove"):
            argv = s.preview(action, "vlc", "pacman")
            self.assertEqual(argv[0], "pacman")
            self.assertIn("--print", argv)
            self.assertNotIn("--noconfirm", argv)
            self.assertEqual(argv[-2:], ["--", "vlc"])
        self.assertEqual(s.blocked("remove", ["vlc", "sudo"]), ["sudo"])

    def test_debian_and_fedora(self):
        s = load("nema-software")
        d = s.nema_distro
        with tempfile.NamedTemporaryFile("w+") as f:
            for text, pm in (("ID=arch", "pacman"), ("ID=ubuntu\nID_LIKE=debian", "apt"), ("ID=fedora", "dnf"),
                             ('ID=linuxmint\nID_LIKE="ubuntu debian"', "apt")):
                f.seek(0)
                f.truncate()
                f.write(text)
                f.flush()
                self.assertEqual(d.manager(f.name), pm)
        self.assertEqual([d.admin_group(p) for p in ("apt", "dnf", "pacman")], ["sudo", "wheel", "wheel"])
        self.assertEqual(s.preview("install", "vlc", "apt"), ["apt-get", "-s", "install", "--no-remove", "--", "vlc"])
        self.assertEqual(s.preview("remove", "vlc", "apt"), ["apt-get", "-s", "remove", "--", "vlc"])
        plan = s.planned("Reading...\nRemv sudo [1]\nRemv vlc:amd64 [3]\nConf x\n", "apt")
        self.assertEqual(s.blocked("remove", plan), ["sudo"])
        table = "Removing:\n vlc   x86_64  3.0-1.fc45  fedora  1 MiB\n sudo  x86_64  1.9  fedora  5 MiB\n"
        self.assertEqual(s.planned(table, "dnf"), ["vlc", "sudo"])
        self.assertIn("--assumeno", s.preview("remove", "vlc", "dnf"))

        def run(argv):
            if argv[0] == "dpkg-query":
                return 0, "ii \tvlc\t3.0\tPlayer\nrc \told\t1\tGone\n", ""
            return 0, "vlc - Player\ngimp - Editor\n", ""

        self.assertEqual(s.find("installed", None, "apt", run), [("vlc", "3.0", True, "Player")])
        self.assertEqual([p[2] for p in s.find("featured", ("vlc", "gimp"), "apt", run)], [True, False])
        check = d.pending_updates
        self.assertEqual(check(lambda a: (0, "Inst a [1] (2)\n", ""), "apt")[:2], (0, ["a"]))
        self.assertEqual(check(lambda a: (0, "", ""), "apt")[0], 2)
        self.assertEqual(check(lambda a: (100, "a.x86_64 2 updates\n", ""), "dnf")[:2], (0, ["a.x86_64"]))
        self.assertEqual(check(lambda a: (1, "", "no network"), "dnf")[0], 1)

    def test_music_in_a_browser_does_not_hold_the_lock(self):
        idle = load("nema-idle")

        def session(app, service):
            def out(argv):
                if argv[0] == "gdbus":
                    return service
                if "-root" in argv:
                    return "_NET_ACTIVE_WINDOW(WINDOW): window id # 0x1a"
                if "WM_CLASS" in argv:
                    return 'WM_CLASS(STRING) = "x", "%s"' % app
                return "Corked: no" if "pactl" in argv else ""
            return out

        self.assertFalse(idle.inhibited(session("firefox", "(false,)")))
        self.assertTrue(idle.inhibited(session("firefox", "")))
        self.assertTrue(idle.inhibited(session("mpv", "(false,)")))

    def test_users_are_validated_and_protected(self):
        u = load("nema-users")
        users = u.parse_users("root:x:0:0::/root:/bin/bash\nsma:x:1000:1000:S M:/home/sma:/bin/bash\n"
                              "kid:x:1001:1001::/home/kid:/bin/bash\n", "wheel:x:998:sma\n", "wheel")
        self.assertEqual(users, [("sma", "S M", True), ("kid", "", False)])
        self.assertFalse(u.may_change(users, "sma", "kid"))
        self.assertTrue(u.may_change(users, "kid", "sma"))
        argv, stdin = u.add_command("new", "p w", "New", False)
        self.assertNotIn("p w", argv)
        self.assertEqual(stdin, "new:p w\n")
        self.assertRaises(ValueError, u.add_command, "-x", "p", "", False)
        self.assertRaises(ValueError, u.add_command, "ok", "a\nroot:b", "", False)

    def test_updates_accessibility_and_agent_logic(self):
        u = load("nema-updates")
        self.assertIsNone(u.notice([], set()))
        self.assertIsNone(u.notice(["a 1"], {"a 1", "b 2"}))
        self.assertIn("2", u.notice(["a 1", "c 3"], {"a 1"}))
        self.assertTrue(load("nema-a11y").same("1.30", "1.3"))
        self.assertEqual(load("nema-a11y").commands(2, True), [["nemactl", "set", "appearance.cursor.size", "48"]])
        a = load("nema-auth")
        ids = [("unix-user", {"uid": 0}), ("unix-user", {"uid": 1000})]
        self.assertEqual(a.pick_uid(ids, 1000), 1000)
        self.assertEqual(a.pick_uid(ids, 1001), 0)
        self.assertIsNone(a.pick_uid([("unix-group", {"gid": 998})], 1000))

    def test_cancel_never_reboots_or_shuts_down(self):
        with tempfile.TemporaryDirectory() as d:
            log = os.path.join(d, "log")
            for name, body in (("xmessage", "exit 1"), ("systemctl", 'echo "$@" >>%s' % log)):
                with open(os.path.join(d, name), "w") as f:
                    f.write("#!/bin/sh\n%s\n" % body)
                os.chmod(os.path.join(d, name), 0o755)
            env = dict(os.environ, PATH=d + os.pathsep + os.environ["PATH"])
            env.pop("NEMA_YES", None)
            for action in ("reboot", "poweroff"):
                r = subprocess.run(["sh", os.path.join(BIN, "nema-power"), action], env=env)
                self.assertNotEqual(r.returncode, 0)
            self.assertFalse(os.path.exists(log))

    def test_panel_has_no_fallback_after_nema_power(self):
        path = os.path.join(BIN, "..", "..", "nema-panel", "power.c")
        if not os.path.exists(path):
            self.skipTest("nema-panel sources are not next to nema-core")
        with open(path, encoding="utf-8") as f:
            src = f.read()
        for name in ("reboot", "poweroff"):
            self.assertIn('str_copy(out, n, "nema-power %s --yes"); return true;' % name, src)
            self.assertNotIn('chain_add(out, n, "nema-power %s' % name, src)

    def test_battery_detection(self):
        idle = load("nema-idle")
        with tempfile.TemporaryDirectory() as d:
            os.mkdir(os.path.join(d, "BAT0"))
            with open(os.path.join(d, "BAT0", "status"), "w") as f:
                f.write("Discharging\n")
            self.assertTrue(idle.on_battery(d))
        self.assertFalse(idle.on_battery("/nonexistent"))

    def test_history_is_unique_bounded_and_ignores_blank(self):
        h = load("nema-clipboard").History(limit=2)
        for t in ("a", "b", "a", " ", "c"):
            h.add(t)
        self.assertEqual(h.items, ["c", "a"])

    def test_idle_waits_for_inhibitors_and_full_screen(self):
        idle = load("nema-idle")
        self.assertTrue(idle.inhibited(lambda a: "(true,)" if a[0] == "gdbus" else ""))
        full = lambda a: "" if a[0] == "gdbus" else (
            "x # 0x1a" if "-root" in a else "_NET_WM_STATE_FULLSCREEN")
        self.assertTrue(idle.inhibited(full))
        self.assertFalse(idle.inhibited(lambda a: ""))
