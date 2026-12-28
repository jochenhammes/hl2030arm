#!/usr/bin/env python3
"""Run the CUPS filter the way cupsd does, without a printer. macOS only.

macOS's own filters turn test_fixtures/flag.png into the raster that
ppd/brother-hl2030.ppd asks for; the driver's filter then encodes it, with the
queue's settings in the PPD ($PPD) and the job's options in argv[5]. Checks the
PJL envelope, the decoded page, every setting, and the status exchange over the
back channel. Exit non-zero on failure.

usage: test_filter.py RASTERTOSISTERHL2030
"""

import hashlib
import importlib.util
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FILTER = Path(sys.argv[1]).resolve()
PPD = ROOT / "ppd" / "brother-hl2030.ppd"
FIXTURE = ROOT / "test_fixtures" / "flag.png"

spec = importlib.util.spec_from_file_location(
    "decode_job", ROOT / "Scripts" / "decode_job.py")
decode_job = importlib.util.module_from_spec(spec)
spec.loader.exec_module(decode_job)

TMP = Path(tempfile.mkdtemp(prefix="sister-filter-"))
failures = []
rasters = {}


def check(ok, what):
    if not ok:
        failures.append(what)
        print("FAIL: " + what, file=sys.stderr)


def raster(options="", copies=1):
    """The CUPS raster for one job, made by the system's filters."""
    key = (options, copies)
    if key not in rasters:
        path = TMP / ("raster%d" % len(rasters))
        cmd = ["/usr/sbin/cupsfilter", "-p", str(PPD),
               "-m", "application/vnd.cups-raster", "-n", str(copies)]
        for option in options.split():
            cmd += ["-o", option]
        with open(path, "wb") as out:
            subprocess.run(cmd + [str(FIXTURE)], stdout=out,
                           stderr=subprocess.DEVNULL, check=True, timeout=120)
        rasters[key] = path
    return rasters[key]


def queue_ppd(queue):
    """The PPD as System Settings would have left it for this queue."""
    text = PPD.read_text(encoding="utf-8")
    for name, value in queue.items():
        text, n = re.subn(r"(?m)^\*Default%s: .*$" % re.escape(name),
                          "*Default%s: %s" % (name, value), text)
        if n != 1:
            raise SystemExit("no *Default%s in the PPD" % name)
    path = TMP / "queue.ppd"
    path.write_text(text, encoding="utf-8")
    return path


def command(options, source):
    return [str(FILTER), "1", "user", "title", "1", options, str(source)]


def run(options="", queue=None, raster_options=None, copies=1):
    """One job through the filter; the bytes that would reach the printer."""
    source = raster(options if raster_options is None else raster_options,
                    copies)
    done = subprocess.run(command(options, source), capture_output=True,
                          env={"PPD": str(queue_ppd(queue or {}))},
                          timeout=120)
    if done.returncode:
        raise SystemExit("filter failed (%d): %s" % (
            done.returncode, done.stderr.decode(errors="replace")))
    return done.stdout


def pjl(job, name):
    found = re.search(rb"@PJL SET %s = (\S+)" % name.encode(), job)
    return found.group(1).decode() if found else None


def page(job):
    """(rows, width in pixels, percent black) of the first page."""
    rows, bpl = decode_job.decode(job)
    black = sum(bin(int.from_bytes(row, "big")).count("1") for row in rows)
    return len(rows), bpl * 8, 100.0 * black / max(1, len(rows) * bpl * 8)


def digest(job):
    return hashlib.sha256(job).hexdigest()


def test_quality():
    # options, RESOLUTION, RAS1200MODE, ECONOMODE, rows min..max, max width
    cases = [
        ("", "600", "OFF", "ON", 6800, 6817, 4800),
        ("cupsPrintQuality=Draft", "300", "OFF", "ON", 3400, 3409, 2400),
        ("print-quality=3", "300", "OFF", "ON", 3400, 3409, 2400),
        ("cupsPrintQuality=High", "600", "TRUE", "OFF", 13600, 13634, 9600),
        ("print-quality=5", "600", "TRUE", "OFF", 13600, 13634, 9600),
    ]
    for options, res, ras, eco, low, high, widest in cases:
        label = options or "default"
        job = run(options)
        got = (pjl(job, "RESOLUTION"), pjl(job, "RAS1200MODE"),
               pjl(job, "ECONOMODE"))
        check(got == (res, ras, eco), "%s: PJL %s" % (label, got))
        rows, width, black = page(job)
        check(low <= rows <= high, "%s: %d rows" % (label, rows))
        check(0 < width <= widest, "%s: %d px wide" % (label, width))
        check(black > 0.5, "%s: blank page (%.2f%%)" % (label, black))


def test_toner_save():
    for quality, name, standard in (("Draft", "draft", "ON"),
                                    ("Normal", "normal", "ON"),
                                    ("High", "fine", "OFF")):
        options = "cupsPrintQuality=" + quality
        key = "toner-save-" + name
        other = "False" if standard == "ON" else "True"
        flipped = "OFF" if standard == "ON" else "ON"
        job = run(options, {key: other})
        check(pjl(job, "ECONOMODE") == flipped, "queue %s=%s" % (key, other))
        job = run(options + " %s=%s" % (key, standard.replace(
            "ON", "true").replace("OFF", "false")), {key: other},
            raster_options=options)
        check(pjl(job, "ECONOMODE") == standard,
              "a job's %s does not override the queue's" % key)


def test_styles_and_sizes():
    draft = "cupsPrintQuality=Draft ColorModel=Gray"

    def job(queue=None, extra=""):
        return run((draft + " " + extra).strip(), queue, raster_options=draft)

    styles = ["pencil", "newspaper", "floyd-steinberg", "bayer", "sunflower"]
    by_style = {s: digest(job({"print-style": s})) for s in styles}
    check(len(set(by_style.values())) == len(styles),
          "two styles print the same")
    check(digest(job()) == by_style["sunflower"], "the default is not Sunflower")
    check(digest(job({"print-style": "bayer"}, "print-style=newspaper"))
          == by_style["newspaper"], "a job's style does not override the queue's")

    for style, key, size in (("newspaper", "halftone-cell", 7),
                             ("floyd-steinberg", "floyd-steinberg-dot", 3),
                             ("bayer", "bayer-matrix", 2),
                             ("sunflower", "sunflower-seed", 12)):
        sized = digest(job({"print-style": style, key: size}))
        check(sized != by_style[style], "%s=%d changes nothing" % (key, size))


def test_ink():
    draft = "cupsPrintQuality=Draft ColorModel=Gray"

    def black(queue):
        return page(run(draft, queue))[2]

    standard = black({})
    check(black({"ink-mid-point": 700}) > standard, "ink mid point 70 %")
    check(black({"ink-mid-point": 300}) < standard, "ink mid point 30 %")
    # Alone it also lifts the light greys (the mid point stays put), so it is
    # only "lighter everywhere" with the mid point lowered in step.
    check(black({"ink-saturation-point": 750}) != standard,
          "ink saturation point 75 %")
    check(black({"ink-saturation-point": 750, "ink-mid-point": 350}) < standard,
          "ink 35 %/75 %")


def test_paper_media_tray():
    papers = {
        "A4": "A4", "Letter": "LETTER", "Legal": "LEGAL",
        "Executive": "EXECUTIVE", "FanFoldGermanLegal": "FOLIO", "A5": "A5",
        "A6": "A6", "ISOB5": "B5", "B5": "B5", "ISOB6": "B6",
        "Env10": "COM10", "EnvDL": "DL",
    }
    draft = "cupsPrintQuality=Draft ColorModel=Gray"
    for size, name in papers.items():
        job = run(draft + " PageSize=" + size)
        check(pjl(job, "PAPER") == name,
              "PageSize=%s: PAPER = %s" % (size, pjl(job, "PAPER")))

    media = {
        "stationery": "REGULAR", "stationery-letterhead": "REGULAR",
        "envelope": "ENVELOPES", "cardstock": "THICK", "labels": "THICK",
        "transparency": "TRANSPARENCY",
    }
    for choice, name in media.items():
        job = run(draft + " MediaType=" + choice)
        check(pjl(job, "MEDIATYPE") == name,
              "MediaType=%s: %s" % (choice, pjl(job, "MEDIATYPE")))

    check(b"\x1b&l1h1001H" in run(draft), "the tray is not the default source")
    check(b"\x1b&l2H" in run(draft + " InputSlot=manual"), "manual feed")


def test_copies():
    draft = "cupsPrintQuality=Draft ColorModel=Gray"
    check(b"\x1b&l1X" in run(draft), "one copy")
    check(b"\x1b&l3X" in run(draft, copies=3), "three copies")


def back_channel_job(reply):
    """Run a job with fd 3 as cupsd wires it; answer the status query with
    `reply`. Returns (printer bytes, filter messages)."""
    draft = "cupsPrintQuality=Draft ColorModel=Gray"
    source = raster(draft)
    read_end, write_end = os.pipe()
    messages = TMP / "messages"

    def wire():
        os.dup2(read_end, 3)

    with open(messages, "wb") as err:
        process = subprocess.Popen(
            command(draft, source), stdout=subprocess.PIPE, stderr=err,
            env={"PPD": str(PPD), "DEVICE_URI": "usb://test"},
            preexec_fn=wire, pass_fds=(3,))
        os.close(read_end)
        timer = threading.Timer(60, process.kill)
        timer.start()
        data = bytearray()
        answered = False
        while True:
            chunk = process.stdout.read1(65536)
            if not chunk:
                break
            data.extend(chunk)
            if not answered and b"INFO DRUMLIFE" in data:
                answered = True
                if reply:
                    os.write(write_end, reply)
        process.wait()
        timer.cancel()
    os.close(write_end)
    check(process.returncode == 0, "back channel: filter failed")
    return bytes(data), messages.read_text(errors="replace")


def test_status():
    reply = (b"\x1b%-12345X@PJL INFO STATUS\r\nCODE=10001\r\n"
             b'DISPLAY="READY           "\r\nONLINE=TRUE\r\n\x0c'
             b"@PJL INFO PAGECOUNT\r\nPAGECOUNT=3616\r\n\x0c"
             b"@PJL INFO DRUMLIFE\r\nDRUMLIFE=3000\r\n\x0c"
             b"@PJL ECHO SisterHL2030\r\n\x0c")
    job, messages = back_channel_job(reply)
    check("ATTR: marker-levels=100,75" in messages,
          "supply levels missing: " + messages)
    check("""ATTR: marker-names='"Black Toner (TN-2000)","Drum (DR-2000)"'"""
          in messages, "supply names")
    check("STATE: -cover-open-report" in messages, "printer state")
    check(0 <= job.find(b"INFO DRUMLIFE") < job.find(b"\x1b*b1030m"),
          "the status query does not come before the page")

    job, messages = back_channel_job(b"")
    check("ATTR:" not in messages, "supply levels from a silent printer")
    check(b"\x1b*b1030m" in job, "a silent printer stops the job")


def main():
    subprocess.run(["/usr/bin/cupstestppd", "-q", "-W", "filters", str(PPD)],
                   check=True)
    for test in (test_quality, test_toner_save, test_styles_and_sizes,
                 test_ink, test_paper_media_tray, test_copies, test_status):
        test()
    shutil.rmtree(TMP)
    if failures:
        raise SystemExit("%d failure(s)" % len(failures))
    print("ok")


if __name__ == "__main__":
    main()
