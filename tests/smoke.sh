#!/bin/sh
# Smoke test: check that each program starts up and answers a few requests,
# and their command-line options.  FEBE sessions against backend and
# backenddaemon are the protocol tests (tests/protocol/).
#
# Usage: tests/smoke.sh BUILD_DIR
#
# Each program writes enf.enf (and logs) into its current directory, so every
# test runs in a fresh temporary directory.

set -u

BUILD_DIR=${1:?usage: $0 BUILD_DIR}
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

# --- xumain: SOURCEUNIXCOMMAND (21) stores a command's output ------------------
# A new document holding the command's output, read from a pipe (its file's
# name was never set: the request read, and removed, a garbage-named file),
# then its vspan (14) and the text (5); a long command (once an overflow).
mkdir "$TMP/xumain-unix" && cd "$TMP/xumain-unix" || exit 1
long="printf 'one\\ntwo\\n' # $(printf '%0100d' 0)"
out=$(printf '21\n%s\n14\n1.1.0.1.0.1\n5\ny\nn\n1.1.0.1.0.1\ny\n1.1\n0.8\nn\nn\n16\n' "$long" |
    with_timeout 10 "$BUILD_DIR/xumain" 2>&1)
if echo "$out" | grep -q 'new document: 1.1.0.1.0.1' && echo "$out" | grep -q 'span width: 0.8' &&
    echo "$out" | grep -A2 'vstuff is:' | grep -q '^one$' && echo "$out" | grep -q 'Good Bye' &&
    [ -z "$(ls -A | grep -v '^enf\.')" ]; then
    pass "xumain stores a shell command's output as a new document (SOURCEUNIXCOMMAND)"
else
    fail "xumain SOURCEUNIXCOMMAND"
    echo "$out" | sed 's/^/    /'
fi
cd "$TMP/xumain" || exit 1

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
if [ "$out" = "$(printf '\nP2~0.1.1.0.1~%s%s' "$(fr 11~0.1.1.0.1.0.1~)" "$(fr 16~)")" ]; then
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
if [ "$out" = "$(printf '\nP2~0.1.1.0.1~%s' "$(fr 11~0.1.1.0.1.0.1~)")" ] &&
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
    [ "$out" = "$(printf '\nP2~0.1.1.0.1~%s%s' "$(fr 35~0.1.1.0.1.0.1~)" "$(fr '5~1~t21~hello, imported world')")" ]; then
    pass "backend -i imports a file into a new document"
else
    fail "backend -i (status $st1: $out1; status $st2: $out2; status $st3: $out3; got: $(printf '%s' "$out" | od -c | head -3))"
fi

# --- store.node: the node a store is made with (TODO 65) ---------------------
# A store made with store.node=1.7 imports under 1.7.0.1 and keeps its node
# when opened with no store.node (backend -i in the default account); the
# same store.node again is accepted, another is refused (status 1, nothing
# done), and a store.node that is not a node is a configuration error
# (status 2).
mkdir "$TMP/node" && cd "$TMP/node" || exit 1
printf 'node text' >f.txt
out1=$("$BUILD_DIR/backend" -o store.node=1.7 -i f.txt 2>&1)
st1=$?
out2=$("$BUILD_DIR/backend" -i f.txt 2>&1)
st2=$?
out3=$("$BUILD_DIR/backend" -o store.node=1.7 -i f.txt 2>&1)
st3=$?
out4=$("$BUILD_DIR/backend" -o store.node=1.8 -i f.txt 2>&1)
st4=$?
out5=$("$BUILD_DIR/backend" -o store.node=1.0.1 -i f.txt 2>&1)
st5=$?
if [ $st1 -eq 0 ] && [ "$out1" = "1.7.0.1.0.1 9" ] && [ $st2 -eq 0 ] && [ "$out2" = "1.7.0.1.0.2 9" ] &&
    [ $st3 -eq 0 ] && [ "$out3" = "1.7.0.1.0.3 9" ] && [ $st4 -eq 1 ] &&
    echo "$out4" | grep -q "store.node is 1.8, but this store's node is 1.7" &&
    [ $st5 -eq 2 ] && echo "$out5" | grep -q 'store.node ("1.0.1") is not a node address'; then
    pass "store.node: a store keeps the node it was made with, another is refused"
else
    fail "store.node ($st1: $out1; $st2: $out2; $st3: $out3; $st4: $out4; $st5: $out5)"
fi

# --- backend -b DEST [-p PREV], -V DIR: back up a store and verify the copy (TODO 48) --
# A store with a document of 40 bytes (a file of its own: a sealed segment, 16-byte
# segments), backed up; a second document, backed up with the first as PREV: the
# sealed segment files it has are linked (two links); both copies verify and a backend started in the second reads
# the text back.  A backup of a store in use, into an existing directory, and
# of a directory that is no backup are refused (status 1).
mkdir "$TMP/backup" && cd "$TMP/backup" || exit 1
printf 'abcdefghijklmnopqrstuvwxyz0123456789ABCD' >f1.txt
printf 'EFGHIJKLMNOPQRSTUVWX' >f2.txt
"$BUILD_DIR/backend" -o test.segment_shift=4 -i f1.txt >/dev/null 2>&1
out1=$("$BUILD_DIR/backend" -b b1 2>&1)
st1=$?
"$BUILD_DIR/backend" -o test.segment_shift=4 -i f2.txt >/dev/null 2>&1
out2=$("$BUILD_DIR/backend" -b b2 -p b1 2>&1)
st2=$?
v1=$("$BUILD_DIR/backend" -V b1 2>&1)
sv1=$?
v2=$("$BUILD_DIR/backend" -V b2 2>&1)
sv2=$?
out3=$("$BUILD_DIR/backend" -b b2 2>&1)
st3=$?
out4=$("$BUILD_DIR/backend" -V nosuch 2>&1)
st4=$?
links=$(ls -l b2/enf.seg | awk 'NR > 1 && $2 == 2' | wc -l | tr -d ' ')
out=$(cd b2 && printf '\nP2~%s%s' "$(fr 35~0.1.1.0.1.0.2~1~1~)" "$(fr 5~1~v~0.1.1.0.1.0.2~1~0.1.1~1.20~)" |
    with_timeout 10 "$BUILD_DIR/backend" 2>/dev/null)
if [ $st1 -eq 0 ] && [ $st2 -eq 0 ] && echo "$out1" | grep -q 'backup b1 done:' &&
    echo "$out2" | grep -q 'backup b2 done:.* [1-9][0-9]* linked' && [ "$links" -ge 1 ] &&
    [ $sv1 -eq 0 ] && echo "$v1" | grep -q '^backup b1: OK: ' &&
    [ $sv2 -eq 0 ] && echo "$v2" | grep -q '^backup b2: OK: ' &&
    [ $st3 -eq 1 ] && echo "$out3" | grep -q 'exists' &&
    [ $st4 -eq 1 ] && echo "$out4" | grep -q '^backup nosuch: BAD: ' &&
    [ "$out" = "$(printf '\nP2~0.1.1.0.1~%s%s' "$(fr 35~0.1.1.0.1.0.2~)" "$(fr '5~1~t20~EFGHIJKLMNOPQRSTUVWX')")" ]; then
    pass "backend -b makes a backup, -p links the previous one's sealed segments, -V verifies it"
else
    fail "backend -b/-V (b1 $st1: $out1; b2 $st2: $out2; V1 $sv1: $v1; V2 $sv2: $v2; again $st3: $out3; V nosuch $st4: $out4; links $links; got: $(printf '%s' "$out" | od -c | head -3))"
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
if [ "$out" = "$(printf '\nP2~0.1.1.0.1~%s%s' "$(fr 11~0.1.1.0.1.0.1~)" "$(fr 16~)")" ]; then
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

# --- backend: the benchmark settings (stats.file, disk.unsafe_nosync) ---------
# A session -- create (11~), open it for writing (35~ doc~2~1~), insert
# "hello world" at 1.1, three retrieves, a retrieve whose vspec names
# document 0 (code 1), quit -- with per-request counters: a configuration
# line, a header, one line per request, and at exit a summary, the layout
# of the blocks written and of the free space, the shape of the trees, the
# sizes of the tumblers held and the work of each request type;
# the replies are unchanged.  (A checkpoint for every changing request, so
# that the requests' lines show the checkpoints' writes.)  The FEBE
# sessions themselves are tested in tests/protocol/.
mkdir "$TMP/backend-stats" && cd "$TMP/backend-stats" || exit 1
d=0.1.1.0.1.0.1~
expect=$(printf '\nP2~0.1.1.0.1~'
    fr "11~$d"; fr "35~$d"; fr 0~; fr "5~1~t4~llo "; fr 5~0~; fr "5~1~t11~hello world"
    fr '?1~bad argument: spec set, item 1: 0, which names nothing'; fr 16~)
out=$( (printf '\nP2~'
    fr 11~; fr "35~${d}2~1~"; fr "0~${d}0.1.1~1~t11~hello world"
    fr "5~1~v~${d}1~0.1.3~1.4~"; fr "5~1~v~${d}1~0.1.20~1.3~"; fr "5~1~v~${d}1~0.1.1~1.30~"
    fr 5~1~v~0~1~0.1.1~1.13~; fr 16~) |
    with_timeout 10 "$BUILD_DIR/backend" -o stats.file=stats.tsv -o disk.unsafe_nosync=true \
        -o log.checkpoint_requests=1 2>&1)
if [ "$out" = "$expect" ] && [ "$(grep -vc '^# work ' stats.tsv)" -eq 15 ] &&
    head -1 stats.tsv | grep -q '^# xanadu stats: .*unsafe_nosync=1' &&
    sed -n 2p stats.tsv | grep -q '^seq	req	run_us' &&
    sed -n 5p stats.tsv | grep -q '^3	0	' &&
    sed -n 10p stats.tsv | grep -q '^8	16	' &&
    sed -n 11p stats.tsv | grep -q '^# summary requests=8 ' &&
    sed -n 12p stats.tsv | grep -q '^# layout highwater=[0-9]* .* wrun_1=[1-9]' &&
    sed -n 13p stats.tsv | grep -q '^# trees gran_height=[0-9]* .* poom_leaf_sons=[1-9]' &&
    sed -n 14p stats.tsv | grep -q '^# tumblers places=[0-9]* digits=[1-9][0-9]* .* poom\.bottom\.wid0\.1=[1-9]' &&
    sed -n 15p stats.tsv | grep -q '^# nodebytes payload=[1-9][0-9]* .* poom\.bottom\.sons=[1-9][0-9]* poom\.bottom\.bytes=[1-9]' &&
    grep -q '^# work req=0 requests=1 where=[1-9][0-9]* .* wispstep=[1-9]' stats.tsv; then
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
    echo "$out" | grep -q 'span width: <-13:2>' && echo "$out" | grep -q 'Good Bye'; then
    pass "xumain fails a retrieve from document 0 and prints a deep address"
else
    fail "xumain document 0 / deep address"
    echo "$out" | tail -20 | sed 's/^/    /'
fi

if [ "$failures" -ne 0 ]; then
    echo "$failures smoke test(s) failed"
    exit 1
fi
echo "all smoke tests passed"
