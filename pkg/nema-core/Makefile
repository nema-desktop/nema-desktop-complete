# Nema Desktop: installs the files under DESTDIR/PREFIX.
# Used by the PKGBUILD; can also be run by hand:  sudo make install
PREFIX  ?= /usr
DESTDIR ?=

BINS     = nema-launch nema-power nema-volume nema-screenshot nema-reset nema-doctor nema-kbd nema-open nema-autostart nema-report nema-report-dialog \
           nema-polkit-agent nema-notifyd nema-picom nema-wallpaper-default nema-hide-wm-sessions \
           nema-power-dialog nema-idle nema-osd nema-brightness nema-media nema-battery nema-snap \
           nema-theme nema-fix nema-t nema-admin nema-edge-snap nema-taskmgr nema-lock nema-clipboard nema-welcome nema-control nema-users nema-software nema-updates nema-a11y nema-auth nema-appmenu nema-display nema-automount nema-network nema-hotcorners
SHARE    = $(DESTDIR)$(PREFIX)/share
DEFAULTS = $(SHARE)/nema-desktop/defaults

# Tools written in C: compiled from src/ and installed from build/. The rest are scripts in bin/.
C_BINS   = nema-t nema-kbd nema-welcome nema-updates nema-automount nema-a11y nema-clipboard \
           nema-snap nema-edge-snap nema-display nema-network nema-hotcorners \
           nema-appmenu nema-osd nema-idle nema-auth \
           nema-power-dialog nema-users nema-control nema-fix \
           nema-autostart nema-taskmgr nema-software nema-admin nema-report-dialog
SCRIPTS  = $(filter-out $(C_BINS),$(BINS))

CC         ?= cc
PKG_CONFIG ?= pkg-config
BUILD      ?= build
CFLAGS     ?= -O2 -g
# strict while developing; packages build with WERROR= so that a newer compiler cannot break them
WERROR     ?= -Werror

WARNINGS  = -Wall -Wextra -Wpedantic $(WERROR) -Wshadow -Wformat=2 -Wstrict-prototypes \
            -Wmissing-prototypes -Wold-style-definition -Wvla -Wundef -Wnull-dereference \
            -Wimplicit-fallthrough -Wwrite-strings -Wno-deprecated-declarations
HARDENING = -fstack-protector-strong -fstack-clash-protection -fPIE -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3
HARDEN_LD = -pie -Wl,-z,relro,-z,now,-z,noexecstack
# GTK headers are not ours: treat them as system headers so that -Werror stays about Nema
pc_cflags = $(patsubst -I%,-isystem %,$(shell $(PKG_CONFIG) --cflags $(1)))
ALL_CFLAGS = -std=c11 -D_DEFAULT_SOURCE $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(HARDENING) -Isrc/common -Isrc/tools

GLIB_PKGS = gio-2.0
GTK_PKGS  = gtk+-3.0
JSON_PKGS = json-glib-1.0
COMMON    = src/common/nema-common.c src/common/nema-i18n.c src/common/nema-distro.c src/common/nema-json.c
LOGIC     = src/tools/nema-updates-notice.c src/tools/nema-automount-wanted.c \
            src/tools/nema-a11y-logic.c src/tools/nema-history.c \
            src/tools/nema-geometry.c src/tools/nema-display-logic.c src/tools/nema-network-logic.c \
            src/tools/nema-appmenu-logic.c src/tools/nema-idle-logic.c src/tools/nema-auth-logic.c \
            src/tools/nema-users-logic.c src/tools/nema-control-logic.c \
            src/tools/nema-autostart-logic.c src/tools/nema-taskmgr-logic.c src/tools/nema-software-logic.c \
            src/tools/nema-admin-logic.c src/common/nema-words.c
HEADERS   = $(wildcard src/common/*.h src/tools/*.h)
PROGRAMS  = $(addprefix $(BUILD)/bin/,$(C_BINS))

all: $(PROGRAMS)

define program
$(BUILD)/bin/$(1): src/tools/$(1).c $(2) $(HEADERS)
	@mkdir -p $$(@D)
	$$(CC) $$(ALL_CFLAGS) $$(call pc_cflags,$(3)) $$(filter %.c,$$^) -o $$@ $$(HARDEN_LD) $$(LDFLAGS) $$(shell $$(PKG_CONFIG) --libs $(3)) $(4)
endef

$(eval $(call program,nema-report-dialog,,$(GTK_PKGS)))
$(eval $(call program,nema-t,src/common/nema-common.c src/common/nema-i18n.c,$(GLIB_PKGS)))
$(eval $(call program,nema-kbd,src/common/nema-common.c,$(GLIB_PKGS) x11))
$(eval $(call program,nema-welcome,src/common/nema-common.c,$(GTK_PKGS)))
$(eval $(call program,nema-updates,src/common/nema-common.c src/common/nema-distro.c src/tools/nema-updates-notice.c,$(GLIB_PKGS)))
$(eval $(call program,nema-automount,src/common/nema-common.c src/tools/nema-automount-wanted.c,$(GTK_PKGS)))
$(eval $(call program,nema-a11y,src/common/nema-common.c src/tools/nema-a11y-logic.c,$(GTK_PKGS)))
$(eval $(call program,nema-clipboard,src/tools/nema-history.c,$(GTK_PKGS)))
$(eval $(call program,nema-snap,src/common/nema-common.c src/tools/nema-geometry.c,$(GLIB_PKGS)))
$(eval $(call program,nema-edge-snap,src/common/nema-common.c src/tools/nema-geometry.c,$(GTK_PKGS)))
$(eval $(call program,nema-display,src/common/nema-common.c src/common/nema-json.c src/tools/nema-display-logic.c,$(GLIB_PKGS) $(JSON_PKGS)))
$(eval $(call program,nema-network,src/common/nema-common.c src/tools/nema-network-logic.c,$(GTK_PKGS)))
$(eval $(call program,nema-hotcorners,src/common/nema-common.c src/common/nema-json.c,$(GTK_PKGS) $(JSON_PKGS)))
$(eval $(call program,nema-appmenu,src/tools/nema-appmenu-logic.c,$(GLIB_PKGS)))
$(eval $(call program,nema-osd,src/common/nema-common.c src/common/nema-i18n.c src/common/nema-palette.c,$(GTK_PKGS),-lm))
$(eval $(call program,nema-power-dialog,src/common/nema-common.c src/common/nema-i18n.c src/common/nema-palette.c,$(GTK_PKGS),-lm))
$(eval $(call program,nema-users,src/common/nema-common.c src/common/nema-distro.c src/tools/nema-users-logic.c,$(GTK_PKGS)))
$(eval $(call program,nema-control,src/common/nema-common.c src/common/nema-distro.c src/tools/nema-control-logic.c,$(GTK_PKGS)))
$(eval $(call program,nema-fix,src/common/nema-common.c,$(GLIB_PKGS)))
$(eval $(call program,nema-autostart,src/common/nema-common.c src/common/nema-words.c src/tools/nema-autostart-logic.c,$(GLIB_PKGS) $(JSON_PKGS)))
$(eval $(call program,nema-taskmgr,src/common/nema-common.c src/common/nema-i18n.c src/tools/nema-taskmgr-logic.c,$(GTK_PKGS)))
$(eval $(call program,nema-software,src/common/nema-common.c src/common/nema-distro.c src/tools/nema-software-logic.c,$(GTK_PKGS)))
$(eval $(call program,nema-admin,src/common/nema-common.c src/common/nema-i18n.c src/common/nema-words.c src/tools/nema-admin-logic.c,$(GLIB_PKGS)))
$(eval $(call program,nema-idle,src/common/nema-common.c src/tools/nema-idle-logic.c,$(GLIB_PKGS) x11 xscrnsaver,-lm))
$(eval $(call program,nema-auth,src/common/nema-common.c src/tools/nema-auth-logic.c,$(GTK_PKGS) polkit-agent-1))

SANITIZE = -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
$(BUILD)/test-core: tests/c/test-core.c $(COMMON) $(LOGIC) $(HEADERS)
	@mkdir -p $(@D)
	$(CC) $(ALL_CFLAGS) $(SANITIZE) $(call pc_cflags,$(GLIB_PKGS) $(JSON_PKGS)) $(filter %.c,$^) -o $@ $(LDFLAGS) $(shell $(PKG_CONFIG) --libs $(GLIB_PKGS) $(JSON_PKGS))

$(BUILD)/test-ports: tests/c/test-ports.c $(COMMON) $(LOGIC) $(HEADERS)
	@mkdir -p $(@D)
	$(CC) $(ALL_CFLAGS) $(SANITIZE) $(call pc_cflags,$(GLIB_PKGS) $(JSON_PKGS)) $(filter %.c,$^) -o $@ $(LDFLAGS) $(shell $(PKG_CONFIG) --libs $(GLIB_PKGS) $(JSON_PKGS))

check: all $(BUILD)/test-core $(BUILD)/test-ports
	G_DEBUG=fatal-criticals G_SLICE=always-malloc $(BUILD)/test-core
	G_DEBUG=fatal-criticals G_SLICE=always-malloc $(BUILD)/test-ports

# static analysis of every C file (GCC only)
analyze:
	for f in src/common/*.c src/tools/*.c; do \
	  echo "analyze $$f"; $(CC) $(ALL_CFLAGS) -fanalyzer $(call pc_cflags,$(GTK_PKGS) $(JSON_PKGS) x11 xscrnsaver polkit-agent-1) -c $$f -o /dev/null || exit 1; \
	done

install: all
	for b in $(SCRIPTS); do install -Dm755 bin/$$b $(DESTDIR)$(PREFIX)/bin/$$b; done
	for b in $(C_BINS); do install -Dm755 $(BUILD)/bin/$$b $(DESTDIR)$(PREFIX)/bin/$$b; done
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
	# The Arabic strings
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

# developer tool: regenerate the title bar images and the light theme file
$(BUILD)/gen-titlebar-glyphs: tools/gen-titlebar-glyphs.c
	@mkdir -p $(@D)
	$(CC) -std=c11 -D_DEFAULT_SOURCE $(CFLAGS) $(WARNINGS) $< -o $@ $(LDFLAGS) -lm

glyphs: $(BUILD)/gen-titlebar-glyphs
	$(BUILD)/gen-titlebar-glyphs theme

$(BUILD)/test-shipped: tests/c/test-shipped.c
	@mkdir -p $(@D)
	$(CC) -std=c11 -D_DEFAULT_SOURCE $(CFLAGS) -Wall -Wextra $(WERROR) $(call pc_cflags,glib-2.0) $< -o $@ $(LDFLAGS) $(shell $(PKG_CONFIG) --libs glib-2.0)

test: check $(BUILD)/test-shipped
	$(BUILD)/test-shipped
	python3 -m unittest discover -s tests -v

clean:
	rm -rf $(BUILD)

.PHONY: all check analyze glyphs install test clean
