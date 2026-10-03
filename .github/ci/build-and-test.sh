#!/bin/sh
# Configure, compile, and test one build directory. On failure the relevant
# log tail becomes an annotation (see annotate-failure.sh).
# Usage: build-and-test.sh NAME BUILD_DIR [meson setup options...]
set -u
name=$1
dir=$2
shift 2
here=$(cd "$(dirname "$0")" && pwd)
annotate="$here/annotate-failure.sh"
logs="$dir-logs"
mkdir -p "$logs"

if ! meson setup "$dir" "$@" >"$logs/setup.log" 2>&1; then
    cat "$logs/setup.log"
    sh "$annotate" "$name: meson setup" "$logs/setup.log" 7000
    exit 1
fi
if ! meson compile -C "$dir" >"$logs/compile.log" 2>&1; then
    cat "$logs/compile.log"
    grep -E 'error|warning|FAILED' "$logs/compile.log" | head -n 120 >"$logs/compile-errors.log"
    sh "$annotate" "$name: compile" "$logs/compile-errors.log" 7000
    exit 1
fi
if ! meson test -C "$dir" --print-errorlogs >"$logs/test.log" 2>&1; then
    cat "$logs/test.log"
    grep -E '^ *[0-9]+/[0-9]+ ' "$logs/test.log" | grep -vE '[[:space:]]OK[[:space:]]' >"$logs/failed.log"
    sh "$annotate" "$name: failing tests" "$logs/failed.log" 3500
    sh "$annotate" "$name: test log tail" "$logs/test.log" 14000
    exit 1
fi
tail -n 8 "$logs/test.log"
