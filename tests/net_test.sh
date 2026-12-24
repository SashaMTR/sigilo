#!/bin/sh
set -e
D=/tmp/opencode/k2net
rm -rf "$D"; mkdir -p "$D/srv" "$D/cache"
for i in 1 2 3 4 5 6; do printf 'sigilo-test %d' "$i" > "$D/srv/f$i.txt"; done
(cd "$D/srv" && python3 -m http.server 18931 --bind 127.0.0.1 >/dev/null 2>&1) &
PID=$!
trap 'kill $PID 2>/dev/null || true' EXIT
sleep 0.5
/tmp/opencode/k2nettest "$D/cache" 3600 \
  http://127.0.0.1:18931/f1.txt http://127.0.0.1:18931/f2.txt \
  http://127.0.0.1:18931/f3.txt http://127.0.0.1:18931/f4.txt \
  http://127.0.0.1:18931/f5.txt http://127.0.0.1:18931/f6.txt
