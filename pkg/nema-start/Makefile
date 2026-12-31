# Nema Start: installs under DESTDIR/PREFIX.   sudo make install
PREFIX  ?= /usr
DESTDIR ?=
SYSCONFDIR ?= /etc
LIB     = $(DESTDIR)$(PREFIX)/lib/nema-start
SHARE   = $(DESTDIR)$(PREFIX)/share

install:
	install -Dm755 bin/nema-start $(DESTDIR)$(PREFIX)/bin/nema-start
	install -d $(LIB)/nema_start
	install -m644 nema_start/*.py $(LIB)/nema_start/
	install -Dm644 assets/nema.svg $(SHARE)/nema-start/nema.svg
	install -Dm644 assets/nema-56.png $(SHARE)/nema-start/nema-56.png
	install -Dm644 assets/nema.svg $(SHARE)/icons/hicolor/scalable/apps/nema-start.svg
	install -Dm644 data/nema-start.desktop $(SHARE)/applications/nema-start.desktop
	# Component: the Nema session keeps it in memory (instant opening) and restarts it if it dies
	install -Dm644 data/nema-start-autostart.desktop $(DESTDIR)$(SYSCONFDIR)/xdg/autostart/nema-start.desktop
	install -Dm644 README.md $(SHARE)/doc/nema-start/README.md
	install -Dm644 CHANGELOG.md $(SHARE)/doc/nema-start/CHANGELOG.md

test:
	python3 -m unittest discover -s tests -v
	bash tests/integration.sh

.PHONY: install test

CFLAGS ?= -O2 -Wall -Wextra
SRC = src/main.c src/ui.c src/core.c src/system.c src/json.c

build/nema-start: $(SRC) $(wildcard src/*.h)
	@mkdir -p build
	$(CC) $(CFLAGS) -D_GNU_SOURCE -Isrc $(SRC) -o $@ $(LDFLAGS) $$(pkg-config --cflags --libs gtk+-3.0 gio-unix-2.0) -lm

# the C version replaces the Python one only when you ask for it
install-c: install build/nema-start
	install -Dm755 build/nema-start $(DESTDIR)$(PREFIX)/bin/nema-start
	rm -rf $(LIB)

test-c:
	@mkdir -p build
	$(CC) -Wall -Wextra -g -D_GNU_SOURCE -Isrc src/core.c src/json.c tests/test-core.c -o build/test-core $$(pkg-config --cflags --libs glib-2.0) -lm
	$(CC) -Wall -Wextra -g -D_GNU_SOURCE -Isrc src/system.c tests/test-system.c -o build/test-system $$(pkg-config --cflags --libs glib-2.0)
	./build/test-core
	./build/test-system

.PHONY: test-c install-c
