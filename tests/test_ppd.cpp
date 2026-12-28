// SPDX-License-Identifier: GPL-2.0-or-later
//
// The PPD lists the screens and sizes by hand; kScreens in encoder/halftone.h
// is the source of truth. Fails when the two drift apart.
//
// usage: test_ppd ppd/brother-hl2030.ppd

#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <string>

#include "encoder/halftone.h"

namespace {

int failures = 0;

void expect(bool cond, const std::string& msg) {
  if (!cond) {
    std::fprintf(stderr, "FAIL: %s\n", msg.c_str());
    ++failures;
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  std::ifstream ppd(argv[1]);
  if (!ppd) {
    std::fprintf(stderr, "cannot read %s\n", argv[1]);
    return 2;
  }

  // Keyword -> its choices, and keyword -> its default. Translations
  // ("*de.print-style ...") start differently and are not picked up.
  std::map<std::string, std::set<std::string>> choices;
  std::map<std::string, std::string> defaults;
  std::string line;
  while (std::getline(ppd, line)) {
    if (line.empty() || line[0] != '*') continue;
    if (line.rfind("*Default", 0) == 0) {
      const size_t colon = line.find(':');
      if (colon == std::string::npos) continue;
      const size_t value = line.find_first_not_of(" \t", colon + 1);
      if (value != std::string::npos) {
        defaults[line.substr(8, colon - 8)] = line.substr(value);
      }
      continue;
    }
    const size_t space = line.find(' ');
    const size_t slash = line.find('/');
    if (space == std::string::npos || slash == std::string::npos ||
        slash < space) {
      continue;
    }
    choices[line.substr(1, space - 1)].insert(
        line.substr(space + 1, slash - space - 1));
  }

  std::set<std::string> styles;
  for (const sisterhl2030::ScreenCalibration* screen : sisterhl2030::kScreens) {
    styles.insert(screen->style);
    const sisterhl2030::SizeSetting* setting = screen->setting;
    if (!setting) continue;
    std::set<std::string> sizes;
    for (unsigned i = 0; i < setting->count; ++i) {
      sizes.insert(std::to_string(setting->values[i]));
    }
    expect(choices[setting->attribute] == sizes,
           std::string("sizes of ") + setting->attribute);
    expect(defaults[setting->attribute] == std::to_string(setting->calibrated),
           std::string("default of ") + setting->attribute);
  }
  expect(choices["print-style"] == styles, "the print-style choices");
  expect(defaults["print-style"] == sisterhl2030::kDefaultScreen.style,
         "the default print style");

  expect(defaults["ink-mid-point"] ==
             std::to_string(sisterhl2030::kInkMidPointDefault),
         "the default mid-grey ink");
  expect(defaults["ink-saturation-point"] ==
             std::to_string(sisterhl2030::kInkSaturationPointDefault),
         "the default black ink");
  // Every pair a person can choose has to be drawable as it stands.
  for (const std::string& mid : choices["ink-mid-point"]) {
    for (const std::string& top : choices["ink-saturation-point"]) {
      sisterhl2030::InkCurve curve;
      curve.mid_point = std::stoi(mid);
      curve.saturation_point = std::stoi(top);
      expect(sisterhl2030::ink_curve_valid(curve),
             "ink " + mid + "/" + top + " is not drawable");
    }
  }

  return failures ? 1 : 0;
}
