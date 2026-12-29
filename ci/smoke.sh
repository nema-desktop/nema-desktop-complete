#!/bin/bash
# Starts the installed desktop parts on a virtual screen, checks that they stay alive, takes a picture.
# Run inside: dbus-run-session -- bash ci/smoke.sh <output-dir>
out=$(mkdir -p "${1:-smoke}" && cd "${1:-smoke}" && pwd)
export DISPLAY=:99 HOME=$(mktemp -d) XDG_RUNTIME_DIR=$(mktemp -d) XDG_CURRENT_DESKTOP=Nema:IceWM
chmod 700 "$XDG_RUNTIME_DIR"
mkdir -p "$HOME/Desktop"; echo test > "$HOME/Desktop/test.txt"
Xvfb :99 -screen 0 1280x720x24 >"$out/xvfb.log" 2>&1 & x=$!
sleep 2
declare -A pid
start() { local name=$1; shift; "$@" >"$out/$name.log" 2>&1 & pid[$name]=$!; }
start icewm icewm
sleep 2
start panel nema-panel
start desktop nema-files --desktop
start control nema-control
sleep 8
bad=0
for n in "${!pid[@]}"; do
    if kill -0 "${pid[$n]}" 2>/dev/null; then echo "OK    $n"; else echo "DIED  $n"; tail -20 "$out/$n.log"; bad=1; fi
done
scrot "$out/desktop.png" || bad=1
kill "${pid[@]}" $x 2>/dev/null
exit $bad
