"""Run each original Python tool and its C port with the same input and compare.
Temporary: it goes away together with the Python originals.   make parity"""
import importlib.machinery
import importlib.util
import itertools
import json
import random
import os
import subprocess
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
BIN = os.path.join(ROOT, "bin")
BUILT = os.path.join(ROOT, "build", "bin")
count = 0


def run(path, args, env):
    r = subprocess.run([path, *args], env=env, capture_output=True, text=True, timeout=30)
    return r.returncode, r.stdout


def same(tool, args, env):
    global count
    old = run(os.path.join(BIN, tool), args, env)
    new = run(os.path.join(BUILT, tool), args, env)
    count += 1
    if old != new:
        sys.exit("DIFFERENT %s %r\n python: %r\n c:      %r" % (tool, args, old, new))


with tempfile.TemporaryDirectory() as tmp:
    base = {"PATH": os.environ["PATH"], "HOME": tmp, "NEMA_SHARE": os.path.join(ROOT, "data")}
    with open(os.path.join(ROOT, "data", "i18n", "ar.tsv"), encoding="utf-8") as f:
        keys = [line.rstrip("\n").split("\t")[0].replace("\\n", "\n")
                for line in f if "\t" in line and not line.startswith("#")]
    for key in keys + ["Unknown text", "100% plain", "a\\nb"]:
        for lang in ("ar_EG.UTF-8", "en_US.UTF-8"):
            same("nema-t", [key], dict(base, LANG=lang))
        holes = key.count("%s")
        if holes and "%d" not in key:
            same("nema-t", [key] + ["v%d" % i for i in range(holes)], dict(base, NEMA_LANG="ar"))
    values = ["", "C", "POSIX", "ar", "AR_eg", "fr:ar", "en.UTF-8"]
    for nema, lc_all, lang in itertools.product(values, ["", "ar_EG", "C"], ["", "ar"]):
        same("nema-t", ["Cancel"], dict(base, NEMA_LANG=nema, LC_ALL=lc_all, LANG=lang))
    same("nema-t", [], base)

    if os.environ.get("DISPLAY"):
        env = dict(base, DISPLAY=os.environ["DISPLAY"])
        if os.environ.get("XAUTHORITY"):
            env["XAUTHORITY"] = os.environ["XAUTHORITY"]
        for layouts in ("us", "us,ara", "us,ara,fr"):
            subprocess.run(["setxkbmap", "-layout", layouts], env=env, check=True)
            for args in ([], ["status"], ["next"], ["status"], ["next"], ["next"], ["status"], ["prev"],
                         ["status"], ["set", "1"], ["status"], ["set", "9"], ["set", "-1"], ["set", "0"],
                         ["set"], ["bogus"]):
                # both tools act on the same server: start each from the same group
                before = run(os.path.join(BIN, "nema-kbd"), ["status"], env)[1].split()[0]
                old = run(os.path.join(BIN, "nema-kbd"), args, env)
                after_old = run(os.path.join(BIN, "nema-kbd"), ["status"], env)
                run(os.path.join(BIN, "nema-kbd"), ["set", before], env)
                new = run(os.path.join(BUILT, "nema-kbd"), args, env)
                after_new = run(os.path.join(BIN, "nema-kbd"), ["status"], env)
                count += 1
                if (old, after_old) != (new, after_new):
                    sys.exit("DIFFERENT nema-kbd %s %r: %r %r / %r %r"
                             % (layouts, args, old, after_old, new, after_new))
    else:
        print("no DISPLAY: nema-kbd not compared")


def load(name):
    loader = importlib.machinery.SourceFileLoader(name.replace("-", "_"), os.path.join(BIN, name))
    module = importlib.util.module_from_spec(importlib.util.spec_from_loader(loader.name, loader))
    loader.exec_module(module)
    return module


def check(what, old, new):
    global count
    count += 1
    if old != new:
        sys.exit("DIFFERENT %s\n python: %r\n c:      %r" % (what, old, new))


sys.dont_write_bytecode = True
rng = random.Random(1)
helper = os.path.join(ROOT, "build", "parity-helper")


def ask(*args):
    return subprocess.run([helper, *args], capture_output=True, text=True, check=True, timeout=60).stdout


edge = load("nema-edge-snap")
for monitors in ([(0, 0, 1280, 800)], [(0, 0, 1280, 800), (1280, 0, 1920, 1080)],
                 [(0, 0, 800, 600), (0, 600, 800, 600), (800, 100, 1024, 768)]):
    points = [(rng.choice([m[0] + rng.choice([0, 3, 6, 50, 89, 90, m[2] // 2, m[2] - 91, m[2] - 1]) for m in monitors]),
               rng.choice([m[1] + rng.choice([0, 5, 6, 89, 90, m[3] // 2, m[3] - 7, m[3] - 1, m[3]]) for m in monitors]))
              for _ in range(1500)]
    out = ask("zone", ";".join("%d,%d,%d,%d" % m for m in monitors), *["%d,%d" % p for p in points]).split()
    for point, got in zip(points, out, strict=True):
        check("zone %r %r" % (monitors, point), edge.zone_for(*point, monitors)[0] or "-", got)

network = load("nema-network")
pieces = ["*", ":", "\\", "\n", "7", "0", "a", "شبكة", "--", "WPA2", " ", "802-3-ethernet", "802-11-wireless"]
for _ in range(800):
    text = "".join(rng.choice(pieces + [":"] * 4) for _ in range(rng.randrange(0, 60)))
    wired, wifi = network.parse_active(text)
    old = [list(n) for n in network.parse_wifi(text)], [list(x) for x in wired], [[u, d] for d, u in wifi.items()]
    new = json.loads(ask("network", text))
    check("network %r" % text, old, (new["wifi"], new["wired"], new["devices"]))


def recorded(tool, args, directory, env):
    log = os.path.join(directory, "log")
    if os.path.exists(log):
        os.remove(log)
    code, out = run(os.path.join(directory, tool), args, env)
    with open(log, encoding="utf-8") if os.path.exists(log) else open(os.devnull) as f:
        return code, f.read()


def fake(directory, name, body):
    path = os.path.join(directory, name)
    with open(path, "w", encoding="utf-8") as f:
        f.write('#!/bin/sh\necho "%s $*" >>"$LOG"\n%s\n' % (name, body))
    os.chmod(path, 0o755)


# nema-snap against fake X tools: the commands it runs must be the same, in the same order
with tempfile.TemporaryDirectory() as tmp:
    for name, body in (("xprop", 'case "$*" in *WINDOW_TYPE) echo "$TYPE";; *WM_STATE) echo "$STATE";;'
                                 ' *EXTENTS) echo "$EXT";; *WORKAREA) echo "$AREA";; esac'),
                       ("xdotool", 'case $1 in getactivewindow) echo 77;; getwindowgeometry) echo "$GEO";;'
                                   ' getdisplaygeometry) echo "1024 768";; esac'),
                       ("xrandr", 'printf "%b" "$XRANDR"'), ("icesh", "true")):
        fake(tmp, name, body)
    snaps = {}
    for label, source in (("old", BIN), ("new", BUILT)):
        snaps[label] = os.path.join(source, "nema-snap")
    two = "A connected primary 1280x800+0+0 x\\nB connected 1920x1080+1280+0 x\\n"
    actions = load("nema-snap").ACTIONS
    for i in range(400):
        env = {"PATH": tmp + os.pathsep + os.environ["PATH"], "HOME": tmp, "LOG": os.path.join(tmp, "log"),
               "TYPE": rng.choice(["_NORMAL"] * 6 + ["_DOCK"]),
               "STATE": rng.choice(["", "", "_MAXIMIZED_HORZ _MAXIMIZED_VERT", "_FULLSCREEN"]),
               "EXT": rng.choice(["not found.", "= 2, 2, 24, 2", "= 0, 0, 22, 0"]),
               "AREA": rng.choice(["not found.", "= 0, 0, 1280, 770", "= 0, 24, 3200, 1000"]),
               "GEO": "Position: %d,%d (screen: 0)\n  Geometry: %dx%d" % (
                   rng.randrange(-100, 3000), rng.randrange(-100, 900), rng.randrange(1, 1900), rng.randrange(1, 1000)),
               "XRANDR": rng.choice(["", two, two, "A connected 1366x768+0+0\\n"])}
        args = [actions[i % len(actions)]]
        results = []
        for label in ("old", "new"):
            log = env["LOG"]
            if os.path.exists(log):
                os.remove(log)
            code = run(snaps[label], args, env)[0]
            with open(log, encoding="utf-8") if os.path.exists(log) else open(os.devnull) as f:
                results.append((code, f.read()))
        check("nema-snap %r %r" % (args, env), *results)

# nema-display: same xrandr calls, same saved layout, same answer to damaged files
QUERY = """Screen 0: minimum 8 x 8, current 3840 x 1080
eDP-1 connected primary 1920x1080+0+0 (normal left inverted) 344mm x 194mm
   1920x1080     60.00*+  59.93
   1280x720      60.00
HDMI-1 connected 1080x1920+1920+0 left (normal left) 527mm x 296mm
   1920x1080     75.00*   60.00
DP-1 disconnected (normal left inverted right x axis y axis)
"""
queries = [QUERY, QUERY.replace("+1920+0 left", "+-1080+-200 left"), QUERY.replace("+1920+0 left", "-1080-200 left"),
           QUERY.replace("+1920+0 left", "+?+0 left"), QUERY.replace("*", " "),
           QUERY.replace(" 1080x1920+1920+0 left", ""), "nothing\n"]
with tempfile.TemporaryDirectory() as tmp:
    fake(tmp, "xrandr", 'if [ "$1" = --query ]; then cat "$QUERY"; else exit "$APPLY"; fi')
    env = {"PATH": tmp + os.pathsep + os.environ["PATH"], "HOME": tmp, "LOG": os.path.join(tmp, "log"),
           "QUERY": os.path.join(tmp, "query"), "XDG_CONFIG_HOME": os.path.join(tmp, "cfg")}
    saved = os.path.join(tmp, "cfg", "nema", "displays.json")

    def session(tool, query, command, contents, apply_status):
        with open(env["QUERY"], "w", encoding="utf-8") as f:
            f.write(query)
        os.makedirs(os.path.dirname(saved), exist_ok=True)
        if os.path.exists(saved):
            os.remove(saved)
        if contents is not None:
            with open(saved, "wb") as f:
                f.write(contents)
        if os.path.exists(env["LOG"]):
            os.remove(env["LOG"])
        code = run(tool, [command], dict(env, APPLY=apply_status))[0]
        calls = open(env["LOG"], encoding="utf-8").read() if os.path.exists(env["LOG"]) else ""
        data = None
        if command != "restore" and os.path.exists(saved):
            with open(saved, encoding="utf-8") as f:
                data = json.load(f)
        return code, calls, data

    def both(query, command, contents=None, apply_status="0"):
        results = [session(os.path.join(d, "nema-display"), query, command, contents, apply_status)
                   for d in (BIN, BUILT)]
        check("nema-display %s %r %r" % (command, query[:80], contents and contents[:80]), *results)
        return results[0][2]

    for query in queries:
        both(query, "save")
        both(query, "forget", b"{}")
    good = both(QUERY, "save")
    for query in queries:
        for status in ("0", "1"):
            both(query, "restore", json.dumps(good).encode(), status)
    for blob in (b"", b"\xff\xfe", b"{", b"[]", b'{"HDMI-1+eDP-1": 7}', b"[" * 100000):
        both(QUERY, "restore", blob)
    values = [None, 3, True, False, "", "axb", "0x0", "-5x7", "1920x1080", "60", "60.00", "left", "sideways", ["0x0"], {}]
    for _ in range(300):
        data = json.loads(json.dumps(good))
        entry = data["HDMI-1+eDP-1"][rng.choice(["eDP-1", "HDMI-1"])]
        for _n in range(rng.randrange(1, 3)):
            field = rng.choice(["active", "primary", "pos", "mode", "rate", "rotate"])
            if rng.random() < 0.15:
                entry.pop(field, None)
            else:
                entry[field] = rng.choice(values)
        both(QUERY, "restore", json.dumps(data).encode())
print("parity: %d comparisons identical" % count)
