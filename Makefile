# end4PC Makefile
# Fresh Void Linux install:  make        (runs ./install.sh)
# Dev targets:               make build / test / install / uninstall / setup

BUILD := build
PREFIX ?= /usr/local
DESTDIR ?=
ALL_APPS := play3r,fil3s,t3xt,imag3s,calculat3,part3d,view3r,vid3os,softwar3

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
	meson install -C "$(BUILD)" $(if $(DESTDIR),--destdir "$(DESTDIR)")
	./scripts/install-desktop-entries.sh
	@echo "installed binaries to $(DESTDIR)$(PREFIX)/bin (no build/ symlinks)"

uninstall:
	@for b in end4pC end4pC-settings end4pC-tools end4pC-lock end4pC-greet end4pC-play3r end4pC-fil3s end4pC-t3xt end4pC-imag3s end4pC-calculat3 end4pC-view3r end4pC-part3d end4pC-part3d-write end4pC-vid3os end4pC-softwar3 end4pC-portal-filechooser; do \
		rm -f "$(DESTDIR)$(PREFIX)/bin/$$b"; \
	done
	rm -f "$${XDG_DATA_HOME:-$$HOME/.local/share}/applications"/end4pC-*.desktop
	@echo "removed installed binaries and menu entries (build/ and settings kept)"

clean:
	rm -rf "$(BUILD)"
