import os
import subprocess
import tempfile
import unittest

BIN = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "bin")


class Extras(unittest.TestCase):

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
            run = lambda: subprocess.run([os.path.join(BIN, "..", "build", "bin", "nema-fix"), "--quiet"], env=env, check=True)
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


