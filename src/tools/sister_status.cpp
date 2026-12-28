// Copyright (C) 2026 Rui Nelson
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Query HL-2030 toner/drum over USB PJL. For looking at the printer by hand;
// the filter reports the supply levels to CUPS itself.
// Modified for hl2030arm, 2026-12-28: the IPP --publish mode is gone.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "status/pjl.h"
#include "status/usb_printer.h"
#include "version.h"

namespace {

// Escape `s` for use inside a JSON string. DISPLAY is copied verbatim off
// the wire, so a quote or a backslash in the printer's panel text -- or a
// stray control byte in a short read -- would otherwise emit a line no JSON
// parser accepts. Bytes at 0x20 and above pass through unchanged, which keeps
// a UTF-8 panel string UTF-8.
std::string json_escape(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (const char ch : s) {
    const unsigned char c = static_cast<unsigned char>(ch);
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (c < 0x20) {
          char esc[8];
          std::snprintf(esc, sizeof(esc), "\\u%04x", c);
          out += esc;
        } else {
          out += ch;
        }
        break;
    }
  }
  return out;
}

// Plain-text toner/drum/page-count to stdout.
void print_human(const sisterhl2030::PrinterStatus& st) {
  std::printf("PJL status: CODE=%d DISPLAY=\"%s\" ONLINE=%s\n", st.code,
              st.display.c_str(), st.online ? "TRUE" : "FALSE");
  if (st.have_pagecount) {
    std::printf("Pages (device counter): %d\n", st.pagecount);
  }
  std::printf("Black Toner (TN-2000): %s",
              sisterhl2030::toner_state_label(st.toner));
  if (st.toner_percent >= 0) {
    std::printf(" (%d%%)", st.toner_percent);
  }
  std::printf("\n");
  std::printf("Drum (DR-2000): ");
  if (st.drum_percent >= 0) {
    std::printf("%d%%", st.drum_percent);
    if (st.have_drumlife) {
      std::printf("  (%d / %d pages)", st.drumlife, sisterhl2030::kDrumRatedPages);
    }
  } else {
    std::printf("unknown");
  }
  std::printf("\n");
}

void usage() {
  std::fprintf(stderr,
               "usage: sister-status [--json]\n"
               "  (no flags)   plain text\n"
               "  --json       one JSON line\n");
}

}  // namespace

int main(int argc, char** argv) {
  enum class Mode { human, json } mode = Mode::human;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--json") {
      mode = Mode::json;
    } else if (a == "--version" || a == "version") {
      std::puts(SISTER_VERSION_FULL);
      return 0;
    } else if (a == "-h" || a == "--help") {
      usage();
      return 0;
    } else {
      usage();
      return 2;
    }
  }

  // Empty serial: the first 04f9:0027 on the bus. The retired façade picked
  // one out of a device-uri file that nothing writes any more.
  std::string raw;
  std::string err;
  if (!sisterhl2030::pjl_query_supplies(std::string(), &raw, &err)) {
    // mode == Mode::publish already returned above; only human/json reach here.
    std::fprintf(stderr, "ERROR: %s\n", err.c_str());
    return 1;
  }

  const sisterhl2030::PrinterStatus st = sisterhl2030::parse_pjl_status(raw);
  if (!st.have_status && !st.have_drumlife && !st.have_pagecount) {
    // mode == Mode::publish already returned above; only human/json reach here.
    std::fprintf(stderr, "ERROR: empty PJL response\n");
    return 1;
  }

  switch (mode) {
    case Mode::human:
      print_human(st);
      return 0;
    case Mode::json:
      std::printf(
          "{\"code\":%d,\"display\":\"%s\",\"pagecount\":%d,\"drumlife\":%d,"
          "\"toner\":\"%s\",\"toner_percent\":%d,\"drum_percent\":%d}\n",
          st.code, json_escape(st.display).c_str(), st.pagecount, st.drumlife,
          sisterhl2030::toner_state_label(st.toner), st.toner_percent,
          st.drum_percent);
      return 0;
  }
  return 0;
}
