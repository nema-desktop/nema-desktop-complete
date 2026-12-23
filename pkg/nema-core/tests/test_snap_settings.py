"""Tests for nema-snap and nema-edge-snap (geometry). Settings have their own project: nema-settings."""
import importlib.machinery
import importlib.util
import os
import unittest

BIN = os.path.join(os.path.dirname(__file__), "..", "bin")


def load(name):
    path = os.path.join(BIN, name)
    loader = importlib.machinery.SourceFileLoader(name.replace("-", "_"), path)
    spec = importlib.util.spec_from_loader(loader.name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


class SnapGeometry(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.snap = load("nema-snap")
        cls.edge = load("nema-edge-snap")

    def test_halves_and_quarters_cover_the_work_area(self):
        area = (0, 0, 1280, 760)
        z = self.snap.snap_rect
        self.assertEqual(z("left", area), (0, 0, 640, 760))
        self.assertEqual(z("right", area), (640, 0, 640, 760))
        self.assertEqual(z("topleft", area), (0, 0, 640, 380))
        self.assertEqual(z("bottomright", area), (640, 380, 640, 380))

    def test_odd_sizes_leave_no_gap(self):
        left, right = self.snap.snap_rect("left", (0, 0, 1281, 700)), self.snap.snap_rect("right", (0, 0, 1281, 700))
        self.assertEqual(left[0] + left[2], right[0])
        self.assertEqual(right[0] + right[2], 1281)

    def test_every_action_has_a_rectangle_except_the_special_ones(self):
        for action in self.snap.ACTIONS:
            if action in ("maximize", "restore", "next-monitor", "prev-monitor"):
                continue
            x, y, w, h = self.snap.snap_rect(action, (100, 0, 1500, 800))
            self.assertGreater(w, 0)
            self.assertGreater(h, 0)

    def test_edge_zones(self):
        mons = [(0, 0, 1280, 800)]

        def z(x, y):
            return self.edge.zone_for(x, y, mons)[0]

        self.assertEqual(z(0, 400), "left")
        self.assertEqual(z(1279, 400), "right")
        self.assertEqual(z(640, 0), "maximize")
        self.assertEqual(z(0, 0), "topleft")
        self.assertEqual(z(1279, 799), "bottomright")
        self.assertEqual(z(30, 799), "bottomleft")
        self.assertIsNone(z(640, 400))
        self.assertIsNone(z(10, 400))

    def test_the_line_between_two_monitors_is_not_an_edge(self):
        mons = [(0, 0, 1280, 800), (1280, 0, 1280, 800)]
        self.assertIsNone(self.edge.zone_for(1279, 400, mons)[0])
        self.assertIsNone(self.edge.zone_for(1280, 400, mons)[0])
        self.assertEqual(self.edge.zone_for(2559, 400, mons)[0], "right")


if __name__ == "__main__":
    unittest.main()
