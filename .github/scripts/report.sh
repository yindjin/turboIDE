#!/bin/bash
# report.sh <judul> <exit-code> <log>
# Tampilkan hasil langkah sebagai annotation: log Actions hanya bisa dibaca setelah
# login, annotation bisa dibaca publik lewat API. Langkah continue-on-error yang
# gagal tetap tercatat "success" di API, jadi exit code ikut ditulis di judul.
title="$1"
rc="$2"
log="$3"
body=$(tail -n 25 "$log" 2>/dev/null | cut -c1-300)
[ -n "$body" ] || body="(tidak ada output)"
# Workflow command: %, CR, dan LF harus di-escape (awk: sama di GNU & BSD).
msg=$(printf '%s\n' "$body" | awk '{ gsub(/%/, "%25"); gsub(/\r/, "%0D"); printf "%s%s", (NR > 1 ? "%0A" : ""), $0 }')
level=notice
[ "$rc" = 0 ] || level=warning
echo "::$level title=$title (exit $rc)::$msg"
