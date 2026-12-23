# Roadmap

Plans, not promises. The order may change as Nema is tested on real Helwan systems.

## Next (1.3)

- Fix whatever the first real-hardware and display-manager tests find.
- Brightness keys and a battery notification.
- Nema Start: open on a lone tap of the Super key, reorder favorites, show running
  windows, file search, and a settings page.
- A wide Nema button with the wordmark (needs Nema's own panel, see below).
- Idle screen lock and screen blanking.
- A proper power dialog instead of `xmessage`.

## Done in 1.5

- Administrator access (`nema-admin`) in Nema Start, the file manager, the keyboard and the terminal.

## Later

- `nema-settings` is its own project and plugs in as a component (nothing to change here); an accent
  colour choice for the Nema theme.
- First-login welcome screen.
- Multi-monitor helper.
- Translations (Arabic first) for Nema's own menus and messages.
- Own taskbar/panel components. IceWM's toolbar cannot show a wide image button, so a
  Nema panel would give the wordmark Start button, a layout indicator and a tray in one.

## Maintenance

- Regenerate assets with `tools/gen-assets.sh` and `tools/gen-titlebar-glyphs.py`
  when the SVG sources or the title bar height change.
- Re-check theme and preference keys against each new IceWM release.
