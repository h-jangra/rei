# end4PC Makefile
# Fresh Void Linux install:  make        (runs ./install.sh)
# Dev targets:               make build / test / install / uninstall / setup

BUILD := build
PREFIX ?= /usr/local
DESTDIR ?=
# Installing to $(PREFIX) and writing build/meson-logs needs root unless staging with DESTDIR.
SUDO := $(if $(DESTDIR),,$(shell [ "$$(id -u)" -eq 0 ] || echo sudo))
ALL_APPS := player,files,text,images,calculator,disks,viewer,videos,software

ifeq ($(APPS),all)
APPS_OPT := -Dapps=$(ALL_APPS)
else ifeq ($(APPS),none)
APPS_OPT := -Dapps=
else ifneq ($(APPS),)
APPS_OPT := -Dapps=$(APPS)
else
APPS_OPT :=
endif

.PHONY: all setup build test install uninstall clean help

all: setup

setup:
	./install.sh

help:
	@printf '%s\n' \
		'make / make setup       full Void Linux setup (standalone installer)' \
		'make build              build only' \
		'make test               run tests' \
		'make install            install built binaries to $(PREFIX)/bin' \
		'make install DESTDIR=…  staged install' \
		'make uninstall          remove installed binaries and menu entries' \
		'make clean              delete build/'

build:
	@if [ -d "$(BUILD)/meson-private" ]; then \
		meson setup --reconfigure "$(BUILD)" --prefix="$(PREFIX)" -Dbuildtype=release -Db_lto=true $(APPS_OPT) >/dev/null; \
	else \
		meson setup "$(BUILD)" --prefix="$(PREFIX)" -Dbuildtype=release -Db_lto=true $(APPS_OPT); \
	fi
	ninja -C "$(BUILD)" $(if $(JOBS),-j$(JOBS))

test:
	meson test -C "$(BUILD)" --print-errorlogs

install: build
	$(SUDO) meson install -C "$(BUILD)" --no-rebuild $(if $(DESTDIR),--destdir "$(DESTDIR)")
	./scripts/install-desktop-entries.sh
	@if [ -n "$(SUDO)" ] && [ -e "$(BUILD)/meson-logs/install-log.txt" ]; then $(SUDO) chown "$$(id -u):$$(id -g)" "$(BUILD)/meson-logs/install-log.txt"; fi
	@echo "installed binaries to $(DESTDIR)$(PREFIX)/bin (no build/ symlinks)"

uninstall:
	@for b in rei rei-settings rei-tools rei-lock rei-greet rei-player rei-files rei-text rei-images rei-calculator rei-viewer rei-disks rei-disks-write rei-videos rei-software rei-portal-filechooser; do \
		$(SUDO) rm -f "$(DESTDIR)$(PREFIX)/bin/$$b"; \
	done
	rm -f "$${XDG_DATA_HOME:-$$HOME/.local/share}/applications"/rei-*.desktop
	@echo "removed installed binaries and menu entries (build/ and settings kept)"

clean:
	rm -rf "$(BUILD)"
