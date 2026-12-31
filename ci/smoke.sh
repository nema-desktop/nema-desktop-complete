#!/bin/bash
# Starts the real Nema session (nema-launch, as the login screen does) on a virtual screen,
# checks that its main parts start and stay alive, takes pictures and keeps the logs.
# Run inside: dbus-run-session -- bash ci/smoke.sh <output-dir>
out=$(mkdir -p "${1:-smoke}" && cd "${1:-smoke}" && pwd)
export DISPLAY=:99 HOME=$(mktemp -d) XDG_RUNTIME_DIR=$(mktemp -d)
unset XDG_CONFIG_HOME XDG_CACHE_HOME XDG_CURRENT_DESKTOP XDG_SESSION_DESKTOP
chmod 700 "$XDG_RUNTIME_DIR"
mkdir -p "$HOME/Desktop"; echo test > "$HOME/Desktop/test.txt"

Xvfb :99 -screen 0 1280x720x24 >"$out/xvfb.log" 2>&1 & x=$!
sleep 2
setsid nema-launch >"$out/launch.log" 2>&1 & session=$!

# is a process running with this program name (and, if given, this argument)?
# /proc is read directly: pgrep is not installed in every container
running() {
    local f args
    for f in /proc/[0-9]*/cmdline; do
        mapfile -d '' -t args 2>/dev/null < "$f" || continue
        [ "${args[0]##*/}" = "$1" ] || continue
        [ -z "${2:-}" ] || [[ " ${args[*]} " == *" $2 "* ]] || continue
        return 0
    done
    return 1
}

parts=("icewm" "nema-autostart --supervise" "nema-panel" "nema-files --desktop")
for _ in $(seq 30); do
    missing=0
    for p in "${parts[@]}"; do running $p || missing=1; done
    [ $missing = 0 ] && break
    sleep 1
done
sleep 10    # a part that crashes right after starting must not count as running

bad=0
for p in "${parts[@]}"; do
    if running $p; then echo "OK    $p"; else echo "DIED  $p"; bad=1; fi
done
nema-autostart --status >"$out/components.log" 2>&1
scrot "$out/desktop.png" || bad=1

nema-control >"$out/control.log" 2>&1 & control=$!
sleep 5
if kill -0 $control 2>/dev/null; then echo "OK    nema-control"; else echo "DIED  nema-control"; bad=1; fi
scrot "$out/control.png" || bad=1

# the logs the session writes for the user
cp "$HOME"/.cache/nema/*.log "$out"/ 2>/dev/null
if [ $bad != 0 ]; then
    for f in "$out"/*.log; do echo "== ${f##*/}"; tail -n 20 "$f"; done
fi
kill $control 2>/dev/null
kill -TERM -- -$session 2>/dev/null
sleep 1
kill $x 2>/dev/null
exit $bad
