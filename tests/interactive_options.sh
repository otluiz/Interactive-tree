#!/bin/sh
# Checks which options tree accepts with --interactive.
# Usage: make -C tree && tests/interactive_options.sh
unset STDDATA_FD
tree=$(cd "$(dirname "$0")/../tree" && pwd)/tree
[ -x "$tree" ] || { echo "build it first: make -C tree"; exit 1; }
dir=$(mktemp -d) || exit 1
trap 'rm -rf "$dir"' EXIT
cd "$dir" && mkdir d && echo keep > out || exit 1
fail=0

result() { # STATUS NAME
  if [ "$1" = 0 ]; then echo "ok   $2"; else echo "FAIL $2"; fail=1; fi
}
check() { # EXPECTED ARGS: run in a pseudo-terminal
  script -qec "'$tree' $2" /dev/null </dev/null | grep -qF -- "$1"
  result $? "$2"
}

for o in -J -X "-H ." "-o out" -N "-R -L 1" --du --prune --matchdirs --condense; do
  check "cannot be used with ${o%% *}." "--interactive $o d"
  check "cannot be used with ${o%% *}." "$o --interactive d"
done
check "cannot be used with --fromfile" "--interactive --fromfile d"
check "cannot be used with --fromfile" "--interactive --fromtabfile d"
[ "$(cat out)" = keep ]; result $? "-o leaves the file untouched"

for o in "" -a -d "-L 2" "-I x" --gitignore --dirsfirst -p -C; do
  check "not implemented yet" "--interactive $o d"
done
check "Invalid argument" "--interactivex d"
check "tree v" "--interactive --version"
check "--interactive  [error opening dir]" "-- --interactive"

"$tree" --interactive d 2>&1 | grep -q "requires a terminal"; result $? "output to a pipe"
exit $fail
