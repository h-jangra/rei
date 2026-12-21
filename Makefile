# Fresh Void Linux install:  make        (runs ./install.sh)
# Dev targets:               make build / test / install / uninstall / setup

BUILD := build
PREFIX ?= /usr/local
DESTDIR ?=
SUDO := $(if $(DESTDIR),,$(shell [ "$$(id -u)" -eq 0 ] || echo sudo))
APPS := player,files,text,images,calculator,viewer,videos,software

ALL_APPS := player,files,text,images,calculator,viewer,videos,software

ifeq ($(APPS),all)
APPS_OPT := -Dapps=$(ALL_APPS)
else ifeq ($(APPS),none)
APPS_OPT := -Dapps=
else ifneq ($(APPS),)
APPS_OPT := -Dapps=$(APPS)
else
APPS_OPT :=
endif

BINARIES := rei rei-settings rei-tools rei-lock rei-greet rei-player rei-files rei-text rei-images rei-calculator rei-viewer rei-videos rei-software rei-portal-filechooser

DEV_BIN := /usr/local/bin

.PHONY: all setup help compile build test link unlink install uninstall restart clean

all: setup

setup:
	./install.sh

help:
	@printf '%s\n' \
		'make                  Fresh Void Linux setup' \
		'make build            Compile only' \
		'make compile          Compile only' \
		'make build APPS=all   Compile all apps' \
		'make test             Run tests' \
		'make dev              Create/update development symlinks' \
		'make install          Production installation' \
		'make uninstall        Remove production installation' \
		'make restart          Restart running Rei shell' \
		'make clean            Remove build directory'

compile:
	@if [ -d "$(BUILD)/meson-private" ]; then \
		meson setup --reconfigure "$(BUILD)" --prefix="$(PREFIX)" -Dbuildtype=release -Db_lto=true $(APPS_OPT) >/dev/null; \
	else \
		meson setup "$(BUILD)" --prefix="$(PREFIX)" -Dbuildtype=release -Db_lto=true $(APPS_OPT); \
	fi
	ninja -C "$(BUILD)" $(if $(JOBS),-j$(JOBS))

build: compile

test:
	meson test -C "$(BUILD)" --print-errorlogs

link:
	@mkdir -p "$(DEV_BIN)"
	@set -e; for name in $(BINARIES); do \
		src="$(BUILD)/$$name"; \
		if [ -x "$$src" ]; then \
			ln -sfn "$$(realpath "$$src")" "$(DEV_BIN)/$$name"; \
			echo "Linked $$name"; \
		fi; \
	done

unlink:
	@set -e; for name in $(BINARIES); do \
		link="$(DEV_BIN)/$$name"; \
		expected="$$(realpath -m "$(BUILD)/$$name")"; \
		if [ -L "$$link" ] && [ "$$(readlink "$$link")" = "$$expected" ]; then \
			rm -f "$$link"; \
			echo "Unlinked $$name"; \
		fi; \
	done

install: 
	$(SUDO) meson install -C "$(BUILD)" --no-rebuild $(if $(DESTDIR),--destdir "$(DESTDIR)")
	./scripts/install-runtime.sh
	./scripts/install-desktop-entries.sh
	@if [ -n "$(SUDO)" ] && [ -e "$(BUILD)/meson-logs/install-log.txt" ]; then \
		$(SUDO) chown "$$(id -u):$$(id -g)" "$(BUILD)/meson-logs/install-log.txt"; \
	fi
	@echo "Installed to $(DESTDIR)$(PREFIX)/bin"

restart:
	./scripts/restart.sh

uninstall:
	@for b in $(BINARIES); do \
		$(SUDO) rm -f "$(DESTDIR)$(PREFIX)/bin/$$b"; \
	done
	rm -f "$${XDG_DATA_HOME:-$$HOME/.local/share}/applications"/rei-*.desktop
	rm -rf "$${XDG_DATA_HOME:-$$HOME/.local/share}/rei/runtime"
	@echo "Production binaries and runtime entries removed"

clean:
	rm -rf "$(BUILD)"
