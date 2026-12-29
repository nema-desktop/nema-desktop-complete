"""Tests for the Nema 1.4 tools: i18n, battery, brightness, volume, snapping, theme, fix, idle, theme files."""
import importlib.machinery
import importlib.util
import os
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import textwrap
import time
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "bin")
DATA = os.path.join(ROOT, "data")


def load(name):
    path = os.path.join(BIN, name)
    loader = importlib.machinery.SourceFileLoader(name.replace("-", "_"), path)
    spec = importlib.util.spec_from_loader(loader.name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


class Env(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.conf = os.path.join(self.tmp, "conf")
        os.makedirs(self.conf)
        self.fakebin = os.path.join(self.tmp, "fakebin")
        os.makedirs(self.fakebin)
        self.env = dict(os.environ, PATH="%s:%s:%s" % (self.fakebin, BIN, os.environ["PATH"]),
                        NEMA_SHARE=DATA, NEMA_CONF=self.conf, HOME=self.tmp,
                        GTK_CONFIG_HOME=os.path.join(self.tmp, "gtk"), XDG_CONFIG_HOME=self.tmp,
                        NEMA_THEME_NO_RESTART="1")
        for k in ("DISPLAY", "LANG", "LC_ALL", "LANGUAGE", "NEMA_LANG", "LC_MESSAGES"):
            self.env.pop(k, None)

    def run_cmd(self, *args, env=None, **kw):
        e = dict(self.env)
        e.update(env or {})
        return subprocess.run(list(args), env=e, capture_output=True, text=True, timeout=60, **kw)

    def fake(self, name, script):
        p = os.path.join(self.fakebin, name)
        with open(p, "w") as f:
            f.write("#!/bin/sh\n" + textwrap.dedent(script))
        os.chmod(p, 0o755)


class I18n(Env):
    def test_arabic_and_fallback(self):
        self.assertEqual(self.run_cmd("nema-t", "Shut down", env={"NEMA_LANG": "ar"}).stdout.strip(), "إيقاف التشغيل")
        self.assertEqual(self.run_cmd("nema-t", "Shut down", env={"LANG": "en_US.UTF-8"}).stdout.strip(), "Shut down")
        self.assertEqual(self.run_cmd("nema-t", "Unknown text", env={"LANG": "ar_EG.UTF-8"}).stdout.strip(), "Unknown text")

    def test_format_args(self):
        out = self.run_cmd("nema-t", "%s%% left. Plug in the charger.", "20", env={"LC_ALL": "ar_EG.UTF-8"}).stdout.strip()
        self.assertIn("20%", out)
        self.assertRegex(out, "[\u0600-\u06FF]")

    def test_language_from_nema_conf(self):
        with open(os.path.join(self.conf, "nema.conf"), "w") as f:
            f.write('NEMA_LANG="ar"\n')
        self.assertEqual(self.run_cmd("nema-t", "Cancel").stdout.strip(), "إلغاء")

    def test_every_dialog_string_is_translated(self):
        keys = {l.split("\t")[0] for l in open(os.path.join(DATA, "i18n", "ar.tsv"), encoding="utf-8")
                if "\t" in l and not l.startswith("#")}
        for k in ("Lock", "Log out", "Suspend", "Restart", "Shut down", "Cancel", "Yes", "Volume", "Muted",
                  "Brightness", "Battery low", "Battery critical", "Battery fully charged",
                  "Nema Desktop: power options", "Theme: light", "Theme: dark"):
            self.assertIn(k, keys)


class Battery(Env):
    def test_low_critical_full_sequence(self):
        ps = os.path.join(self.tmp, "ps", "BAT0")
        os.makedirs(ps)
        log = os.path.join(self.tmp, "log")
        notif = os.path.join(self.tmp, "notif")
        with open(notif, "w") as f:
            f.write('#!/bin/sh\necho "$1|$2" >> %s\n' % log)
        os.chmod(notif, 0o755)

        def setb(cap, st):
            open(os.path.join(ps, "capacity"), "w").write(str(cap))
            open(os.path.join(ps, "status"), "w").write(st)
        setb(50, "Discharging")
        env = dict(self.env, NEMA_POWER_SUPPLY=os.path.dirname(ps), NEMA_BATTERY_NOTIFY=notif,
                   NEMA_BATTERY_INTERVAL="0.2")
        p = subprocess.Popen(["sh", os.path.join(BIN, "nema-battery")], env=env)
        try:
            for cap, st in ((19, "Discharging"), (18, "Discharging"), (7, "Discharging"), (7, "Discharging"),
                            (60, "Charging"), (100, "Full")):
                setb(cap, st)
                time.sleep(0.5)
        finally:
            p.terminate()
            p.wait()
        lines = open(log).read().splitlines()
        self.assertEqual(lines, ["normal|Battery low", "critical|Battery critical", "low|Battery fully charged"])

    def test_no_battery_is_quiet(self):
        r = self.run_cmd("sh", os.path.join(BIN, "nema-battery"), env={
            "NEMA_POWER_SUPPLY": self.tmp, "NEMA_BATTERY_ONCE": "1"})
        self.assertEqual(r.returncode, 0)


class Brightness(Env):
    def setUp(self):
        super().setUp()
        self.bl = os.path.join(self.tmp, "bl")
        os.makedirs(self.bl)
        open(os.path.join(self.bl, "max_brightness"), "w").write("100")
        open(os.path.join(self.bl, "brightness"), "w").write("50")
        self.env["NEMA_BACKLIGHT_DIR"] = self.bl

    def val(self):
        return int(open(os.path.join(self.bl, "brightness")).read())

    def test_up_down_floor(self):
        self.run_cmd("nema-brightness", "up")
        self.assertEqual(self.val(), 55)
        self.run_cmd("nema-brightness", "set", "2")
        self.run_cmd("nema-brightness", "down")
        self.assertEqual(self.val(), 1, "never fully black")
        self.run_cmd("nema-brightness", "set", "500")
        self.assertEqual(self.val(), 100)

    def test_scaling_and_get(self):
        open(os.path.join(self.bl, "max_brightness"), "w").write("255")
        self.run_cmd("nema-brightness", "set", "40")
        self.assertEqual(self.val(), 102)
        self.assertEqual(self.run_cmd("nema-brightness", "get").stdout.strip(), "40")

    def test_bad_usage(self):
        self.assertEqual(self.run_cmd("nema-brightness", "bogus").returncode, 2)
        self.assertEqual(self.run_cmd("nema-brightness", "set", "x").returncode, 2)


class Volume(Env):
    def test_wpctl_backend(self):
        st = os.path.join(self.tmp, "wp")
        open(st, "w").write("0.45 ")
        self.fake("wpctl", r'''
            st=%s
            case "$1" in
             status) exit 0;;
             set-volume) shift; [ "$1" = -l ] && shift 2
               sub=$(echo "$2" | tr -d '%%+-'); cur=$(awk '{print $1}' $st)
               case "$2" in *+) new=$(awk -v c=$cur -v s=$sub 'BEGIN{v=c+s/100; if(v>1)v=1; print v}');;
                            *-) new=$(awk -v c=$cur -v s=$sub 'BEGIN{v=c-s/100; if(v<0)v=0; print v}');; esac
               echo "$new $(awk '{print $2}' $st)" > $st;;
             set-mute) cur=$(awk '{print $1}' $st); m=$(awk '{print $2}' $st)
               case "$3" in toggle) [ "$m" = "[MUTED]" ] && m="" || m="[MUTED]";; 0) m="";; 1) m="[MUTED]";; esac
               echo "$cur $m" > $st;;
             get-volume) echo "Volume: $(cat $st)";;
            esac''' % st)
        self.run_cmd("nema-volume", "up")
        self.assertEqual(open(st).read().split()[0], "0.5")
        self.run_cmd("nema-volume", "mute")
        self.assertIn("MUTED", open(st).read())
        self.run_cmd("nema-volume", "up")
        self.assertNotIn("MUTED", open(st).read(), "volume up unmutes")
        for _ in range(15):
            self.run_cmd("nema-volume", "up")
        self.assertEqual(float(open(st).read().split()[0]), 1.0, "capped at 100%")

    def test_usage(self):
        self.assertEqual(self.run_cmd("nema-volume", "bogus").returncode, 2)


class Snap(unittest.TestCase):
    snap = load("nema-snap")

    def test_rects(self):
        a = (0, 0, 1280, 700)
        r = self.snap.snap_rect
        self.assertEqual(r("left", a), (0, 0, 640, 700))
        self.assertEqual(r("right", a), (640, 0, 640, 700))
        self.assertEqual(r("topleft", a), (0, 0, 640, 350))
        self.assertEqual(r("bottomright", a), (640, 350, 640, 350))
        self.assertEqual(r("top", a), (0, 0, 1280, 350))

    def test_odd_sizes_cover_the_area(self):
        a = (10, 20, 1001, 701)
        l, rr = self.snap.snap_rect("left", a), self.snap.snap_rect("right", a)
        self.assertEqual(l[2] + rr[2], 1001)
        self.assertEqual(rr[0], l[0] + l[2])

    def test_workarea_clipping_and_monitors(self):
        mons = self.snap.parse_monitors("Screen 0: x\nHDMI-1 connected primary 1920x1080+0+0 (n)\n"
                                        "DP-1 connected 1280x1024+1920+0 (n)\nVGA-1 disconnected (n)\n")
        self.assertEqual(mons, [(0, 0, 1920, 1080), (1920, 0, 1280, 1024)])
        wa = (0, 0, 3200, 1040)
        self.assertEqual(self.snap.intersect(mons[0], wa), (0, 0, 1920, 1040))
        self.assertEqual(self.snap.pick_monitor(mons, (2000, 100, 500, 400)), 1)


class Idle(Env):
    idle = load("nema-idle")

    def test_conf_parsing(self):
        p = os.path.join(self.tmp, "idle.conf")
        self.assertEqual(self.idle.read_conf(p), {"lock_seconds": 600, "blank_seconds": 900, "battery_lock_seconds": 0})
        open(p, "w").write("# c\nlock_seconds = 120\nblank_seconds=\"30\"\nbogus=1\n")
        self.assertEqual(self.idle.read_conf(p), {"lock_seconds": 120, "blank_seconds": 30, "battery_lock_seconds": 0})
        open(p, "w").write("lock_seconds=abc\n")
        self.assertEqual(self.idle.read_conf(p)["lock_seconds"], 600)
        open(p, "w").write("lock_seconds=0\n")
        self.assertEqual(self.idle.read_conf(p)["lock_seconds"], 0)


class Theme(Env):
    def test_light_dark_toggle(self):
        ini = os.path.join(self.tmp, "gtk", "gtk-3.0", "settings.ini")
        os.makedirs(os.path.dirname(ini))
        open(ini, "w").write("[Settings]\ngtk-theme-name=Adwaita\n")
        open(os.path.join(self.conf, "panel.conf"), "w").write("theme = nema\nclock=24\n")
        self.assertEqual(self.run_cmd("nema-theme", "light").returncode, 0)
        self.assertEqual(self.run_cmd("nema-theme", "status").stdout.strip(), "light")
        self.assertIn("NemaLight", open(os.path.join(self.conf, "icewm", "theme")).read())
        self.assertIn("gtk-application-prefer-dark-theme=0", open(ini).read())
        self.assertIn("gtk-theme-name=Adwaita", open(ini).read())
        self.assertTrue(os.path.exists(os.path.join(self.tmp, "gtk", "gtk-4.0", "settings.ini")))
        panel = open(os.path.join(self.conf, "panel.conf")).read()
        self.assertIn("theme = light", panel)
        self.assertIn("clock=24", panel)
        self.run_cmd("nema-theme", "toggle")
        self.assertEqual(self.run_cmd("nema-theme", "status").stdout.strip(), "dark")
        self.assertIn("Nema/default.theme", open(os.path.join(self.conf, "icewm", "theme")).read())
        self.assertIn("gtk-application-prefer-dark-theme=1", open(ini).read())
        self.assertEqual(self.run_cmd("nema-theme", "bogus").returncode, 2)


class ThemeFiles(unittest.TestCase):
    def test_two_frame_buttons_in_both_variants(self):
        for variant in ("Nema", "NemaLight"):
            d = os.path.join(ROOT, "theme", variant)
            for name in ("close", "maximize", "minimize", "restore"):
                for st in "AIO":
                    lines = open(os.path.join(d, "%s%s.xpm" % (name, st))).read().splitlines()
                    w, h, n, cpp = (int(v) for v in re.findall(r"\d+", lines[2]))
                    self.assertEqual((w, h, cpp), (28, 56, 1), "%s/%s%s" % (variant, name, st))
                    self.assertFalse(any("None" in l for l in lines), "opaque: whole button clickable")
            self.assertIn('TitleBarHeight=28', open(os.path.join(d, "default.theme")).read())

    def test_light_theme_is_light(self):
        t = open(os.path.join(ROOT, "theme", "NemaLight", "default.theme")).read()
        self.assertIn('ColorActiveTitleBar="#D5E2EE"', t)
        self.assertIn("Look=", t)


class Keys(unittest.TestCase):
    def test_no_duplicate_shortcuts_and_commands_exist(self):
        seen = {}
        bins = set(os.listdir(BIN)) | {"icewm", "nema-start", "hsr", "rofimoji"}  # external programs
        for line in open(os.path.join(DATA, "defaults", "icewm", "keys")):
            m = re.match(r'\s*key\s+"([^"]+)"\s+(\S+)', line)
            if not m:
                continue
            combo, cmd = m.group(1).lower(), m.group(2)
            self.assertNotIn(combo, seen, "duplicate shortcut " + combo)
            seen[combo] = cmd
            self.assertIn(cmd, bins, "shortcut %s runs unknown command %s" % (combo, cmd))
        for needed in ("super+left", "super+up", "xf86monbrightnessup", "xf86audioplay", "super+shift+t"):
            self.assertIn(needed, seen)

    def test_new_components_ship_autostart_entries(self):
        for name in ("nema-idle", "nema-battery"):
            txt = open(os.path.join(DATA, "autostart", name + ".desktop")).read()
            self.assertIn("OnlyShowIn=Nema;", txt)
            self.assertIn("TryExec=" + name, txt)


class Fix(Env):
    def setUp(self):
        super().setUp()
        self.themes = os.path.join(self.tmp, "sys")
        shutil.copytree(os.path.join(ROOT, "theme", "Nema"), os.path.join(self.themes, "Nema"))
        self.env["NEMA_THEME_DIRS"] = self.themes
        self.env["NEMA_XSESSIONS_DIR"] = os.path.join(self.tmp, "xs")
        os.makedirs(self.env["NEMA_XSESSIONS_DIR"])

    def test_repairs_and_is_idempotent(self):
        priv = os.path.join(self.conf, "icewm", "themes", "Nema")
        os.makedirs(priv)
        open(os.path.join(priv, "closeA.xpm"), "w").write("old")
        open(os.path.join(self.conf, "icewm", "keys"), "w").write('key "Alt+F1" nema-start\n')
        open(os.path.join(self.conf, "icewm", "theme"), "w").write('Theme="Gone/default.theme"\n')
        r = self.run_cmd("nema-fix")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("Repaired", r.stdout)
        for f in ("nema.conf", "icewm/preferences", "icewm/keys"):
            self.assertTrue(os.path.exists(os.path.join(self.conf, f)), f)
        self.assertTrue(os.path.isdir(priv + ".bak"), "old theme copy kept as .bak")
        self.assertFalse(os.path.exists(priv))
        keys = open(os.path.join(self.conf, "icewm", "keys")).read()
        self.assertIn("nema-snap left", keys)
        self.assertEqual(keys.lower().count('"alt+f1"'), 1, "existing shortcut not duplicated")
        self.assertIn("Nema/default.theme", open(os.path.join(self.conf, "icewm", "theme")).read())
        self.assertEqual(os.stat(os.path.join(self.conf, "icewm", "startup")).st_mode & stat.S_IXUSR, stat.S_IXUSR)
        again = self.run_cmd("nema-fix")
        self.assertIn("Nothing to repair", again.stdout)

    def test_never_overwrites_user_keys(self):
        os.makedirs(os.path.join(self.conf, "icewm"))
        custom = 'key "Super+Left" my-own-command\n'
        open(os.path.join(self.conf, "icewm", "keys"), "w").write(custom)
        self.run_cmd("nema-fix")
        keys = open(os.path.join(self.conf, "icewm", "keys")).read()
        self.assertIn("my-own-command", keys)
        self.assertNotIn("nema-snap left", keys)

    def test_dry_run_changes_nothing(self):
        self.run_cmd("nema-fix", "--dry-run")
        self.assertFalse(os.path.exists(os.path.join(self.conf, "nema.conf")))


def gtk_python():
    """A system python that can import GTK, whatever its version."""
    for p in ("/usr/bin/python3", "/usr/bin/python3.12"):
        if os.path.exists(p) and subprocess.run([p, "-c", "import gi"], capture_output=True).returncode == 0:
            return p
    return None


@unittest.skipUnless(shutil.which("xvfb-run") and gtk_python(), "needs xvfb and system python with GTK")
class Dialog(Env):
    def test_auto_choice(self):
        r = subprocess.run(["xvfb-run", "-a", gtk_python(), os.path.join(BIN, "nema-power-dialog")],
                           env=dict(self.env, NEMA_DIALOG_AUTO="reboot"), capture_output=True, text=True, timeout=60)
        self.assertEqual(r.stdout.strip(), "reboot", r.stderr)


if __name__ == "__main__":
    unittest.main()
