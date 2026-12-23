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
# Only in the installed manual, it makes no sense in the one sent upstream:
cat >> ~/.local/share/man/man1/tree.1 <<'END'
.SH LOCAL INSTALLATION
This version was installed by install_local.sh, next to the \fBtree\fP of the
system.  To go back to the \fBtree\fP of Debian:
.PP
.nf
rm ~/.local/bin/tree ~/.local/share/man/man1/tree.1
hash -r
.fi
.PP
\fBtree --version\fP shows the installed commit.
END
~/.local/bin/tree --version
