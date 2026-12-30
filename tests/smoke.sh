#!/bin/sh
# Smoke test: check that each program starts up and answers a few requests.
#
# Usage: tests/smoke.sh BUILD_DIR [PLACES]
#
# PLACES is the number of digits in a tumbler the programs were built with
# (NPLACES, make PLACES=...; default 16).
#
# Each program writes enf.enf (and logs) into its current directory, so every
# test runs in a fresh temporary directory.

set -u

BUILD_DIR=${1:?usage: $0 BUILD_DIR [PLACES]}
PLACES=${2:-16}
case $BUILD_DIR in
    /*) ;;
    *) BUILD_DIR=$(pwd)/$BUILD_DIR ;;
esac

TMP=$(mktemp -d "${TMPDIR:-/tmp}/xusmoke.XXXXXX")
trap 'rm -rf "$TMP"' EXIT INT TERM

failures=0

pass() { echo "PASS: $1"; }
fail() {
    echo "FAIL: $1"
    failures=$((failures + 1))
}

# Run a command with a time limit (no coreutils 'timeout' on stock macOS).
with_timeout() {
    secs=$1
    shift
    perl -e 'alarm shift; exec { $ARGV[0] } @ARGV or die "exec: $!"' "$secs" "$@"
}

# --- xumain: interactive debugging front end --------------------------------
# create document (11), insert "hello, world\n" at 1.1 (0), retrieve the
# document's vspan (14), quit (16).
mkdir "$TMP/xumain" && cd "$TMP/xumain" || exit 1
out=$(printf '11\n0\nhello, world\n\n1.1.0.1.0.1\n1.1\n14\n1.1.0.1.0.1\n16\n' |
    with_timeout 10 "$BUILD_DIR/xumain" 2>&1)
if echo "$out" | grep -q 'span width: 0.13' && echo "$out" | grep -q 'Good Bye'; then
    pass "xumain creates a document, inserts and retrieves text"
else
    fail "xumain"
    echo "$out" | sed 's/^/    /'
fi

# --- xumain help: "?" and "help" list the requests, in two groups ------------
# Neither is a request: no failure line; "hx" is not help and is refused.
out=$(printf '?\nhelp\nhx\n16\n' | with_timeout 10 "$BUILD_DIR/xumain" 2>/dev/null)
groups=$(echo "$out" | grep -c 'xumain only (debugging):')
if [ "$groups" -eq 2 ] &&
    echo "$out" | grep -q '^   0  INSERT  .*insert text' &&
    echo "$out" | grep -q '^  38  CREATENODE_OR_ACCOUNT' &&
    echo "$out" | grep -q '^  15  SETDEBUG' &&
    [ "$(echo "$out" | grep -c '? [0-9]: ')" -eq 1 ] &&
    echo "$out" | grep -q '? 1: malformed request' &&
    echo "$out" | grep -q 'Good Bye'; then
    pass "xumain lists its requests for ? and help"
else
    fail "xumain help"
    echo "$out" | sed 's/^/    /'
fi

# --- xumain again: re-open the enf.enf written above -------------------------
# retrieve text (5): one vspec on document 1.1.0.1.0.1, span 1.1 width 0.13.
out=$(printf '5\ny\nn\n1.1.0.1.0.1\ny\n1.1\n0.13\nn\nn\n16\n' |
    with_timeout 10 "$BUILD_DIR/xumain" 2>&1)
if echo "$out" | grep -q 'hello, world'; then
    pass "xumain re-opens enf.enf and retrieves the saved text"
else
    fail "xumain re-open"
    echo "$out" | sed 's/^/    /'
fi
# The text comes after the prompts printed before it, not first (puttext()
# wrote it past the stdio buffer).
if [ "$(echo "$out" | head -n 1)" != 'hello, world' ] &&
    echo "$out" | grep -A3 'vstuff is:' | grep -q 'hello, world'; then
    pass "xumain prints retrieved text in order with its other output"
else
    fail "xumain output order"
    echo "$out" | sed 's/^/    /'
fi

# --- xumain at the end of its input: a QUIT ----------------------------------
# Also in the middle of a request's arguments (14 without its document):
# that request is refused, then the end of input quits.  (It used to loop,
# printing prompts, forever.)
for input in '' '14\n'; do
    out=$(printf "$input" | with_timeout 10 "$BUILD_DIR/xumain" 2>/dev/null)
    st=$?
    if [ $st -eq 0 ] && [ "$(echo "$out" | grep -c 'Good Bye')" -eq 1 ]; then
        pass "xumain quits at the end of its input ($(printf "$input" | wc -c | tr -d ' ') bytes)"
    else
        fail "xumain at the end of its input (status $st)"
        echo "$out" | tail -5 | sed 's/^/    /'
    fi
done

# fr REQUEST: REQUEST with its FEBE length prefix ("LENGTH:REQUEST"); a
# reply is framed the same way.
fr() {
    printf '%d:%s' "${#1}" "$1"
}

# --- backend: FEBE protocol on stdin/stdout ---------------------------------
# handshake (P2~), create document (11~), quit (16~); the replies are
# framed like the requests.
mkdir "$TMP/backend" && cd "$TMP/backend" || exit 1
out=$(printf '\nP2~%s%s' "$(fr 11~)" "$(fr 16~)" | with_timeout 10 "$BUILD_DIR/backend" 2>&1)
if [ "$out" = "$(printf '\nP2~%s%s' "$(fr 11~0.1.1.0.1.0.1~)" "$(fr 16~)")" ]; then
    pass "backend completes FEBE handshake and creates a document"
else
    fail "backend (got: $(printf '%s' "$out" | od -c | head -3))"
fi

# The front end gone in the middle of the handshake: a clean exit, no enf.enf
# (it used to crash in diskexit(), before init()).
mkdir "$TMP/handshake" && cd "$TMP/handshake" || exit 1
printf '\nP2' | with_timeout 10 "$BUILD_DIR/backend" >/dev/null 2>&1
st=$?
if [ $st -eq 0 ] && [ ! -e enf.enf ]; then
    pass "backend exits cleanly when the front end closes during the handshake"
else
    fail "backend, front end gone during the handshake (status $st)"
fi

# Protocol 1 is gone: its handshake is refused ("\nP?~") and the backend
# exits without making enf.enf.
mkdir "$TMP/protocol1" && cd "$TMP/protocol1" || exit 1
out=$(printf '\nP1~%s' "$(fr 11~)" | with_timeout 10 "$BUILD_DIR/backend" 2>/dev/null)
if [ "$out" = "$(printf '\nP?~')" ] && [ ! -e enf.enf ]; then
    pass "backend refuses the protocol 1 handshake"
else
    fail "backend, protocol 1 handshake (got: $(printf '%s' "$out" | od -c | head -3))"
fi

# The request size limit (MAXREQUESTSIZE, 10 MiB = 10485760 bytes): a
# request of exactly that length is read (a CREATE DOCUMENT padded with
# bytes it does not read); the next one, one byte longer, ends the
# connection before its body is read, with no reply.
mkdir "$TMP/reqsize" && cd "$TMP/reqsize" || exit 1
out=$({
    printf '\nP2~10485760:11~'
    perl -e 'print "x" x (10485760 - 3)'
    printf '10485761:11~'
} | with_timeout 20 "$BUILD_DIR/backend" 2>/dev/null)
if [ "$out" = "$(printf '\nP2~%s' "$(fr 11~0.1.1.0.1.0.1~)")" ] &&
    grep -q 'request too long' backenderror; then
    pass "backend reads a request of MAXREQUESTSIZE and drops one a byte longer"
else
    fail "backend, request size limit (got: $(printf '%s' "$out" | od -c | head -3); $(cat backenderror 2>/dev/null | head -3))"
fi

# --- backend -i FILE: import a file into a new document (TODO 45) ------------
# It prints the document and the bytes imported; a FEBE session then reads
# it.  A missing file: a message and status 1.  A read-only file in a
# segment of its own (cloned where the file system can: the clone is
# writable, as segment files must be).
mkdir "$TMP/import" && cd "$TMP/import" || exit 1
printf 'hello, imported world' >f.txt
printf 'read-only' >ro.txt
chmod 444 ro.txt
out1=$("$BUILD_DIR/backend" -i f.txt 2>&1)
st1=$?
out3=$("$BUILD_DIR/backend" -o import.append_max=1 -i ro.txt 2>&1)
st3=$?
out2=$("$BUILD_DIR/backend" -i nosuch.txt 2>&1)
st2=$?
out=$(printf '\nP2~%s%s' "$(fr 35~0.1.1.0.1.0.1~1~1~)" "$(fr 5~1~v~0.1.1.0.1.0.1~1~0.1.1~1.30~)" |
    with_timeout 10 "$BUILD_DIR/backend" 2>/dev/null)
if [ $st1 -eq 0 ] && [ "$out1" = "1.1.0.1.0.1 21" ] && [ $st2 -eq 1 ] &&
    [ $st3 -eq 0 ] && [ "$out3" = "1.1.0.1.0.2 9" ] &&
    echo "$out2" | grep -q 'not found: file nosuch.txt' &&
    [ "$out" = "$(printf '\nP2~%s%s' "$(fr 35~0.1.1.0.1.0.1~)" "$(fr '5~1~t21~hello, imported world')")" ]; then
    pass "backend -i imports a file into a new document"
else
    fail "backend -i (status $st1: $out1; status $st2: $out2; status $st3: $out3; got: $(printf '%s' "$out" | od -c | head -3))"
fi

# --- one process per store: enf.enf is locked while it is open ---------------
# A backend holds the store (its input, a FIFO, kept open); a second
# process on it -- here backend -i -- is refused with a message and status
# 1 before it reads anything; once the first has quit, the store is free.
mkdir "$TMP/lock" && cd "$TMP/lock" || exit 1
printf 'x' >f.txt
mkfifo in
"$BUILD_DIR/backend" <in >out 2>/dev/null &
pid=$!
exec 3>in
printf '\nP2~%s' "$(fr 11~)" >&3
n=0
while [ ! -s out ] && [ $n -lt 100 ]; do # the reply: the store is open
    sleep 0.1
    n=$((n + 1))
done
out1=$("$BUILD_DIR/backend" -i f.txt 2>&1)
st1=$?
printf '%s' "$(fr 16~)" >&3
exec 3>&-
wait $pid
out2=$("$BUILD_DIR/backend" -i f.txt 2>&1)
st2=$?
if [ $st1 -eq 1 ] && [ "$out1" = "enf.enf is in use by another process" ] &&
    [ $st2 -eq 0 ] && [ "$out2" = "1.1.0.1.0.2 1" ]; then
    pass "a second process on a store is refused (enf.enf is locked)"
else
    fail "enf.enf lock (status $st1: $out1; status $st2: $out2)"
fi

# --- backend: configuration (xanadu.toml, -c FILE, -o KEY=VALUE) -------------
mkdir "$TMP/config" && cd "$TMP/config" || exit 1
out=$("$BUILD_DIR/backend" -o help 2>&1)
if echo "$out" | grep -q '^\[memory\]' && echo "$out" | grep -q '^crum_max = 0'; then
    pass "backend -o help lists the settings"
else
    fail "backend -o help (got: $(echo "$out" | head -3))"
fi
# Each table once (a TOML table must not be defined twice), and the output
# reads back as a settings file.
echo "$out" >help.toml
if [ "$(grep -c '^\[memory\]' help.toml)" -eq 1 ] &&
    "$BUILD_DIR/backend" -c help.toml -o help >/dev/null 2>&1; then
    pass "backend -o help prints each table once, and reads it back"
else
    fail "backend -o help: tables repeated or unreadable ($(grep -c '^\[memory\]' help.toml) [memory])"
fi
out=$("$BUILD_DIR/backend" -o memory.nosuch=1 </dev/null 2>&1); st=$?
if [ $st -eq 2 ] && echo "$out" | grep -q 'unknown setting "memory.nosuch"'; then
    pass "backend refuses an unknown -o setting"
else
    fail "backend -o memory.nosuch=1 (status $st, got: $out)"
fi
printf '[memory]\ncrum_budget = 16_384\ncrum_max = "lots"\n' >xanadu.toml
out=$("$BUILD_DIR/backend" </dev/null 2>&1); st=$?
if [ $st -eq 2 ] && echo "$out" | grep -q 'xanadu.toml:3: memory.crum_max: expected an integer'; then
    pass "backend refuses a bad xanadu.toml, naming the line"
else
    fail "backend with a bad xanadu.toml (status $st, got: $out)"
fi
rm -f xanadu.toml
out=$("$BUILD_DIR/backend" -c nosuch.toml </dev/null 2>&1); st=$?
if [ $st -eq 2 ] && echo "$out" | grep -q 'nosuch.toml'; then
    pass "backend refuses a missing -c file"
else
    fail "backend -c nosuch.toml (status $st, got: $out)"
fi
printf '# a small crum budget\n[memory]\ncrum_budget = 65_536  # bytes\n' >small.toml
out=$(printf '\nP2~%s%s' "$(fr 11~)" "$(fr 16~)" |
    with_timeout 10 "$BUILD_DIR/backend" -c small.toml -o memory.crum_max=1048576 2>&1)
if [ "$out" = "$(printf '\nP2~%s%s' "$(fr 11~0.1.1.0.1.0.1~)" "$(fr 16~)")" ]; then
    pass "backend runs with -c FILE and -o overrides"
else
    fail "backend -c small.toml -o ... (got: $(printf '%s' "$out" | od -c | head -3))"
fi

# --- backend -l: protocol transcript -----------------------------------------
mkdir "$TMP/backendlog" && cd "$TMP/backendlog" || exit 1
printf '\nP2~%s%s' "$(fr 11~)" "$(fr 16~)" |
    with_timeout 10 "$BUILD_DIR/backend" -l transcript >/dev/null 2>&1
if grep -q '^fe:' transcript 2>/dev/null && grep -q '^be:' transcript &&
   grep -q '0\.1\.1\.0\.1\.0\.1~' transcript; then
    pass "backend -l writes a protocol transcript"
else
    fail "backend -l (transcript: $(od -c transcript 2>&1 | head -3))"
fi

# --- backend: an address overflow reaches the request dispatcher ------------
# Versions of versions of 1.1.0.1.0.1 (the first document) until the next
# one would need PLACES + 1 digits.  The overflow is detected in the
# request's read phase: dorequest() answers with a failure reply, code 2
# and a message, and the backend goes on (a document is still made, then
# QUIT is answered).
mkdir "$TMP/backend3" && cd "$TMP/backend3" || exit 1
d=0.1.1.0.1.0.1
req="$(fr 11~)"
k=0
while [ $k -lt $((PLACES - 5)) ]; do req="$req$(fr "13~$d~")"; d="$d.1"; k=$((k + 1)); done
out=$(printf '\nP2~%s%s%s' "$req" "$(fr 11~)" "$(fr 16~)" |
    with_timeout 10 "$BUILD_DIR/backend" 2>/dev/null)
tail=$(printf '%s%s' "$(fr 11~0.1.1.0.1.0.2~)" "$(fr 16~)")
case ${out%"$tail"} in
    *:\?2~?*) failed=yes ;;
    *) failed=no ;;
esac
if grep -q 'request 13 failed (tumbler overflow)' backenderror 2>/dev/null &&
    [ "${out%"$tail"}" != "$out" ] && [ $failed = yes ]; then
    pass "backend answers an address overflow with code 2 and goes on"
else
    fail "backend overflow (got: ...$(printf '%s' "$out" | tail -c 40); backenderror: $(tail -2 backenderror 2>&1))"
fi

# --- backend: insert and retrieve, and a retrieve with document 0 -----------
# create (11~), open it for writing (35~ doc~2~1~), insert "hello world" at
# 1.1, retrieve 1.3 width 0.4, past the end, the whole text; then a
# retrieve whose vspec names document 0, which must fail (code 1) instead
# of aborting the backend (do2.c), and quit.
mkdir "$TMP/backend2" && cd "$TMP/backend2" || exit 1
d=0.1.1.0.1.0.1~
out=$( (printf '\nP2~'
    fr 11~; fr "35~${d}2~1~"; fr "0~${d}0.1.1~1~t11~hello world"
    fr "5~1~v~${d}1~0.1.3~1.4~"; fr "5~1~v~${d}1~0.1.20~1.3~"; fr "5~1~v~${d}1~0.1.1~1.30~"
    fr 5~1~v~0~1~0.1.1~1.13~; fr 16~) |
    with_timeout 10 "$BUILD_DIR/backend" 2>&1)
expect=$(printf '\nP2~'
    fr "11~$d"; fr "35~$d"; fr 0~; fr "5~1~t4~llo "; fr 5~0~; fr "5~1~t11~hello world"
    fr '?1~bad argument: spec set, item 1: 0, which names nothing'; fr 16~)
if [ "$out" = "$expect" ]; then
    pass "backend inserts and retrieves text, fails a retrieve from document 0"
else
    fail "backend insert/retrieve (got: $(printf '%s' "$out" | od -c | head -5))"
fi

# --- backend: the benchmark settings (stats.file, disk.unsafe_nosync) ---------
# The same session with per-request counters: a configuration line, a
# header, one line per request, and at exit a summary, the layout of the blocks written and of
# the free space, and the shape of the trees; the replies
# are unchanged.  (A checkpoint for every changing request, so that the
# requests' lines show the checkpoints' writes.)
mkdir "$TMP/backend-stats" && cd "$TMP/backend-stats" || exit 1
out=$( (printf '\nP2~'
    fr 11~; fr "35~${d}2~1~"; fr "0~${d}0.1.1~1~t11~hello world"
    fr "5~1~v~${d}1~0.1.3~1.4~"; fr "5~1~v~${d}1~0.1.20~1.3~"; fr "5~1~v~${d}1~0.1.1~1.30~"
    fr 5~1~v~0~1~0.1.1~1.13~; fr 16~) |
    with_timeout 10 "$BUILD_DIR/backend" -o stats.file=stats.tsv -o disk.unsafe_nosync=true \
        -o log.checkpoint_requests=1 2>&1)
if [ "$out" = "$expect" ] && [ "$(wc -l <stats.tsv)" -eq 13 ] &&
    head -1 stats.tsv | grep -q '^# xanadu stats: .*unsafe_nosync=1' &&
    sed -n 2p stats.tsv | grep -q '^seq	req	run_us' &&
    sed -n 5p stats.tsv | grep -q '^3	0	' &&
    sed -n 10p stats.tsv | grep -q '^8	16	' &&
    sed -n 11p stats.tsv | grep -q '^# summary requests=8 ' &&
    sed -n 12p stats.tsv | grep -q '^# layout highwater=[0-9]* .* wrun_1=[1-9]' &&
    tail -1 stats.tsv | grep -q '^# trees gran_height=[0-9]* .* poom_leaf_sons=[1-9]'; then
    pass "backend writes per-request counters to stats.file"
else
    fail "backend stats.file (got: $(printf '%s' "$out" | od -c | head -5))"
    sed 's/^/    /' stats.tsv 2>/dev/null
fi

# --- xumain: document 0, and printing a deep address -------------------------
# Retrieve (5) from document 0 must fail, not abort (xumain prints the
# code, its name and the message).  Then print a tumbler with more than 10
# leading zeros, which used to recurse forever (put.c): make the account
# 1.1.1.1.1.1.1.0.1 (38, 34), a document in it (11) with text (0), a link
# (27) from and to I-spans of that text -- their widths have 13 leading
# zeros -- and follow it (18).
mkdir "$TMP/xumain2" && cd "$TMP/xumain2" || exit 1
a=1.1.1.1.1.1.1.0.1
w=0.0.0.0.0.0.0.0.0.0.0.0.0.2
out=$(printf '11\n5\ny\nn\n0\ny\n1.1\n0.13\nn\nn\n38\n%s\n34\n%s\n11\n0\nhello\n\n%s.0.1\n1.1\n27\n%s.0.1\ny\ny\n%s.0.1.0.1.1\n%s\nn\ny\ny\n%s.0.1.0.1.3\n%s\nn\nn\n18\n%s.0.1.0.2.1\n1\n16\n' \
    $a $a $a $a $a $w $a $w $a | with_timeout 10 "$BUILD_DIR/xumain" 2>&1)
if echo "$out" | grep -q '? 1: bad argument: document 0' &&
    echo "$out" | grep -q 'span width: <-13:2\.' && echo "$out" | grep -q 'Good Bye'; then
    pass "xumain fails a retrieve from document 0 and prints a deep address"
else
    fail "xumain document 0 / deep address"
    echo "$out" | tail -20 | sed 's/^/    /'
fi

# --- backenddaemon: FEBE over TCP -------------------------------------------
# launch_daemon [manyfds]: start a backenddaemon in the current directory on
# a free port ($port, $pid), and wait until it listens ("listening on port"
# in backenderror; start-up is slow with sanitizers).  The ports count up
# from one derived from the PID; a port that is taken -- by another program,
# or by the daemon of a concurrent check (check-all runs several, with
# nearby PIDs) -- makes the daemon's bind() fail, and the next is tried.
# With manyfds the daemon inherits 40 extra open descriptors, so its socket
# and clients get descriptors above 40.
nextport=$((20000 + $$ % 20000))
launch_daemon() {
    tries=0
    while :; do
        nextport=$((nextport + 1))
        if [ $nextport -ge 40000 ]; then
            nextport=20001
        fi
        port=$nextport
        printf '[daemon]\nport = %d\n' "$port" >xanadu.toml
        : >backenderror
        if [ "${1:-}" = manyfds ]; then
            perl -e '$^F = 1000; my @keep;
                for (1 .. 40) { open(my $h, "<", "/dev/null") or die; push @keep, $h }
                exec { $ARGV[0] } @ARGV or die "exec: $!"' "$BUILD_DIR/backenddaemon" &
        else
            "$BUILD_DIR/backenddaemon" &
        fi
        pid=$!
        n=0
        while [ $n -lt 150 ]; do
            if grep -q 'listening on port' backenderror 2>/dev/null; then
                return 0
            fi
            if ! kill -0 "$pid" 2>/dev/null; then
                break
            fi
            sleep 0.1
            n=$((n + 1))
        done
        if kill -0 "$pid" 2>/dev/null; then
            return 0 # still starting after 15 s: the tests will tell
        fi
        wait "$pid" 2>/dev/null
        tries=$((tries + 1))
        if ! grep -q 'bind()' backenderror 2>/dev/null || [ $tries -ge 20 ]; then
            return 1 # it died for another reason: the tests will tell
        fi
    done
}

if command -v nc >/dev/null 2>&1; then
    mkdir "$TMP/daemon" && cd "$TMP/daemon" || exit 1
    launch_daemon
    # The handshake (any line, newlines, P2~), the login (XACCOUNT 34~ of
    # 1.1.0.1, answered 34~), create a document, quit.  Requests are paced
    # like a real front end: the daemon select()s on the raw socket but
    # reads through stdio, so requests that arrive together sit unseen in
    # the FILE buffer (see the REVIEW(c17) note in bed.c).
    # The OPEN (35~) with type 7 is invalid and must just fail (code 1).
    out=$( (printf 'x\n\nP2~'; sleep 1; fr 34~0.1.1.0.1~; sleep 1; fr 11~; sleep 1
        fr 35~0.1.1.0.1.0.1~7~1~; sleep 1; fr 16~; sleep 1) |
        with_timeout 10 nc localhost "$port" 2>&1)
    if kill -0 "$pid" 2>/dev/null; then
        alive=yes
    else
        alive=no
    fi
    kill "$pid" 2>/dev/null
    wait "$pid" 2>/dev/null
    if [ "$alive" = yes ] &&
        [ "$out" = "$(printf '\nP2~%s%s%s%s' "$(fr 34~)" "$(fr 11~0.1.1.0.1.0.1~)" "$(fr '?1~bad argument: type: 7, not 0 to 2')" "$(fr 16~)")" ]; then
        pass "backenddaemon logs a client in, creates a document, rejects a bad OPEN"
    else
        fail "backenddaemon (alive=$alive, got: $(printf '%s' "$out" | od -c | head -3))"
        sed 's/^/    /' backenderror 2>/dev/null
    fi
else
    echo "SKIP: backenddaemon (nc not found)"
fi

# --- backenddaemon robustness (FEBE over TCP, client written in perl) -------
# febe PORT STEP...: a FEBE client.  Steps: s:TEXT sends TEXT (\n is a
# newline), p:SECS pauses, r:SECS reads for up to SECS seconds (or until
# the daemon closes), c closes the connection at once.  Prints what it read.
febe() {
    perl -MIO::Socket::INET -MTime::HiRes=time -e '
        my $port = shift;
        my $s = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $port,
                                      Proto => "tcp") or exit 2;
        my $out = "";
        $SIG{PIPE} = "IGNORE"; # a write after the daemon closed fails
        for (@ARGV) {
            my ($op, $arg) = split /:/, $_, 2;
            if ($op eq "s") {
                $arg =~ s/\\n/\n/g;
                syswrite($s, $arg);
            } elsif ($op eq "p") {
                select(undef, undef, undef, $arg);
            } elsif ($op eq "r") {
                my $end = time + $arg;
                while ((my $left = $end - time) > 0) {
                    my $rin = "";
                    vec($rin, fileno($s), 1) = 1;
                    last unless select($rin, undef, undef, $left);
                    last unless sysread($s, my $buf, 4096);
                    $out .= $buf;
                }
            } elsif ($op eq "c") {
                close $s;
                last;
            }
        }
        print $out;' "$@"
}

# start_daemon NAME [manyfds]: launch_daemon in $TMP/NAME.
start_daemon() {
    mkdir "$TMP/$1" && cd "$TMP/$1" || exit 1
    launch_daemon "${2:-}"
}

# The handshake, then the login as account ACCOUNT (FEBE), as febe steps.
login() {
    printf '%s\n' 's:x\n\nP2~' 'r:1' "s:$(fr "34~$1~")" 'r:1'
}

# A normal, paced session: handshake, login, create a document, quit.
daemon_works() {
    # shellcheck disable=SC2046 # one febe step per line
    out=$(IFS='
'; febe "$port" $(login 0.1.1.0.1) "s:$(fr 11~)" 'r:2' "s:$(fr 16~)" 'r:2')
    case $out in
        "$(printf '\nP2~3:34~17:11~')"*:16~) return 0 ;;
    esac
    return 1
}

stop_daemon() {
    kill "$pid" 2>/dev/null
    wait "$pid" 2>/dev/null
}

# Clients that go away at awkward moments must be dropped without taking
# the daemon down or hanging it.
for bad in 'handshake:s:x\n' \
    "login:s:x\\n\\nP2~$(fr 34~0.1.1.0.1~ | cut -c1-6)" \
    "request:s:x\\n\\nP2~$(fr 34~0.1.1.0.1~)$(fr 11~)"; do
    what=${bad%%:*}
    start_daemon "daemon-eof-$what"
    febe "$port" "${bad#*:}" c >/dev/null
    sleep 1
    if kill -0 "$pid" 2>/dev/null && daemon_works; then
        pass "backenddaemon survives a client that closes during the $what"
    else
        fail "backenddaemon after a client closed during the $what (got: $(printf '%s' "$out" | od -c | head -3))"
        sed 's/^/    /' backenderror 2>/dev/null | tail -20
    fi
    stop_daemon
done

# A refused login -- an account that does not parse (code 1), a first
# request that is not XACCOUNT (code 5) -- is answered with a failure
# reply and the connection closed: the request after it gets no reply.
# The daemon goes on serving others.
for bad in "account:?1~:$(fr 34~x)" "request:?5~:$(fr 11~)"; do
    what=${bad%%:*}
    rest=${bad#*:}
    code=${rest%%:*}
    start_daemon "daemon-refused-$what"
    out=$(febe "$port" 's:x\n\nP2~' 'r:1' "s:${rest#*:}" 'r:2' "s:$(fr 11~)" 'r:2')
    case $out in
        "$(printf '\nP2~')"[0-9]*:"$code"*0.1.1*) ok=no ;;
        "$(printf '\nP2~')"[0-9]*:"$code"*) ok=yes ;;
        *) ok=no ;;
    esac
    if [ $ok = yes ] && kill -0 "$pid" 2>/dev/null && daemon_works; then
        pass "backenddaemon refuses a login with a bad $what and closes the connection"
    else
        fail "backenddaemon with a login with a bad $what (got: $(printf '%s' "$out" | od -c | head -3))"
        sed 's/^/    /' backenderror 2>/dev/null | tail -20
    fi
    stop_daemon
done

# Descriptors above 32 (the old fd bitmask and fdtoplayer[32] limit).
start_daemon daemon-manyfds manyfds
if kill -0 "$pid" 2>/dev/null && daemon_works; then
    pass "backenddaemon serves a client on a descriptor above 40"
else
    fail "backenddaemon with descriptors above 40 (got: $(printf '%s' "$out" | od -c | head -3))"
    sed 's/^/    /' backenderror 2>/dev/null | tail -20
fi
stop_daemon

# --- backend: the request log (TODO 4) ---------------------------------------
# Changing requests are logged and synced, not checkpointed: a backend killed
# (SIGKILL) after its replies loses nothing -- the next one replays enf.log,
# checkpoints and empties it (its header, 16 bytes, is left).  Then, with
# log.checkpoint_idle=1, a backend whose client says nothing for a while
# checkpoints by itself (the log is back to its header while it waits).
mkdir "$TMP/backend-log" && cd "$TMP/backend-log" || exit 1
d=0.1.1.0.1.0.1~
(printf '\nP2~'; fr 11~; fr "35~${d}2~1~"; fr "0~${d}0.1.1~1~t11~hello world"; sleep 3) |
    "$BUILD_DIR/backend" >killed.out 2>&1 &
bpid=$!
sleep 1.5
logged=$(wc -c <enf.log | tr -d ' ')
kill -9 "$bpid" 2>/dev/null
wait "$bpid" 2>/dev/null
out=$( (printf '\nP2~'; fr "35~${d}1~1~"; fr "5~1~v~${d}1~0.1.1~1.11~"; fr 16~) |
    with_timeout 10 "$BUILD_DIR/backend" 2>&1)
if [ "$(cat killed.out)" = "$(printf '\nP2~'; fr "11~$d"; fr "35~$d"; fr 0~)" ] &&
    [ "$logged" -gt 16 ] && [ "$(wc -c <enf.log | tr -d ' ')" -eq 16 ] &&
    [ "$out" = "$(printf '\nP2~'; fr "35~$d"; fr "5~1~t11~hello world"; fr 16~)" ]; then
    pass "backend killed after its replies: the next one replays the request log"
else
    fail "backend request log replay (log $logged bytes when killed; got: $(printf '%s' "$out" | od -c | head -3))"
    sed 's/^/    /' backenderror 2>/dev/null | tail -20
fi
(printf '\nP2~'; fr "35~${d}2~1~"; fr "0~${d}0.1.12~1~t1~!"; sleep 4) |
    "$BUILD_DIR/backend" -o log.checkpoint_idle=1 >idle.out 2>&1 &
bpid=$!
sleep 0.7
logged=$(wc -c <enf.log | tr -d ' ')
sleep 2.5
idle=$(wc -c <enf.log | tr -d ' ')
kill -9 "$bpid" 2>/dev/null
wait "$bpid" 2>/dev/null
if [ "$logged" -gt 16 ] && [ "$idle" -eq 16 ]; then
    pass "backend checkpoints the request log once idle (log.checkpoint_idle)"
else
    fail "backend idle checkpoint (log $logged bytes after the request, $idle when idle)"
    sed 's/^/    /' backenderror 2>/dev/null | tail -20
fi

# The daemon logs changing requests too, and checkpoints when its last
# client has gone (before it waits for the next): a session that creates a
# document and quits leaves enf.log at its header (16 bytes) once the
# daemon has seen it go (its select() times out every 2 s).
start_daemon daemon-log
# shellcheck disable=SC2046 # one febe step per line
(IFS='
'; febe "$port" $(login 0.1.1.0.1) "s:$(fr 11~)" 'r:1' 'p:2' "s:$(fr 16~)" 'r:1') >log.out &
fpid=$!
sleep 2.8 # (each r:1 reads for a second)
logged=$(wc -c <enf.log | tr -d ' ') # while the client is connected
wait "$fpid"
out=$(cat log.out)
sleep 3
idle=$(wc -c <enf.log | tr -d ' ')
if [ "$out" = "$(printf '\nP2~3:34~17:11~0.1.1.0.1.0.1~3:16~')" ] && [ "$logged" -gt 16 ] &&
    [ "$idle" -eq 16 ]; then
    pass "backenddaemon logs a changing request and checkpoints when its client has gone"
else
    fail "backenddaemon request log (got: $out; log $logged bytes, then $idle)"
    sed 's/^/    /' backenderror 2>/dev/null | tail -20
fi
stop_daemon

# The base address (BASE, 37) is per connection: it starts as the login
# account, and one client's BASE does not change another's.  A sets its
# base, B logs in (another account) and reports its own, then A reports.
start_daemon daemon-base
# shellcheck disable=SC2046 # one febe step per line
(IFS='
'; febe "$port" $(login 0.1.1.0.1) "s:$(fr '37~+.0.1~')" 'r:1' \
    'p:2' "s:$(fr '37~+~')" 'r:1' "s:$(fr 16~)" 'r:1') >base-a.out &
apid=$!
sleep 1.5
# shellcheck disable=SC2046 # one febe step per line
bout=$(IFS='
'; febe "$port" $(login 0.1.1.0.2) "s:$(fr '37~+~')" 'r:1' "s:$(fr 16~)" 'r:1')
wait "$apid"
aout=$(cat base-a.out)
if [ "$aout" = "$(printf '\nP2~')3:34~17:37~0.1.1.0.1.0.1~17:37~0.1.1.0.1.0.1~3:16~" ] &&
    [ "$bout" = "$(printf '\nP2~')3:34~13:37~0.1.1.0.2~3:16~" ]; then
    pass "backenddaemon keeps a base address per connection"
else
    fail "backenddaemon base address per connection (A got: $aout; B got: $bout)"
    sed 's/^/    /' backenderror 2>/dev/null | tail -20
fi
stop_daemon

if [ "$failures" -ne 0 ]; then
    echo "$failures smoke test(s) failed"
    exit 1
fi
echo "all smoke tests passed"
