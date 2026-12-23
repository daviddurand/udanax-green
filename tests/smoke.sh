#!/bin/sh
# Smoke test: check that each program starts up and answers a few requests.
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
out=$(printf '11\n0\nhello, world\n\n0.0.1\n1.1\n14\n0.0.1\n16\n' |
    with_timeout 10 "$BUILD_DIR/xumain" 2>&1)
if echo "$out" | grep -q 'span width: 0.13' && echo "$out" | grep -q 'Good Bye'; then
    pass "xumain creates a document, inserts and retrieves text"
else
    fail "xumain"
    echo "$out" | sed 's/^/    /'
fi

# --- xumain again: re-open the enf.enf written above -------------------------
# retrieve text (5): one vspec on document 0.0.1, span 1.1 width 0.13.
out=$(printf '5\ny\nn\n0.0.1\ny\n1.1\n0.13\nn\nn\n16\n' |
    with_timeout 10 "$BUILD_DIR/xumain" 2>&1)
if echo "$out" | grep -q 'hello, world'; then
    pass "xumain re-opens enf.enf and retrieves the saved text"
else
    fail "xumain re-open"
    echo "$out" | sed 's/^/    /'
fi

# --- backend: FEBE protocol on stdin/stdout ---------------------------------
# handshake (P0~), create document (11~), quit (16~)
mkdir "$TMP/backend" && cd "$TMP/backend" || exit 1
out=$(printf '\nP0~11~16~' | with_timeout 10 "$BUILD_DIR/backend" 2>&1)
if [ "$out" = "$(printf '\nP0~11~0.1.1.0.1~16~')" ]; then
    pass "backend completes FEBE handshake and creates a document"
else
    fail "backend (got: $(printf '%s' "$out" | od -c | head -3))"
fi

# --- backenddaemon: FEBE over TCP -------------------------------------------
if command -v nc >/dev/null 2>&1; then
    mkdir "$TMP/daemon" && cd "$TMP/daemon" || exit 1
    port=$((20000 + $$ % 20000))
    echo "port = $port" >.backendrc
    "$BUILD_DIR/backenddaemon" &
    pid=$!
    # Wait until it is about to listen (start-up is slow with sanitizers).
    n=0
    while [ $n -lt 150 ] && ! grep -q 'calling bind' backenderror 2>/dev/null; do
        sleep 0.1
        n=$((n + 1))
    done
    sleep 1
    # A login whose account does not parse must be refused (disconnected)
    # without taking the daemon down.
    if (printf 'SOCKET\n34~x\n'; sleep 1) | with_timeout 5 nc localhost "$port" >/dev/null 2>&1; then
        pass "backenddaemon disconnects a client with a malformed account"
    else
        fail "backenddaemon did not disconnect a client with a malformed account"
    fi
    # login: device "SOCKET", XACCOUNT (34~) 1.1.0.1, then FEBE handshake,
    # create document, quit.  Requests are paced like a real front end: the
    # daemon select()s on the raw socket but reads through stdio, so requests
    # that arrive together sit unseen in the FILE buffer (see the
    # REVIEW(c17) note in bed.c).
    # The OPEN (35~) with type 7 is invalid and must just fail ('?').
    out=$( (printf 'SOCKET\n34~1.1.0.1~\n\nP0~'; sleep 1; printf '11~'; sleep 1
        printf '35~1.1.0.1~7~1~'; sleep 1; printf '16~'; sleep 1) |
        with_timeout 10 nc localhost "$port" 2>&1)
    if kill -0 "$pid" 2>/dev/null; then
        alive=yes
    else
        alive=no
    fi
    kill "$pid" 2>/dev/null
    wait "$pid" 2>/dev/null
    if [ "$alive" = yes ] && [ "$out" = "$(printf '\nP0~11~1.1.0.1~?16~')" ]; then
        pass "backenddaemon accepts a client, creates a document, rejects a bad OPEN"
    else
        fail "backenddaemon (alive=$alive, got: $(printf '%s' "$out" | od -c | head -3))"
        sed 's/^/    /' backenderror 2>/dev/null
    fi
else
    echo "SKIP: backenddaemon (nc not found)"
fi

if [ "$failures" -ne 0 ]; then
    echo "$failures smoke test(s) failed"
    exit 1
fi
echo "all smoke tests passed"
