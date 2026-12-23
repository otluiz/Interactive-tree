#!/bin/sh
# Installs this tree and its manual for the current user; tree --version shows the commit.
# To undo: rm ~/.local/bin/tree ~/.local/share/man/man1/tree.1
set -e
cd "$(dirname "$0")"
build=$(git describe --always --dirty --abbrev=7 --exclude '*')
make -C tree clean >/dev/null
CPPFLAGS="$CPPFLAGS -DBUILD='\"$build\"'" make -C tree
install -D -m 755 tree/tree ~/.local/bin/tree
install -D -m 644 tree/doc/tree.1 ~/.local/share/man/man1/tree.1
~/.local/bin/tree --version
