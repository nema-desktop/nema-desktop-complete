#!/bin/bash
# Legacy (XEmbed) tray applications: dock, get a place in the bar, receive clicks, leave cleanly.
#   tests/xembed-test.sh ./nema-panel
# Needs: Xvfb, xdotool, xwininfo, a C compiler.
PANEL=$(readlink -f "${1:-./nema-panel}"); HERE=$(cd "$(dirname "$0")" && pwd)
export DISPLAY=:96 HOME=$(mktemp -d) XDG_RUNTIME_DIR=$(mktemp -d); chmod 700 "$XDG_RUNTIME_DIR"
pass=0; fail=0
for t in Xvfb xdotool xwininfo cc; do command -v "$t" >/dev/null || { echo "missing tool: $t"; exit 1; }; done
chk(){ if [ "$2" = "$3" ]; then echo "PASS  $1"; pass=$((pass+1)); else echo "FAIL  $1: got '$2' want '$3'"; fail=$((fail+1)); fi; }
CLIENT=$XDG_RUNTIME_DIR/xembed_client
cc -O1 -o "$CLIENT" "$HERE/xembed_client.c" -lX11 || { echo "cannot build the test client"; exit 1; }
Xvfb :96 -screen 0 1280x720x24 >/dev/null 2>&1 & XP=$!; sleep 1.5
"$PANEL" --no-supervisor >/dev/null 2>&1 & PP=$!; sleep 2
OUT=$XDG_RUNTIME_DIR/client.out
"$CLIENT" 8 >"$OUT" & CP=$!; sleep 2
PANEL_WIN=$(xdotool search --name '^Nema Panel$' | head -1)
line=$(grep '^docked' "$OUT")
chk "the application is told it is embedded" "${line:+yes}" "yes"
parent=$(sed -n 's/.*parent=\([0-9]*\).*/\1/p' <<<"$line")
chk "its parent is the panel window" "$parent" "$PANEL_WIN"
h=$(sed -n 's/.*h=\([0-9]*\).*/\1/p' <<<"$line")
chk "the panel resized it to its own icon size (it asked for 48x48)" "$([ "${h:-48}" != 48 ] && echo yes || echo no)" "yes"
CLIENT_WIN=$(xdotool search --class XembedTest | head -1)
chk "the icon is visible" "$(xdotool getwindowgeometry "$CLIENT_WIN" >/dev/null 2>&1 && xwininfo -id "$CLIENT_WIN" 2>/dev/null | grep -c 'IsViewable')" "1"
xdotool mousemove --window "$CLIENT_WIN" 5 5 click 1; sleep 0.5
chk "a click reaches the application" "$(grep -c '^click button=1' "$OUT")" "1"
xdotool mousemove --window "$CLIENT_WIN" 5 5 click 3; sleep 0.5
chk "a right click reaches the application" "$(grep -c '^click button=3' "$OUT")" "1"
kill $CP 2>/dev/null; wait $CP 2>/dev/null; sleep 1
chk "the panel survives the application leaving" "$("$PANEL" ctl info >/dev/null 2>&1 && echo yes)" "yes"
"$PANEL" ctl quit >/dev/null 2>&1; sleep 0.5
# the panel exits while an application is docked: the application must be released, not destroyed
"$PANEL" --no-supervisor >/dev/null 2>&1 & PP=$!; sleep 2
"$CLIENT" 6 >"$OUT.2" & CP=$!; sleep 2
"$PANEL" ctl quit >/dev/null 2>&1; sleep 1
chk "the application is released when the panel quits" "$(grep -c '^gone' "$OUT.2")" "1"
kill $CP $XP 2>/dev/null
echo "$pass passed, $fail failed"; [ $fail = 0 ]
