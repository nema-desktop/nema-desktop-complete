#!/bin/sh
# Regenerates the raster assets from the SVG sources in assets/.
# Needs: rsvg-convert (librsvg) and ImageMagick (convert), plus the DejaVu Sans font.
# Generated files are committed, so this is only needed when a source SVG changes.
set -eu
cd "$(dirname "$0")/.."

# Wallpaper
rsvg-convert -w 1920 -h 1080 assets/wallpaper.svg -o wallpapers/nema-default.png

# IceWM Start button showing the Nema wordmark.
# It is flattened onto the taskbar colour (#233448), so keep that in sync with
# ColorDefaultTaskBar in theme/Nema/default.theme.
rsvg-convert -w 100 -h 30 assets/start-button.svg -o /tmp/nema-start.png
convert /tmp/nema-start.png -background '#233448' -flatten -colors 48 theme/Nema/taskbar/start.xpm
sed -i 's/^static const char \*start\[\]/static char * nema_start_xpm[]/' theme/Nema/taskbar/start.xpm
echo "assets regenerated"
