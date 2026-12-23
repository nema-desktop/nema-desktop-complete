"""nema-appmenu: the classic menu is made from .desktop files, with no third-party menu generator."""
import importlib.machinery
import importlib.util
import os
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def load():
    loader = importlib.machinery.SourceFileLoader("nema_appmenu", os.path.join(ROOT, "bin", "nema-appmenu"))
    spec = importlib.util.spec_from_loader(loader.name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


def entry(**keys):
    base = {"Type": "Application", "Name": "App", "Exec": "app", "Categories": "Utility;"}
    base.update(keys)
    return "[Desktop Entry]\n" + "".join("%s=%s\n" % kv for kv in base.items())


class AppMenu(unittest.TestCase):
    def build(self, files, **env):
        with tempfile.TemporaryDirectory() as d:
            apps = os.path.join(d, "applications")
            os.makedirs(apps)
            for name, text in files.items():
                with open(os.path.join(apps, name), "w", encoding="utf-8") as f:
                    f.write(text)
            environ = {"XDG_DATA_HOME": os.path.join(d, "none"), "XDG_DATA_DIRS": d, "LANG": "en_US.UTF-8"}
            environ.update(env)
            return load().build(environ)

    def test_groups_names_and_commands(self):
        out = self.build({
            "gimp.desktop": entry(Name="GIMP", Exec="gimp-2.10 %U", Icon="gimp", Categories="Graphics;GTK;"),
            "calc.desktop": entry(Name="Calculator", Exec="calc"),
            "weird.desktop": entry(Name="Weird", Categories="X-Unknown;"),
        })
        self.assertIn('menu "Graphics" applications-graphics {\n    prog "GIMP" gimp gimp-2.10\n}', out)
        self.assertIn('menu "Accessories" applications-accessories {\n    prog "Calculator" application-x-executable calc\n}', out)
        self.assertTrue(out.rstrip().endswith('prog "Weird" application-x-executable app\n}'), "Other comes last")

    def test_hidden_entries_are_skipped(self):
        out = self.build({
            "a.desktop": entry(Name="NoDisplay", NoDisplay="true"),
            "b.desktop": entry(Name="Hidden", Hidden="true"),
            "c.desktop": entry(Name="Gnome only", OnlyShowIn="GNOME;"),
            "d.desktop": entry(Name="Not here", NotShowIn="Nema;"),
            "e.desktop": entry(Name="Missing", TryExec="/no/such/program"),
            "f.desktop": entry(Name="Link", Type="Link"),
            "g.desktop": entry(Name="Shown"),
        })
        self.assertEqual(out.count("prog "), 1)
        self.assertIn('"Shown"', out)

    def test_terminal_programs_open_in_the_terminal(self):
        out = self.build({"t.desktop": entry(Name="Htop", Exec="htop", Terminal="true")})
        self.assertIn("nema-open terminal -e htop", out)

    def test_arabic_name_and_quotes(self):
        out = self.build({"x.desktop": entry(Name='Say "hi"', **{"Name[ar]": 'تطبيق'})}, LANG="ar_EG.UTF-8")
        self.assertIn('prog "تطبيق"', out)
        out = self.build({"x.desktop": entry(Name='Say "hi"')})
        self.assertIn("prog \"Say 'hi'\"", out)

    def test_first_directory_wins_for_the_same_file(self):
        with tempfile.TemporaryDirectory() as home, tempfile.TemporaryDirectory() as sysd:
            for base, name in ((home, "Mine"), (sysd, "Theirs")):
                os.makedirs(os.path.join(base, "applications"))
                with open(os.path.join(base, "applications", "same.desktop"), "w") as f:
                    f.write(entry(Name=name))
            out = load().build({"XDG_DATA_HOME": home, "XDG_DATA_DIRS": sysd, "LANG": "C"})
        self.assertIn("Mine", out)
        self.assertNotIn("Theirs", out)

    def test_empty_when_nothing_is_installed(self):
        self.assertEqual(self.build({}), "")


if __name__ == "__main__":
    unittest.main()
