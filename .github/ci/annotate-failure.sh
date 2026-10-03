#!/bin/sh
# Turn the end of a build or test log into GitHub Actions error annotations,
# so a failure reads on the run summary without downloading the raw log.
# GitHub shows only the first few kilobytes of one annotation, so the last
# BYTES of the log are split into chunks of about 3.5 KiB, oldest first.
# Usage: annotate-failure.sh TITLE LOG [BYTES]
title=$1
log=$2
bytes=${3:-10500}
chunk=3500
[ -r "$log" ] || exit 0
tail_file=$(mktemp)
tail -c "$bytes" "$log" | tr -d '\r' >"$tail_file"
size=$(wc -c <"$tail_file" | tr -d ' ')
parts=$(( (size + chunk - 1) / chunk ))
[ "$parts" -ge 1 ] || parts=1
part=1
while [ "$part" -le "$parts" ]; do
    message=$(dd if="$tail_file" bs="$chunk" skip=$((part - 1)) count=1 2>/dev/null |
        sed -e 's/%/%25/g' | awk 'BEGIN { ORS = "%0A" } { print }')
    printf '::error title=%s (%s/%s)::%s\n' "$title" "$part" "$parts" "$message"
    part=$((part + 1))
done
rm -f "$tail_file"
