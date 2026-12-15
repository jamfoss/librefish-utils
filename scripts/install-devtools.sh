#!/bin/sh
# install-devtools.sh - install everything needed to build, test, debug and
# document librefish, with the system's package manager (asks for sudo).
#
# Usage: scripts/install-devtools.sh        (or: make dev-install)
#
# Supports dnf (Fedora, RHEL) and apt (Debian, Ubuntu). On other systems,
# install the same tools by hand; 'make dev' shows which are missing.
set -e

if command -v dnf >/dev/null 2>&1; then
    sudo dnf install -y gcc clang make libasan libubsan valgrind gdb \
        cppcheck clang-tools-extra python3 util-linux chafa less \
        doxygen pandoc black python3-flake8
elif command -v apt-get >/dev/null 2>&1; then
    sudo apt-get update
    sudo apt-get install -y gcc clang make valgrind gdb cppcheck \
        clang-format python3 util-linux bsdutils chafa less doxygen pandoc \
        black flake8
else
    echo "No dnf or apt-get here: install the tools that 'make dev' lists" >&2
    exit 1
fi

echo "Done. Check with: make dev"
