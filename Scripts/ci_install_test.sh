#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Install the built packages, print through them without a printer, uninstall.
# Only for a throwaway CI runner: it installs a root daemon and a print queue.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEST=/Library/Printers/SisterHL2030
APP="$DEST/sister-printer-app"
QUEUE=Brother_HL_2030_series
PRINTER=Brother_HL_2030
SINK_PORT=9100
OUT="$ROOT/distrib/e2e"

# GitHub shows these as annotations on the run.
annotate() { local text="${3//'%'/%25}"; echo "::$1 title=$2::${text//$'\n'/%0A}"; }
fail() { echo "FAIL: $*" >&2; annotate error "install test" "FAIL: $*"; exit 1; }
# A check that fails without stopping the run, so one run reports them all.
problems=""
problem() { echo "FAIL: $*" >&2; problems+="$*"$'\n'; }

[[ "${GITHUB_ACTIONS:-}" == true ]] || { echo "Only for a CI runner." >&2; exit 1; }
rm -rf "$OUT" && mkdir -p "$OUT"
cd "$ROOT"

SINK=""
finish() {
  local rc=$? f
  # The sink has usually exited by itself; under set -e a bare kill would
  # then turn a passing run into a failure.
  if [[ -n "$SINK" ]]; then kill "$SINK" 2>/dev/null || true; fi
  if [[ "$rc" -ne 0 ]]; then
    for f in /tmp/sisterhl2030-install.log /Library/Logs/SisterHL2030.log \
             /var/log/cups/error_log; do
      annotate error "$f" "$(sudo tail -c 3000 "$f" 2>&1 || true)"
    done
  fi
}
trap finish EXIT

wait_port() {
  local i
  for i in $(seq 1 30); do
    nc -z localhost "$1" 2>/dev/null && return 0
    sleep 1
  done
  fail "nothing listens on port $1"
}

echo "== first install, no printer connected"
# Without a printer the installer must say so and leave no dead queue behind.
# The payload is in place either way.
if sudo installer -pkg distrib/InstallSisterDrivers.pkg -target /; then
  fail "the installer reports success without a printer"
fi
grep -q 'no HL-2030 found' /tmp/sisterhl2030-install.log ||
  fail "the install log does not say why: $(cat /tmp/sisterhl2030-install.log)"
if lpstat -v "$QUEUE" 2>/dev/null; then
  fail "a print queue was created without a printer"
fi
[[ -x "$APP" ]] || fail "the package did not install $APP"
for bin in "$APP" "$DEST/sister-status"; do
  [[ "$(lipo -archs "$bin")" == arm64 ]] || fail "$bin is not arm64 only"
done

echo "== stand-in printer on a socket"
# The sink answers status queries and exits after one print job.
start_sink() {
  [[ -n "$SINK" ]] && kill "$SINK" 2>/dev/null || true
  rm -f "$OUT/job.prn"
  python3 Scripts/_socket_sink.py "$SINK_PORT" "$OUT/job.prn" >>"$OUT/sink.log" 2>&1 &
  SINK=$!
  sleep 1
}
start_sink
wait_port 8631
sudo "$APP" add -u ipp://localhost:8631/ -d "$PRINTER" -m sister-hl2030 \
  -v "socket://127.0.0.1:$SINK_PORT"

echo "== second install, printer present: must succeed"
sudo installer -pkg distrib/InstallSisterDrivers.pkg -target /
wait_port 8631
lpstat -v "$QUEUE" | grep -q 'ipp://localhost:8631/ipp/print' ||
  fail "the print queue was not created"

echo "== reachable from this Mac only"
pid="$(pgrep -f "$APP server" | head -n 1)"
[[ -n "$pid" ]] || fail "the daemon is not running"
listeners="$(sudo lsof -nP -a -p "$pid" -iTCP -sTCP:LISTEN | tail -n +2)"
echo "$listeners"
[[ -n "$listeners" ]] || fail "the daemon has no TCP listener"
if echo "$listeners" | grep -vE 'TCP (127\.0\.0\.1|\[::1\]):[0-9]+ '; then
  fail "the daemon listens beyond loopback"
fi
curl -sf -m 5 -o /dev/null http://localhost:8631/ || fail "no web page on localhost"
ip="$(ipconfig getifaddr en0 || true)"
if [[ -n "$ip" ]] && curl -s -m 5 -o /dev/null "http://$ip:8631/"; then
  fail "reachable over the network address $ip"
fi
annotate notice "listeners" "$listeners"

dns-sd -B _ipp._tcp local >"$OUT/bonjour.txt" 2>&1 &
browse=$!
sleep 8
kill "$browse" 2>/dev/null || true
cat "$OUT/bonjour.txt"
# Column 4 is the interface index; -1 is mDNSResponder's "local only".
if awk '$2 == "Add" && /Brother/ && $4 != "-1"' "$OUT/bonjour.txt" | grep .; then
  fail "the printer is announced on a network interface"
fi
annotate notice "bonjour" "$(grep Brother "$OUT/bonjour.txt" || echo 'no announcement seen')"

lpoptions -p "$QUEUE" -l | grep -q '^cupsPrintQuality.*Draft.*Normal.*High' ||
  problem "no quality choices: $(lpoptions -p "$QUEUE" -l)"

# print_job NAME PJL_LINE MIN_ROWS MAX_ROWS MAX_WIDTH [lp options...]
print_job() {
  local name="$1" pjl="$2" min="$3" max="$4" maxw="$5" rows width black i
  shift 5
  echo "== print through CUPS: $name"
  start_sink
  lp -d "$QUEUE" "$@" test_fixtures/flag.png
  for i in $(seq 1 120); do
    kill -0 "$SINK" 2>/dev/null || break
    sleep 1
  done
  [[ -s "$OUT/job.prn" ]] || fail "$name: no print data reached the printer"
  grep -a -q '@PJL ENTER LANGUAGE = PCL' "$OUT/job.prn" || fail "$name: no PJL header"
  grep -a -q "@PJL SET $pjl" "$OUT/job.prn" ||
    problem "$name: no '$pjl' in: $(grep -a '^@PJL SET' "$OUT/job.prn")"
  python3 Scripts/decode_job.py "$OUT/job.prn" "$OUT/$name.pbm" >"$OUT/decode.txt"
  rows="$(awk '/^rows/ {print $3}' "$OUT/decode.txt")"
  width="$(sed -n 's/^bytes\/line.*width \([0-9]*\) px.*/\1/p' "$OUT/decode.txt")"
  black="$(sed -n 's/^black coverage: \([0-9.]*\)%.*/\1/p' "$OUT/decode.txt")"
  (( rows >= min && rows <= max )) || problem "$name: page height $rows, expected $min..$max"
  (( width > 0 && width <= maxw )) || problem "$name: page width $width, expected <= $maxw"
  awk -v b="$black" 'BEGIN { exit !(b > 0.5) }' || problem "$name: blank page ($black%)"
  summary+="$name: ${width}x${rows}, $black% black, $pjl"$'\n'
  for i in $(seq 1 30); do
    [[ -z "$(lpstat -o "$QUEUE")" ]] && return
    sleep 1
  done
  fail "$name: the job stays in the queue"
}

# Heights are the engine's imageable area (A4 6817, Letter 6400 rows at
# 600 dpi), less a row or two of rounding.
summary=""
print_job a4-normal 'RESOLUTION = 600' 6800 6817 4800 -o media=A4
print_job a4-draft 'RESOLUTION = 300' 3400 3409 2400 -o media=A4 -o cupsPrintQuality=Draft
print_job a4-fine 'RAS1200MODE = TRUE' 13600 13634 9600 -o media=A4 -o cupsPrintQuality=High
print_job letter-normal 'PAPER = LETTER' 6384 6400 4800 -o media=Letter

# The daemon must come back with its printer, as after a reboot.
sudo launchctl kickstart -k system/com.ruinelson.sisterhl2030.printer
wait_port 8631
print_job after-restart 'PAPER = A4' 6800 6817 4800 -o media=A4
annotate notice "printed pages" "$summary"

echo "== uninstall"
sudo installer -pkg distrib/UninstallSisterDrivers.pkg -target /
[[ ! -e "$DEST" ]] || fail "$DEST is left over"
if lpstat -v "$QUEUE" 2>/dev/null; then fail "the print queue is left over"; fi
sleep 2
if nc -z localhost 8631 2>/dev/null; then fail "the daemon still runs"; fi
[[ -z "$problems" ]] || fail "$problems"
echo "ok install, print and uninstall"
