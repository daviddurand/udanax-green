#!/bin/sh
# dropxpass.sh DATAFILE [BUILD_DIR]: run the engine tests of DATAFILE and
# drop the "xfail REF" prefix of every case that passes (XPASS), until none
# is left -- for freshly generated files, whose models may mark cases as
# known bugs that are fixed by now.  BUILD_DIR defaults to the tests' build,
# build/w64-anative-dall-call (DEBUG=all CHECK=all; 'make unit' builds its
# engine_test).
set -e
file=$1
build=${2:-build/w64-anative-dall-call}
[ -f "$file" ] || { echo "usage: $0 DATAFILE [BUILD_DIR]" >&2; exit 2; }
for i in 1 2 3 4; do
    lines=$("$build/engine_test" "$file" 2>&1 | sed -n 's/^.*\.txt:\([0-9]*\): XPASS.*/\1/p')
    [ -z "$lines" ] && break
    for n in $lines; do
        sed -i.bak "${n}s/^    xfail [^ ]* /    /" "$file" && rm -f "$file.bak"
    done
done
"$build/engine_test" "$file" 2>&1 | tail -1
