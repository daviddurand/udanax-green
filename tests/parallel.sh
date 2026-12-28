#!/bin/sh
# tests/parallel.sh -- run shell commands concurrently, print their output in
# the order given, and exit with the highest status (capped at 2, the
# "unexpected failure" status of the test drivers; a job that must count
# as unexpected on any failure ends with "|| exit 2").
#
# One command per line on standard input, run with sh.  At most XU_JOBS at
# a time (default: the number of processors).  Each job's output is
# buffered in a temporary directory, so the log reads as if run in turn.
jobs=${XU_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}
dir=$(mktemp -d "${TMPDIR:-/tmp}/xupar.XXXXXX") || exit 2
trap 'rm -rf "$dir"' EXIT INT TERM

n=0
while IFS= read -r cmd; do
    [ -n "$cmd" ] || continue
    n=$((n + 1))
    printf '%s\n' "$cmd" >"$dir/$n.cmd"
done

i=1
while [ $i -le $n ]; do
    echo $i
    i=$((i + 1))
done | xargs -P "$jobs" -I{} sh -c 'sh "$1/$2.cmd" >"$1/$2.out" 2>&1; echo $? >"$1/$2.st"' sh "$dir" {}

status=0
i=1
while [ $i -le $n ]; do
    cat "$dir/$i.out"
    s=$(cat "$dir/$i.st" 2>/dev/null || echo 2)
    if [ "$s" -gt 2 ]; then s=2; fi
    if [ "$s" -gt $status ]; then status=$s; fi
    i=$((i + 1))
done
exit $status
