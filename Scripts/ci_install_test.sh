#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Install the built packages, print through them without a printer, uninstall.
# Only for a throwaway CI runner: it installs a driver and a print queue as root.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEST=/Library/Printers/SisterHL2030
FILTER="$DEST/rastertosisterhl2030"
QUEUE=Brother_HL_2030_series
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
    for f in /tmp/sisterhl2030-install.log /var/log/cups/error_log; do
      annotate error "$f" "$(sudo tail -c 3000 "$f" 2>&1 || true)"
    done
  fi
}
trap finish EXIT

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
[[ -x "$FILTER" ]] || fail "the package did not install $FILTER"
for bin in "$FILTER" "$DEST/sister-status"; do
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
# A queue with an address is what the installer finds on a reinstall.
sudo lpadmin -p "$QUEUE" -v "socket://127.0.0.1:$SINK_PORT" -E

echo "== second install, printer known: must succeed"
sudo installer -pkg distrib/InstallSisterDrivers.pkg -target /
lpstat -v "$QUEUE" | grep -q "socket://127.0.0.1:$SINK_PORT" ||
  fail "the print queue lost its printer"

echo "== no background service"
if pgrep -fl "$DEST/"; then fail "a process of the driver is running"; fi
if ls /Library/LaunchDaemons | grep -i sisterhl2030; then
  fail "a LaunchDaemon was installed"
fi
if nc -z localhost 8631 2>/dev/null; then fail "something listens on 8631"; fi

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

# What System Settings stores has to reach the filter through cupsd, and has
# to survive installing again.
sudo lpadmin -p "$QUEUE" -o toner-save-normal=False
print_job queue-setting 'ECONOMODE = OFF' 6800 6817 4800 -o media=A4
sudo installer -pkg distrib/InstallSisterDrivers.pkg -target /
print_job after-reinstall 'ECONOMODE = OFF' 6800 6817 4800 -o media=A4
annotate notice "printed pages" "$summary"

# The supply levels come over the back channel.
levels="$(lpoptions -p "$QUEUE" | tr ' ' '\n' | grep '^marker-levels=' || true)"
[[ -n "$levels" ]] || problem "no supply levels: $(lpoptions -p "$QUEUE")"
annotate notice "supplies" "$levels"

echo "== uninstall"
sudo installer -pkg distrib/UninstallSisterDrivers.pkg -target /
[[ ! -e "$DEST" ]] || fail "$DEST is left over"
if lpstat -v "$QUEUE" 2>/dev/null; then fail "the print queue is left over"; fi
[[ -z "$problems" ]] || fail "$problems"
echo "ok install, print and uninstall"
