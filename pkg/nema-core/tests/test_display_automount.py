import importlib.machinery
import importlib.util
import os
import sys
import tempfile
import unittest
from unittest import mock

BIN = os.path.join(os.path.dirname(__file__), "..", "bin")


def load(name):
    sys.dont_write_bytecode = True
    loader = importlib.machinery.SourceFileLoader(name.replace("-", "_"), os.path.join(BIN, name))
    module = importlib.util.module_from_spec(importlib.util.spec_from_loader(loader.name, loader))
    loader.exec_module(module)
    return module


QUERY = """Screen 0: minimum 8 x 8, current 3000 x 1920, maximum 32767 x 32767
eDP-1 connected primary 1920x1080+0+0 (normal left inverted right x axis y axis) 344mm x 193mm
   1920x1080     60.00*+  48.00
   1280x720      60.00
HDMI-1 connected 1080x1920+1920+0 left (normal left inverted right x axis y axis) 527mm x 296mm
   1920x1080     60.00 +  75.00*
DP-1 disconnected (normal left inverted right x axis y axis)
"""


class Display(unittest.TestCase):
    def setUp(self):
        self.d = load("nema-display")

    def test_parse_and_restore(self):
        outputs = self.d.parse(QUERY)
        self.assertEqual(sorted(outputs), ["HDMI-1", "eDP-1"])
        args = self.d.restore_args(outputs, outputs)
        text = " ".join(args)
        self.assertIn("--output eDP-1 --mode 1920x1080 --rate 60.00 --pos 0x0 --rotate normal --primary", text)
        self.assertIn("--output HDMI-1 --mode 1920x1080 --rate 75.00 --pos 1920x0 --rotate left", text)

    def test_screen_left_of_or_above_the_main_one_stays_on(self):
        for geometry in ("+-1080+-200", "-1080-200"):
            outputs = self.d.parse(QUERY.replace("+1920+0 left", geometry + " left"))
            self.assertTrue(outputs["HDMI-1"]["active"], geometry)
            self.assertEqual(outputs["HDMI-1"]["rotate"], "left")
            text = " ".join(self.d.restore_args(outputs, outputs))
            self.assertNotIn("--off", text)
            self.assertIn("--pos 0x0 --rotate left", text)               # shifted so nothing is negative
            self.assertIn("--pos 1080x200 --rotate normal --primary", text)

    def test_unreadable_geometry_is_never_saved_as_off(self):
        outputs = self.d.parse(QUERY.replace("+1920+0 left", "+?+0 left"))
        self.assertEqual(outputs, {})

    def test_damaged_saved_layout_is_ignored(self):
        outputs = self.d.parse(QUERY)
        good = outputs["eDP-1"]
        bad = [("pos", v) for v in ("axb", "10", "1x2x3", "", 5, None, ["0x0"], "999999999x0")]
        bad += [("mode", ["1920x1080"]), ("rate", 60), ("rate", "fast"), ("rotate", "sideways"),
                ("active", "no"), ("primary", "yes")]
        for field, value in bad:
            saved = dict(outputs, **{"eDP-1": dict(good, **{field: value})})
            self.assertEqual(self.d.restore_args(outputs, saved), [], (field, value))
        for entry in (None, 3, "x", []):
            self.assertEqual(self.d.restore_args(outputs, {"eDP-1": entry}), [], entry)

    def test_damaged_file_does_not_crash_restore(self):
        calls = []

        def fake(*args):
            calls.append(args)
            return mock.Mock(returncode=0, stdout=QUERY)

        contents = (b"\xff\xfe", b"{", b"[]", b'{"HDMI-1+eDP-1": 7}', b'{"HDMI-1+eDP-1": {"eDP-1": null}}',
                    b'{"HDMI-1+eDP-1": {"eDP-1": {"active": true, "mode": "1920x1080", "pos": "axb"}}}',
                    b"[" * 100000)
        with tempfile.TemporaryDirectory() as home, mock.patch.dict(os.environ, {"XDG_CONFIG_HOME": home}), \
                mock.patch.object(self.d, "xrandr", fake):
            os.makedirs(os.path.join(home, "nema"))
            for data in contents:
                with open(self.d.path(), "wb") as handle:
                    handle.write(data)
                calls.clear()
                self.assertEqual(self.d.main(["restore"]), 0, data[:40])
                self.assertEqual(calls, [("--query",)], data[:40])     # the screens are left alone

    def test_incomplete_layout_is_refused(self):
        outputs = self.d.parse(QUERY)
        for name in outputs:
            self.assertEqual(self.d.restore_args(outputs, {name: outputs[name]}), [], name)
        self.assertEqual(self.d.restore_args(outputs, dict(outputs, **{"DP-9": outputs["eDP-1"]})), [])

    def test_refuses_unsafe_layouts(self):
        outputs = self.d.parse(QUERY)
        gone = {"eDP-1": dict(outputs["eDP-1"], mode="3840x2160")}
        self.assertEqual(self.d.restore_args(outputs, gone), [])
        dark = {n: dict(o, active=False) for n, o in outputs.items()}
        self.assertEqual(self.d.restore_args(outputs, dark), [])

    def test_save_then_restore(self):
        calls = []

        def fake(*args):
            calls.append(args)
            return mock.Mock(returncode=0, stdout=QUERY)

        with tempfile.TemporaryDirectory() as home, mock.patch.dict(os.environ, {"XDG_CONFIG_HOME": home}), \
                mock.patch.object(self.d, "xrandr", fake):
            self.assertEqual(self.d.main(["restore"]), 0)
            self.assertEqual(len(calls), 1)            # nothing saved: only the query
            self.assertEqual(self.d.main(["save"]), 0)
            self.assertEqual(self.d.main(["restore"]), 0)
            self.assertIn("--output", calls[-1])


class Automount(unittest.TestCase):
    def test_only_unmounted_removable_media(self):
        try:
            a = load("nema-automount")
        except ImportError:
            self.skipTest("python-gobject missing")
        volume = mock.Mock()
        volume.get_mount.return_value = None
        volume.can_mount.return_value = True
        volume.should_automount.return_value = True
        self.assertTrue(a.wanted(volume))
        volume.get_drive.return_value.is_removable.return_value = False
        volume.get_drive.return_value.is_media_removable.return_value = False
        self.assertFalse(a.wanted(volume))
        volume.get_drive.return_value = None
        self.assertFalse(a.wanted(volume))


if __name__ == "__main__":
    unittest.main()
