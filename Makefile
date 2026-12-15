# Makefile for librefish.  'make help' lists every target.
#
# Common uses:
#   make                 the program, and a report of the optional tools
#   make cli             the program only: no checks, no helpers (minimal)
#   make test            every test this machine can run
#   make install         program, helpers, man pages, shell completions
#   make install PREFIX=$HOME/.local     install for one user, no sudo
#
# Building without make is described in docs/DEVDOCS.md, section 3.

# ---- Settings you may override: make CC=clang, make install PREFIX=... ----

CC      ?= cc
CFLAGS  ?= -O2
WARN    := -std=c99 -Wall -Wextra -Wpedantic -Wshadow -Wformat=2 \
           -Wmissing-prototypes
LDLIBS  := -ldl -lpthread -lm

PREFIX      ?= /usr/local
BINDIR      ?= $(PREFIX)/bin
MANDIR      ?= $(PREFIX)/share/man
BASHCOMPDIR ?= $(PREFIX)/share/bash-completion/completions
ZSHCOMPDIR  ?= $(PREFIX)/share/zsh/site-functions

BUILD   := build
SOURCES := $(wildcard src/*.c src/commands/*.c lib/*.c) vendor/argparse.c \
           vendor/cJSON.c vendor/b64lite.c vendor/sanitty.c vendor/metrimp.c
HEADERS := $(wildcard src/*.h src/commands/*.h lib/*.h) vendor/argparse.h \
           vendor/cJSON.h vendor/b64lite.h vendor/sanitty.h vendor/metrimp.h

# SQLite is big and never changes: compiled once, on its own, with its
# warnings off (they are SQLite's, not ours)
SQLITE_O := $(BUILD)/sqlite3.o

.PHONY: all cli nohelpers debug asan test stress deps dev dev-install docs \
        install install-cli uninstall clean help

# ---- Building ----

# The default: the program, then a short report of the optional tools
all: librefish
	@scripts/check-deps.sh helpers

# The program alone, for minimal systems: needs only a C compiler and make
cli: librefish
nohelpers: cli

librefish: $(SOURCES) $(HEADERS) $(SQLITE_O)
	$(CC) $(WARN) $(CFLAGS) $(SOURCES) $(SQLITE_O) $(LDLIBS) -o $@

librefish-debug: $(SOURCES) $(HEADERS) $(SQLITE_O)
	$(CC) $(WARN) -g -O0 $(SOURCES) $(SQLITE_O) $(LDLIBS) -o $@

debug: librefish-debug

librefish-asan: $(SOURCES) $(HEADERS) $(SQLITE_O)
	$(CC) $(WARN) -g -O0 -fsanitize=address,undefined -fno-omit-frame-pointer \
		$(SOURCES) $(SQLITE_O) $(LDLIBS) -o $@

asan: librefish-asan

$(SQLITE_O): vendor/sqlite3.c vendor/sqlite3.h
	@mkdir -p $(BUILD)
	$(CC) -c -O2 -w $< -o $@

# ---- Testing ----

# Every test that can run here, the ones needing python3 or script are
# skipped (with the reason) when those are missing. tests/run_all.sh
# holds the list, so this stays one line.
test: librefish-asan
	tests/run_all.sh $(CURDIR)/librefish-asan

# Long run: sanitizers, valgrind, fuzzing, static analysis (minutes)
stress:
	tests/stress/run_stress.sh

# ---- Checking and installing tools ----

# What is installed, for the program, helpers, tests and docs
deps:
	@scripts/check-deps.sh all

# The developer tools: debuggers, sanitizers, analyzers
dev:
	@scripts/check-deps.sh dev

# Install them with the system's package manager (asks for sudo)
dev-install:
	scripts/install-devtools.sh

# ---- Documentation ----

# The man pages and their HTML versions, each docs/NAME.1 from its source
# docs/NAME.1.md, built by devdoc (needs pandoc, and groff).
# DEVDOC is where devdoc is, change it with:
#   make docs DEVDOC=/path/to/devdoc
DEVDOC ?= ../../devdoc

MANPAGES := librefish.1 librefish-img.1 librefish-yaml.1

docs:
	$(DEVDOC)/devdoc.py -n -f $(MANPAGES:%=docs/%.md)

# ---- Installing ----

install: librefish install-cli
	install -m 755 tools/librefish-img.py $(DESTDIR)$(BINDIR)/librefish-img
	install -m 755 tools/librefish-yaml $(DESTDIR)$(BINDIR)/librefish-yaml
	install -d $(DESTDIR)$(MANDIR)/man1 $(DESTDIR)$(BASHCOMPDIR) \
		$(DESTDIR)$(ZSHCOMPDIR)
	install -m 644 $(MANPAGES:%=docs/%) $(DESTDIR)$(MANDIR)/man1/
	install -m 644 completions/librefish.bash $(DESTDIR)$(BASHCOMPDIR)/librefish
	install -m 644 completions/librefish.bash $(DESTDIR)$(ZSHCOMPDIR)/librefish.bash
	install -m 644 completions/_librefish $(DESTDIR)$(ZSHCOMPDIR)/_librefish

# The program alone
install-cli: librefish
	install -d $(DESTDIR)$(BINDIR)
	install -m 755 librefish $(DESTDIR)$(BINDIR)/librefish

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/librefish $(DESTDIR)$(BINDIR)/librefish-img \
		$(DESTDIR)$(BINDIR)/librefish-yaml \
		$(MANPAGES:%=$(DESTDIR)$(MANDIR)/man1/%) \
		$(DESTDIR)$(BASHCOMPDIR)/librefish $(DESTDIR)$(ZSHCOMPDIR)/librefish.bash \
		$(DESTDIR)$(ZSHCOMPDIR)/_librefish

clean:
	rm -rf $(BUILD) librefish librefish-debug librefish-asan

# ---- The list of targets ----

help:
	@echo "Building:"
	@echo "  make              the program, and a report of the optional tools"
	@echo "  make cli          the program only (alias: make nohelpers)"
	@echo "  make debug        ./librefish-debug: debug symbols, no optimization"
	@echo "  make asan         ./librefish-asan: AddressSanitizer + UBSan"
	@echo "Testing:"
	@echo "  make test         every test this machine can run"
	@echo "  make stress       sanitizers, valgrind, fuzzing (slow)"
	@echo "Tools:"
	@echo "  make deps         what is installed, for every part"
	@echo "  make dev          check the developer tools"
	@echo "  make dev-install  install them (dnf or apt, asks for sudo)"
	@echo "  make docs         rebuild the man pages and their HTML (devdoc)"
	@echo "Installing (PREFIX=/usr/local, DESTDIR for packaging):"
	@echo "  make install      program, librefish-img, librefish-yaml,"
	@echo "                    man pages, completions"
	@echo "  make install-cli  the program only"
	@echo "  make uninstall    remove what install put in place"
	@echo "  make clean        remove what the build made"
