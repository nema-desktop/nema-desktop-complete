"""Release consistency: one version everywhere, and no two packages ship the same file."""
import os
import re
import unittest

ROOT = os.path.join(os.path.dirname(__file__), "..")


def read(*parts):
    with open(os.path.join(ROOT, *parts), encoding="utf-8") as f:
        return f.read()


class Release(unittest.TestCase):
    def test_one_version_everywhere(self):
        pkg = re.search(r"^pkgver=(\S+)", read("PKGBUILD"), re.M).group(1)
        launcher = re.search(r'^NEMA_VERSION="([^"]+)"', read("bin", "nema-launch"), re.M).group(1)
        self.assertEqual(launcher, pkg, "nema-launch must carry the package version (upgrade logic depends on it)")
        self.assertTrue(read("README.md").startswith("# Nema Desktop " + pkg))
        self.assertTrue(read("CHANGELOG.md").split("\n## ", 1)[1].startswith(pkg))

    def test_components_report_the_package_version(self):
        pkg = os.path.join(ROOT, "..")
        main = os.path.join(ROOT, "..", "..", "nema", "PKGBUILD")
        if not os.path.exists(main):
            self.skipTest("the whole source tree is not here")
        with open(main, encoding="utf-8") as f:
            version = re.search(r"^pkgver=(\S+)", f.read(), re.M).group(1)
        for path, pattern in (("nema-panel/nema.h", r'NEMA_VERSION "([^"]+)"'),
                              ("nema-session/include/nema.h", r'NEMA_VERSION "([^"]+)"'),
                              ("nema-files/src/nema-files.h", r'NF_VERSION "([^"]+)"'),
                              ("nema-start/nema_start/__init__.py", r'__version__ = "([^"]+)"'),
                              ("nema-core/bin/nema-launch", r'^NEMA_VERSION="([^"]+)"')):
            with open(os.path.join(pkg, path), encoding="utf-8") as f:
                self.assertEqual(re.search(pattern, f.read(), re.M).group(1), version, path)

    def test_no_file_clash_with_the_nema_session_package(self):
        """The separate nema-session package owns /usr/bin/nema-session."""
        self.assertNotIn("nema-session ", re.search(r"^BINS\s*=(?:.*\\\n)*.*", read("Makefile"), re.M).group(0) + " ")
        self.assertFalse(os.path.exists(os.path.join(ROOT, "bin", "nema-session")))

    def test_settings_live_only_in_the_nema_settings_project(self):
        self.assertFalse(os.path.exists(os.path.join(ROOT, "bin", "nema-settings")))
        self.assertFalse(os.path.exists(os.path.join(ROOT, "data", "applications", "nema-settings.desktop")))

    def test_the_login_session_starts_the_launcher(self):
        desktop = read("nema-desktop.desktop")
        self.assertIn("Exec=nema-launch", desktop)
        self.assertIn("TryExec=nema-launch", desktop)

    def test_every_binary_in_the_makefile_exists(self):
        bins = re.search(r"^BINS\s*=((?:.*\\\n)*.*)", read("Makefile"), re.M).group(1).replace("\\\n", " ").split()
        for b in bins:
            self.assertTrue(os.path.isfile(os.path.join(ROOT, "bin", b))
                            or os.path.isfile(os.path.join(ROOT, "src", "tools", b + ".c")), b)

    def test_no_desktop_environment_settings_are_touched(self):
        for name in sorted(os.listdir(os.path.join(ROOT, "bin"))):
            path = os.path.join(ROOT, "bin", name)
            if os.path.isfile(path):
                self.assertNotIn("org.cinnamon", read("bin", name), name)


if __name__ == "__main__":
    unittest.main()
