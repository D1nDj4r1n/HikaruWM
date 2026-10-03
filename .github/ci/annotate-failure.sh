#!/bin/sh
# Turn the tail of a build or test log into a GitHub Actions error annotation,
# so a failure reads on the run summary without downloading the raw log.
# Usage: annotate-failure.sh TITLE LOG [LINES]
title=$1
log=$2
lines=${3:-80}
[ -r "$log" ] || exit 0
message=$(tail -n "$lines" "$log" | tr -d '\r' | sed -e 's/%/%25/g' | awk 'BEGIN { ORS = "%0A" } { print }')
printf '::error title=%s::%s\n' "$title" "$message"
