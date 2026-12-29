# Nema Desktop: installs the files under DESTDIR/PREFIX.
# Used by the PKGBUILD; can also be run by hand:  sudo make install
PREFIX  ?= /usr
DESTDIR ?=

BINS     = nema-launch nema-power nema-volume nema-screenshot nema-reset nema-doctor nema-kbd nema-open nema-autostart nema-report \
           nema-polkit-agent nema-notifyd nema-picom nema-wallpaper-default nema-hide-wm-sessions \
           nema-power-dialog nema-idle nema-osd nema-brightness nema-media nema-battery nema-snap \
           nema-theme nema-fix nema-t nema-admin nema-edge-snap nema-taskmgr nema-lock nema-clipboard nema-welcome nema-control nema-users nema-software nema-updates nema-a11y nema-auth nema-appmenu nema-display nema-automount nema-network nema-record nema-firewall nema-backup nema-emoji nema-hotcorners
SHARE    = $(DESTDIR)$(PREFIX)/share
DEFAULTS = $(SHARE)/nema-desktop/defaults

install:
	for b in $(BINS); do install -Dm755 bin/$$b $(DESTDIR)$(PREFIX)/bin/$$b; done
	install -Dm644 nema-desktop.desktop $(SHARE)/xsessions/nema-desktop.desktop
	# pacman hooks: keep the plain IceWM session off the login screen, also after icewm upgrades
	install -Dm644 data/hooks/nema-hide-icewm-session.hook $(SHARE)/libalpm/hooks/nema-hide-icewm-session.hook
	install -Dm644 data/hooks/nema-restore-wm-sessions.hook $(SHARE)/libalpm/hooks/nema-restore-wm-sessions.hook
	# Defaults copied to ~/.config/nema at the first Nema login
	install -d $(DEFAULTS)/icewm
	install -m644 data/defaults/nema.conf data/defaults/dunstrc data/defaults/picom.conf $(DEFAULTS)/
	install -m644 data/defaults/icewm/* $(DEFAULTS)/icewm/
	chmod 755 $(DEFAULTS)/icewm/startup
	# Administrator access: Start menu entries and the right-click actions of Nema Files
	install -d $(SHARE)/applications
	install -m644 data/applications/*.desktop $(SHARE)/applications/
	install -Dm644 data/greeter/50-nema.conf $(DESTDIR)/etc/lightdm/lightdm-gtk-greeter.conf.d/50-nema.conf
	install -m644 data/applications/nema-mimeapps.list $(SHARE)/applications/
	install -Dm644 data/portals/nema-portals.conf $(SHARE)/xdg-desktop-portal/nema-portals.conf
	install -d $(SHARE)/nema-files/actions
	install -m644 data/nema-files-actions/*.action $(SHARE)/nema-files/actions/
	# Components that Nema ships (fallbacks; other packages ship their own in /etc/xdg/autostart)
	install -d $(SHARE)/nema/autostart
	install -m644 data/autostart/*.desktop $(SHARE)/nema/autostart/
	install -Dm644 data/nema-env.sh $(SHARE)/nema-desktop/nema-env.sh
	# Shared Python helpers (translations, colours) and the Arabic strings
	install -Dm644 data/lib/nema_i18n.py $(SHARE)/nema-desktop/lib/nema_i18n.py
	install -Dm644 data/lib/nema_ui.py $(SHARE)/nema-desktop/lib/nema_ui.py
	install -Dm644 data/lib/nema_distro.py $(SHARE)/nema-desktop/lib/nema_distro.py
	install -Dm644 data/i18n/ar.tsv $(SHARE)/nema-desktop/i18n/ar.tsv
	# IceWM theme (system-wide), including the Nema Start button
	install -Dm644 theme/Nema/default.theme $(SHARE)/icewm/themes/Nema/default.theme
	install -Dm644 theme/Nema/taskbar/start.xpm $(SHARE)/icewm/themes/Nema/taskbar/start.xpm
	for x in theme/Nema/*.xpm; do install -Dm644 $$x $(SHARE)/icewm/themes/Nema/$${x##*/}; done
	# Light variant of the theme
	install -Dm644 theme/NemaLight/default.theme $(SHARE)/icewm/themes/NemaLight/default.theme
	install -Dm644 theme/NemaLight/taskbar/start.xpm $(SHARE)/icewm/themes/NemaLight/taskbar/start.xpm
	for x in theme/NemaLight/*.xpm; do install -Dm644 $$x $(SHARE)/icewm/themes/NemaLight/$${x##*/}; done
	# Identity: icon and wallpaper
	install -Dm644 assets/nema.svg $(SHARE)/pixmaps/nema.svg
	install -Dm644 assets/nema.svg $(SHARE)/icons/hicolor/scalable/apps/nema.svg
	# Login screen icon (Slick Greeter badge / LightDM GTK badge)
	install -Dm644 data/icons/nema-desktop.png $(SHARE)/slick-greeter/badges/nema-desktop.png
	install -Dm644 data/icons/nema-desktop_badge-symbolic.svg $(SHARE)/icons/hicolor/scalable/apps/nema-desktop_badge-symbolic.svg
	install -Dm644 wallpapers/nema-default.png $(SHARE)/backgrounds/nema/nema-default.png
	install -Dm644 assets/wallpaper.svg $(SHARE)/backgrounds/nema/nema-default.svg
	# Documentation
	install -Dm644 README.md $(SHARE)/doc/nema-desktop/README.md
	install -Dm644 CHANGELOG.md $(SHARE)/doc/nema-desktop/CHANGELOG.md
	install -Dm644 ROADMAP.md $(SHARE)/doc/nema-desktop/ROADMAP.md
	install -Dm644 docs/COMPONENTS.md $(SHARE)/doc/nema-desktop/COMPONENTS.md

test:
	python3 -m unittest discover -s tests -v

.PHONY: install test
