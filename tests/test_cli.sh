#!/bin/sh
set -eu

program=$1
tmpdir=$(mktemp -d)
trap 'rm -rf "$tmpdir"' EXIT HUP INT TERM

fail()
{
    echo "CLI test failed: $1" >&2
    exit 1
}

"$program" --help >"$tmpdir/help.out" 2>"$tmpdir/help.err" || fail "--help"
grep -q '^Usage:' "$tmpdir/help.out" || fail "--help did not print usage"

"$program" --version >"$tmpdir/version.out" 2>"$tmpdir/version.err" || fail "--version"
grep -q '^im1281b_home ' "$tmpdir/version.out" || fail "--version output"

if "$program" >"$tmpdir/no-args.out" 2>"$tmpdir/no-args.err"; then
    fail "no-argument invocation unexpectedly succeeded"
else
    status=$?
fi
[ "$status" -eq 2 ] || fail "no-argument exit status was $status instead of 2"

if "$program" /dev/example clear >"$tmpdir/alias.out" 2>"$tmpdir/alias.err"; then
    fail "legacy clear alias unexpectedly succeeded"
else
    status=$?
fi
[ "$status" -eq 2 ] || fail "legacy clear alias exit status"

if "$program" --voltage-low 300 /dev/example \
    >"$tmpdir/threshold.out" 2>"$tmpdir/threshold.err"; then
    fail "invalid threshold order unexpectedly succeeded"
else
    status=$?
fi
[ "$status" -eq 2 ] || fail "invalid threshold exit status"

if "$program" --data-file "$tmpdir/data" /dev/example \
    >"$tmpdir/fixed-path.out" 2>"$tmpdir/fixed-path.err"; then
    fail "runtime data path override unexpectedly succeeded"
fi
grep -q 'unknown option: --data-file' "$tmpdir/fixed-path.err" || \
    fail "fixed data path error was not diagnostic"

missing_port=/dev/im1281b-test-device-that-does-not-exist
if "$program" --clear-energy \
    --no-log --no-web --no-notify "$missing_port" \
    >"$tmpdir/clear.out" 2>"$tmpdir/clear.err"; then
    fail "clear mode with missing serial port unexpectedly succeeded"
fi
grep -q 'category=serial open' "$tmpdir/clear.err" || \
    fail "clear mode checked the web file before the serial port"

echo "CLI tests passed"
