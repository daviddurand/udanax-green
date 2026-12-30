#!/bin/sh
# tests/xufe/run.sh BUILD_DIR FILE.in -- run a xufe session script against
# backend and backenddaemon and compare what xufe prints with FILE.out.
#
# The script's "# servers: backend|daemon|both" line (default both) says
# which; a "# options: ..." line gives xufe options (e.g. -r).  Each run
# is in a fresh temporary directory holding a copy of tests/xufe/files/
# (for uploads); the daemon listens on a free port and xufe logs in as
# 1.1.0.1, so the sessions are the same.  xufe's opening
# lines (up to "xufe: help lists the requests", which differ by server)
# are not compared.  Exit status 0 if every run matched, 2 if not.
build=$1
in=$2
here=$(cd "$(dirname "$0")" && pwd)
build=$(cd "$build" && pwd)
out=${in%.in}.out
name=$(basename "$in")
servers=$(sed -n 's/^# servers: *//p' "$in")
options=$(sed -n 's/^# options: *//p' "$in")
[ -n "$servers" ] || servers=both
[ "$servers" = both ] && servers="backend daemon"
status=0

freeport() {
    perl -MIO::Socket::INET -e \
        'print IO::Socket::INET->new(Listen => 1, LocalAddr => "127.0.0.1", LocalPort => 0)->sockport'
}

listening() {
    perl -MIO::Socket::INET -e \
        'exit !IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $ARGV[0])' "$1"
}

for server in $servers; do
    dir=$(mktemp -d "${TMPDIR:-/tmp}/xufe.XXXXXX") || exit 2
    cp "$here"/files/* "$dir"/ 2>/dev/null
    cd "$dir" || exit 2
    if [ "$server" = backend ]; then
        "$build/xufe" $options <"$here/$name" >got 2>&1
        st=$?
    else
        tries=0
        while :; do
            port=$(freeport)
            "$build/backenddaemon" -o daemon.port="$port" &
            pid=$!
            i=0
            while [ $i -lt 100 ] && kill -0 $pid 2>/dev/null && ! listening "$port"; do
                sleep 0.1
                i=$((i + 1))
            done
            kill -0 $pid 2>/dev/null && break
            tries=$((tries + 1)) # the port was taken: another
            if [ $tries -ge 5 ]; then
                echo "$name (daemon): FAIL: the daemon does not start"
                exit 2
            fi
        done
        "$build/xufe" $options -p "$port" -a 1.1.0.1 <"$here/$name" >got 2>&1
        st=$?
        kill $pid
        wait $pid
    fi
    sed '1,/^xufe: help lists the requests$/d' got >body
    if [ $st -ne 0 ]; then
        echo "$name ($server): FAIL: xufe exited with status $st"
        tail -5 got
        status=2
    elif ! diff -u "$here/$(basename "$out")" body >diff; then
        echo "$name ($server): FAIL: the output differs from $(basename "$out"):"
        cat diff
        status=2
    fi
    cd "$here" && rm -rf "$dir"
done
[ $status -eq 0 ] && echo "$name: xufe sessions passed ($servers)"
exit $status
