# Nema Start: installs under DESTDIR/PREFIX.   make && sudo make install
PREFIX  ?= /usr
DESTDIR ?=
SYSCONFDIR ?= /etc
SHARE   = $(DESTDIR)$(PREFIX)/share
CC      ?= cc
CFLAGS  ?= -O2 -g
WARN     = -Wall -Wextra
GUI_DEPS = gtk+-3.0 gio-unix-2.0
SRCS     = src/main.c src/ui.c src/core.c src/json.c src/sys.c
HDRS     = src/app.h src/core.h src/json.h src/sys.h

all: build/nema-start

build/nema-start: $(SRCS) $(HDRS)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -Isrc $(SRCS) -o $@ $$(pkg-config --cflags --libs $(GUI_DEPS)) -lm $(LDFLAGS)

install: build/nema-start
	install -Dm755 build/nema-start $(DESTDIR)$(PREFIX)/bin/nema-start
	install -Dm644 assets/nema.svg $(SHARE)/nema-start/nema.svg
	install -Dm644 assets/nema-56.png $(SHARE)/nema-start/nema-56.png
	install -Dm644 assets/nema.svg $(SHARE)/icons/hicolor/scalable/apps/nema-start.svg
	install -Dm644 data/nema-start.desktop $(SHARE)/applications/nema-start.desktop
	# Component: the Nema session keeps it in memory (instant opening) and restarts it if it dies
	install -Dm644 data/nema-start-autostart.desktop $(DESTDIR)$(SYSCONFDIR)/xdg/autostart/nema-start.desktop
	install -Dm644 README.md $(SHARE)/doc/nema-start/README.md
	install -Dm644 CHANGELOG.md $(SHARE)/doc/nema-start/CHANGELOG.md

test-c:
	@mkdir -p build
	$(CC) $(WARN) -g -Isrc src/core.c src/json.c tests/test-core.c -o build/test-core $$(pkg-config --cflags --libs glib-2.0) -lm
	$(CC) $(WARN) -g -Isrc src/sys.c tests/test-sys.c -o build/test-sys $$(pkg-config --cflags --libs glib-2.0)
	./build/test-core
	./build/test-sys

test: test-c build/nema-start
	bash tests/integration.sh

clean:
	rm -rf build

.PHONY: all install test test-c clean
