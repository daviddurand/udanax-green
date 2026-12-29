#!/bin/sh
# Check that the working tree differs from a git revision only in comments
# and whitespace: compares the preprocessed, whitespace-free text of every C
# file (src/ and tests/unit/) with the same file at REV.
#
# __LINE__ is pinned to 0, so that macros which expand it (asserttumbler(),
# headers/common.h) do not count a comment that moves lines as a change.
#
# Usage: tools/comments-only.sh [REV]      (default REV: HEAD)
# Exit status 0 if no code changed, 1 otherwise (the changed files are listed).
# Run from the top of the repository.

set -u
REV=${1:-HEAD}
FLAGS="-E -P -std=c17 -Iheaders -DXU_WORD_BITS=64 -D_XOPEN_SOURCE=700 -D_FILE_OFFSET_BITS=64 -Wno-builtin-macro-redefined -D__LINE__=0"

TMP=$(mktemp -d "${TMPDIR:-/tmp}/comments-only.XXXXXX")
trap 'rm -rf "$TMP"' EXIT INT TERM
git archive "$REV" | tar -x -C "$TMP" || exit 2

changed=0
for f in src/*.c tests/unit/*.c; do
    if [ ! -f "$TMP/$f" ]; then
        echo "new file: $f"
        changed=1
        continue
    fi
    a=$(clang $FLAGS -Itests/unit "$f" 2>/dev/null | tr -d ' \t\n')
    b=$(cd "$TMP" && clang $FLAGS -Itests/unit "$f" 2>/dev/null | tr -d ' \t\n')
    if [ "$a" != "$b" ]; then
        echo "code changed: $f"
        changed=1
    fi
done
[ "$changed" -eq 0 ] && echo "comments and whitespace only (relative to $REV)"
exit "$changed"
