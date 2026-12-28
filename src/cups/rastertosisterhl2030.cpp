// Copyright (C) 2026 Rui Nelson
// SPDX-License-Identifier: GPL-2.0-or-later
//
// CUPS filter: application/vnd.cups-raster → Brother HL-2030 mode-1030.
//
// Modified for hl2030arm, 2026-12-28: this is the shipping driver again. It
// reads the queue's settings from the PPD, takes quality, paper, media type and
// tray from the raster header ppd/brother-hl2030.ppd produces, and reports
// toner and drum over the back channel.

#include <cups/cups.h>
#include <cups/raster.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "encoder/halftone.h"
#include "encoder/job.h"
#include "status/pjl.h"

namespace {

// CUPS sends SIGTERM when the job is cancelled. Checked between pages.
volatile sig_atomic_t interrupted = 0;

void on_sigterm(int) { interrupted = 1; }

// ASCII lowercase. A PPD's Boolean choices are "True" and "False".
std::string lower(std::string s) {
  for (char& c : s) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return s;
}

// The settings in force for this job. CUPS hands a filter only the options of
// the job itself, in argv[5]; what System Settings stores for the queue is the
// *Default... lines of the queue's PPD, whose path is in $PPD. A job's own
// value wins, as with `lp -o print-style=newspaper`.
class Settings {
 public:
  Settings(const char* job_options, const char* ppd_path) {
    num_job_ = cupsParseOptions(job_options, 0, &job_);
    FILE* ppd = ppd_path ? std::fopen(ppd_path, "r") : nullptr;
    if (!ppd) {
      std::fprintf(stderr, "WARNING: cannot read the queue's PPD; printing "
                           "with the built-in settings\n");
      return;
    }
    static const char kDefault[] = "*Default";
    char line[1024];
    while (std::fgets(line, sizeof(line), ppd)) {
      if (std::strncmp(line, kDefault, sizeof(kDefault) - 1) != 0) continue;
      const char* name = line + sizeof(kDefault) - 1;
      const char* colon = std::strchr(name, ':');
      if (!colon) continue;
      const char* value = colon + 1;
      while (*value == ' ' || *value == '\t') ++value;
      const size_t length = std::strcspn(value, " \t\r\n");
      queue_[std::string(name, colon)] = std::string(value, length);
    }
    std::fclose(ppd);
  }

  ~Settings() { cupsFreeOptions(num_job_, job_); }
  Settings(const Settings&) = delete;
  Settings& operator=(const Settings&) = delete;

  // The job's value of `key`, else the queue's, else "".
  std::string value(const char* key) const {
    if (const char* v = cupsGetOption(key, num_job_, job_)) return v;
    const auto found = queue_.find(key);
    return found == queue_.end() ? std::string() : found->second;
  }

  bool flag(const char* key, bool fallback) const {
    const std::string v = lower(value(key));
    if (v == "true" || v == "on" || v == "yes") return true;
    if (v == "false" || v == "off" || v == "no") return false;
    return fallback;
  }

  // An integer setting, or `fallback` when it is missing or not a number.
  int number(const char* key, int fallback) const {
    const std::string v = value(key);
    char* end = nullptr;
    const long parsed = std::strtol(v.c_str(), &end, 10);
    return v.empty() || *end ? fallback : static_cast<int>(parsed);
  }

 private:
  int num_job_ = 0;
  cups_option_t* job_ = nullptr;
  std::map<std::string, std::string> queue_;
};

// MediaType of ppd/brother-hl2030.ppd → PJL MEDIATYPE. Letterhead is
// ordinary-weight paper and feeds from the tray; THICK is manual-only (see
// "Paper source (PCL)" in docs/protocol.md), which is right for card and
// labels.
std::string pjl_media(const char* media_type) {
  const std::string t = media_type ? media_type : "";
  if (t == "envelope") return "ENVELOPES";
  if (t == "cardstock" || t == "labels") return "THICK";
  if (t == "transparency") return "TRANSPARENCY";
  return "REGULAR";
}

// PageSize choice of ppd/brother-hl2030.ppd → PJL PAPER. Else by size in
// points, then A4.
std::string pjl_paper(const cups_page_header2_t& h) {
  static const struct {
    const char* page_size;
    const char* paper;
  } kPapers[] = {
      {"A4", "A4"},          {"Letter", "LETTER"},
      {"Legal", "LEGAL"},    {"Executive", "EXECUTIVE"},
      {"FanFoldGermanLegal", "FOLIO"},
      {"A5", "A5"},          {"A6", "A6"},
      {"ISOB5", "B5"},       {"B5", "B5"},
      {"ISOB6", "B6"},       {"Env10", "COM10"},
      {"EnvDL", "DL"},
  };
  for (const auto& entry : kPapers) {
    if (std::strcmp(h.cupsPageSizeName, entry.page_size) == 0) {
      return entry.paper;
    }
  }
  const unsigned w = h.PageSize[0];
  const unsigned l = h.PageSize[1];
  if (w >= 600 && w <= 625 && l >= 780 && l <= 805) return "LETTER";
  return "A4";
}

// Raster HWResolution → 300 / 600 / 1200. Thresholds sit halfway between
// the advertised dpi values so a slightly-off header still classifies.
int pjl_resolution(const cups_page_header2_t& h) {
  const unsigned dpi = h.HWResolution[0];
  if (dpi >= 900) {
    return 1200;
  }
  if (dpi >= 450) {
    return 600;
  }
  return 300;
}

// Quality: draft=300 dpi, normal=600 dpi, high=HQ1200. The PPD puts the IPP
// quality (3/4/5) into cupsInteger1, which CUPS has already settled from the
// job's cupsPrintQuality or print-quality. PJL RESOLUTION must match the
// bitmap: a 300 dpi page with RESOLUTION=600 prints at half size. Whether each
// mode also sets ECONOMODE is the toner-save-* settings.
int requested_resolution(const cups_page_header2_t& h) {
  int resolution = 0;
  switch (h.cupsInteger[1]) {
    case 3:
      return 300;
    case 4:
      resolution = 600;
      break;
    case 5:
      resolution = 1200;
      break;
    default:
      return pjl_resolution(h);
  }
  return pjl_resolution(h) == 300 ? 300 : resolution;
}

// Short name for the CUPS log line: 300dpi / 600dpi / HQ1200.
const char* mode_name(int dpi) {
  if (dpi >= 900) {
    return "HQ1200";
  }
  if (dpi >= 450) {
    return "600dpi";
  }
  return "300dpi";
}

// First byte of a sample. 16-bit raster is treated as high-byte-only.
uint8_t sample8(const unsigned char* p, int bpc) {
  if (bpc >= 16) {
    return p[0];  // high byte of 16-bit big-endian-ish sample
  }
  return p[0];
}

// One CUPS pixel → toner 0..255, dispatching on cupsColorSpace.
uint8_t toner_at(const cups_page_header2_t& h, const unsigned char* pixel) {
  const int bpc = static_cast<int>(h.cupsBitsPerColor);
  const unsigned n = std::max(1u, h.cupsNumColors);

  if (h.cupsColorSpace == CUPS_CSPACE_K) {
    return sisterhl2030::device_k_to_toner(sample8(pixel, bpc));
  }
  if (h.cupsColorSpace == CUPS_CSPACE_W || h.cupsColorSpace == CUPS_CSPACE_SW ||
      h.cupsColorSpace == CUPS_CSPACE_WHITE ||
      h.cupsColorSpace == CUPS_CSPACE_GRAYE || n == 1) {
    return sisterhl2030::device_gray_to_toner(sample8(pixel, bpc));
  }

  const int bytes_pc = std::max(1, bpc / 8);
  const uint8_t r = sample8(pixel, bpc);
  const uint8_t g = n > 1 ? sample8(pixel + bytes_pc, bpc) : r;
  const uint8_t b = n > 2 ? sample8(pixel + 2 * bytes_pc, bpc) : r;
  return sisterhl2030::rgb_to_toner(r, g, b);
}

// Convert one 8/16/24-bit raster row into a toner row of cupsWidth samples.
void row_to_toner(const cups_page_header2_t& h, const unsigned char* src,
                  std::vector<uint8_t>& toner) {
  const unsigned width = h.cupsWidth;
  toner.resize(width);
  const unsigned bytes_pp = std::max(1u, h.cupsBitsPerPixel / 8);
  for (unsigned x = 0; x < width; ++x) {
    toner[x] = toner_at(h, src + x * bytes_pp);
  }
}

// Copy a 1-bit CUPS row into packed MSB-first 1=black. DeviceW/sGray is
// inverted (CUPS 1 = white).
void pack_1bit_row(const cups_page_header2_t& h, const unsigned char* src,
                   std::vector<uint8_t>& dst) {
  const unsigned width = h.cupsWidth;
  const unsigned out_bpl = (width + 7) / 8;
  dst.assign(out_bpl, 0);
  const unsigned n = std::min(h.cupsBytesPerLine, out_bpl);
  std::memcpy(dst.data(), src, n);
  // The same three white-is-one spaces the PAPPL app inverts in
  // `line_to_toner`; the two paths have to agree on what a set bit means.
  if (h.cupsColorSpace == CUPS_CSPACE_W || h.cupsColorSpace == CUPS_CSPACE_SW ||
      h.cupsColorSpace == CUPS_CSPACE_WHITE) {
    for (unsigned i = 0; i < n; ++i) {
      dst[i] = static_cast<uint8_t>(~dst[i]);
    }
  }
  // The tail of the last byte is padding, not pixels, and inverting it turned
  // white padding into up to seven black dots printed past the right edge of
  // every line. The engine's imageable widths are exactly the widths that are
  // not a multiple of 8 -- A4 is 4661 px at 600 dpi -- so this is the normal
  // case, not a corner one. Carry bits for x < width only, which is the
  // convention `pack_toner_row` packs to.
  const unsigned tail = width % 8;
  if (tail != 0 && out_bpl != 0) {
    dst[out_bpl - 1] =
        static_cast<uint8_t>(dst[out_bpl - 1] & (0xFF << (8 - tail)));
  }
}

double now_seconds() {
  timeval now;
  gettimeofday(&now, nullptr);
  return static_cast<double>(now.tv_sec) +
         static_cast<double>(now.tv_usec) / 1e6;
}

// The back channel: what the printer says, as cupsd hands it to every filter.
constexpr int kBackChannel = 3;

// One read from the back channel, waiting at most `timeout_ms`. 0 when nothing
// came, -1 when the channel is gone. Not cupsBackChannelRead: on macOS that one
// was seen to sit far past its timeout on a silent channel, which would hold
// every job for as long as the printer says nothing.
ssize_t read_back_channel(char* buffer, size_t bytes, int timeout_ms) {
  pollfd channel{kBackChannel, POLLIN, 0};
  if (poll(&channel, 1, timeout_ms) <= 0) return 0;
  const ssize_t got = read(kBackChannel, buffer, bytes);
  return got > 0 ? got : -1;
}

// Toner, drum and the engine's state, asked over PJL before the job's data:
// the printer is idle then. CUPS keeps what a job reports until the next one
// does, and System Settings shows it as the supply levels. Only under cupsd;
// outside it there is no back channel.
void report_supplies() {
  char buffer[2048];

  // Drop what an earlier exchange left behind: the HL-2030's readback lags a
  // command behind.
  const double start = now_seconds();
  while (now_seconds() - start < 0.5 &&
         read_back_channel(buffer, sizeof(buffer), 100) > 0) {
  }

  const std::string query = sisterhl2030::pjl_supply_query();
  std::fwrite(query.data(), 1, query.size(), stdout);
  std::fflush(stdout);

  std::string reply;
  const double sent = now_seconds();
  while (now_seconds() - sent < 3.0 &&
         !sisterhl2030::pjl_response_complete(reply)) {
    const ssize_t got = read_back_channel(buffer, sizeof(buffer), 250);
    if (got > 0) {
      reply.append(buffer, static_cast<size_t>(got));
    } else if (got < 0) {
      break;
    }
  }
  if (reply.empty()) {
    std::fprintf(stderr, "DEBUG: no PJL status reply\n");
    return;
  }

  const sisterhl2030::PrinterStatus st = sisterhl2030::parse_pjl_status(reply);
  // -1 is CUPS's "unknown".
  const int toner = st.toner_percent < 0 ? -1 : st.toner_percent;
  const int drum = st.drum_percent < 0 ? -1 : st.drum_percent;
  std::fprintf(stderr, "ATTR: marker-colors=#000000,none\n");
  std::fprintf(stderr, "ATTR: marker-names='\"%s\",\"%s\"'\n",
               sisterhl2030::toner_description(),
               sisterhl2030::drum_description());
  std::fprintf(stderr, "ATTR: marker-types=toner,opc\n");
  std::fprintf(stderr, "ATTR: marker-low-levels=%d,%d\n",
               sisterhl2030::kTonerLowPercent, sisterhl2030::kDrumLowPercent);
  std::fprintf(stderr, "ATTR: marker-high-levels=100,100\n");
  std::fprintf(stderr, "ATTR: marker-levels=%d,%d\n", toner, drum);

  const struct {
    bool set;
    const char* reason;
  } reasons[] = {
      {st.toner_low && !st.toner_empty, "toner-low-warning"},
      {st.toner_empty, "toner-empty-warning"},
      {st.drum_low && !st.drum_empty, "marker-supply-low-warning"},
      {st.drum_empty, "marker-supply-empty-warning"},
      {st.cover_open, "cover-open-report"},
      {st.media_jam, "media-jam-report"},
      {st.media_empty, "media-empty-report"},
      {st.media_needed, "media-needed-report"},
  };
  for (const auto& r : reasons) {
    std::fprintf(stderr, "STATE: %c%s\n", r.set ? '+' : '-', r.reason);
  }
  std::fprintf(stderr, "DEBUG: CODE=%d toner %d%%, drum %d%% (page count %d)\n",
               st.code, toner, drum, st.pagecount);
}

}  // namespace

int main(int argc, char* argv[]) {
  setbuf(stderr, nullptr);
  // Look for the back channel before anything else is opened, which could take
  // its number.
  const bool back_channel =
      std::getenv("DEVICE_URI") && fcntl(kBackChannel, F_GETFD) != -1;
  std::fprintf(stderr, "INFO: SisterHL2030 raster filter\n");

  if (argc != 6 && argc != 7) {
    std::fprintf(stderr,
                 "ERROR: rastertosisterhl2030 job-id user title copies options "
                 "[file]\n");
    return 1;
  }

  const char* job_title = argv[3];
  const char* options = argv[5];
  const char* filename = argc == 7 ? argv[6] : nullptr;

  // What System Settings stores for this queue, overridden by the job's own
  // options. Read per job, so a change applies to the very next one.
  const Settings settings(options, std::getenv("PPD"));

  const std::string style = settings.value("print-style");
  const sisterhl2030::ScreenCalibration* screen_for_job =
      sisterhl2030::screen_for_style(style.c_str());
  if (!screen_for_job) {
    if (!style.empty()) {
      std::fprintf(stderr, "WARNING: unknown print-style '%s', using '%s'\n",
                   style.c_str(), sisterhl2030::kDefaultScreen.style);
    }
    screen_for_job = &sisterhl2030::kDefaultScreen;
  }
  // The screen's size, from its own setting such as `halftone-cell`.
  const sisterhl2030::SizeSetting* setting = screen_for_job->setting;
  const sisterhl2030::ScreenCalibration screen =
      setting ? sisterhl2030::with_size(
                    *screen_for_job,
                    static_cast<unsigned>(std::max(
                        0, settings.number(
                               setting->attribute,
                               static_cast<int>(setting->calibrated)))))
              : *screen_for_job;

  const bool toner_save_draft = settings.flag("toner-save-draft", true);
  const bool toner_save_normal = settings.flag("toner-save-normal", true);
  const bool toner_save_fine = settings.flag("toner-save-fine", false);
  sisterhl2030::InkCurve ink;
  ink.mid_point = settings.number("ink-mid-point", ink.mid_point);
  ink.saturation_point =
      settings.number("ink-saturation-point", ink.saturation_point);
  if (!sisterhl2030::ink_curve_valid(ink)) {
    const sisterhl2030::InkCurve asked = ink;
    ink = sisterhl2030::drawable_ink_curve(asked);
    std::fprintf(stderr,
                 "WARNING: ink levels %d/%d (0.1 %%) are not drawable, using "
                 "%d/%d\n",
                 asked.mid_point, asked.saturation_point, ink.mid_point,
                 ink.saturation_point);
  }
  std::fprintf(stderr,
               "DEBUG: settings: style %s, size %u, toner save %d/%d/%d, ink "
               "%d/%d\n",
               screen.style, screen.size, toner_save_draft, toner_save_normal,
               toner_save_fine, ink.mid_point, ink.saturation_point);
  const std::vector<uint8_t> ink_lut = sisterhl2030::ink_curve_lut(ink);

  signal(SIGTERM, on_sigterm);
  signal(SIGPIPE, SIG_IGN);

  int fd = STDIN_FILENO;
  if (filename) {
    fd = open(filename, O_RDONLY);
    if (fd < 0) {
      std::fprintf(stderr, "ERROR: Unable to open raster file\n");
      return 1;
    }
  }

  cups_raster_t* ras = cupsRasterOpen(fd, CUPS_RASTER_READ);
  if (!ras) {
    std::fprintf(stderr, "ERROR: Cannot read CUPS raster data\n");
    return 1;
  }

  if (back_channel) {
    report_supplies();
  }

  sisterhl2030::Job job(stdout, job_title ? job_title : "SisterHL2030");
  cups_page_header2_t header;
  std::vector<uint8_t> raw_line;
  std::vector<uint8_t> packed;

  while (!interrupted && cupsRasterReadHeader2(ras, &header)) {
    if (header.cupsWidth == 0 || header.cupsHeight == 0 ||
        header.cupsBytesPerLine == 0 || header.cupsBytesPerLine > 65536) {
      std::fprintf(stderr, "ERROR: Bogus raster header\n");
      cupsRasterClose(ras);
      return 1;
    }

    sisterhl2030::PageParams params;
    params.resolution = requested_resolution(header);
    params.copies = static_cast<int>(std::max(1u, header.NumCopies));
    params.economode = params.resolution >= 900 ? toner_save_fine
                       : params.resolution >= 450 ? toner_save_normal
                                                  : toner_save_draft;
    params.papersize = pjl_paper(header);
    params.mediatype = pjl_media(header.MediaType);
    // InputSlot manual sets MediaPosition 1 in the PPD.
    if (header.MediaPosition == 1) {
      params.sourcetray = "MANUAL";
    }

    const bool already_1bit =
        header.cupsBitsPerPixel == 1 && header.cupsNumColors <= 1;
    // Same device grid and same darkness model as the PAPPL app: this filter
    // is the reference path for comparing encoder output, so it has to make
    // the same bits.
    const sisterhl2030::DeviceGrid grid =
        sisterhl2030::device_grid(params.resolution);
    const int raster_dpi = pjl_resolution(header);
    const bool resampling =
        raster_dpi != grid.dpi_x || raster_dpi != grid.dpi_y;
    std::fprintf(stderr,
                 "DEBUG: page %ux%u %ubit/%u colorspace=%u 1bit=%s "
                 "mode=%s ECONOMODE=%s\n",
                 header.cupsWidth, header.cupsHeight, header.cupsBitsPerPixel,
                 header.cupsNumColors, header.cupsColorSpace,
                 already_1bit ? "passthrough" : screen.name,
                 mode_name(params.resolution),
                 params.economode ? "ON" : "OFF");

    raw_line.resize(header.cupsBytesPerLine);

    unsigned out_w = header.cupsWidth;
    unsigned out_h = header.cupsHeight;
    std::vector<uint8_t> page_bits;

    // Every page goes through the toner buffer, 1-bit rasters included. A
    // 1-bit page that needs no resample could be packed straight across, but
    // then there is nowhere to crop it to the imageable area, and that crop is
    // not optional (see below). Going the long way costs nothing and changes
    // nothing: the row becomes toner 0/255, no resample runs, neither the
    // dither nor the re-threshold runs, and `pack_toner_row`'s >= 128 test
    // maps 255 back to 1 and 0 back to 0.
    {
      std::vector<uint8_t> toner =
          sisterhl2030::make_page_buffer(static_cast<size_t>(out_w) * out_h);
      std::vector<uint8_t> row_toner;
      long toner_sum = 0;
      for (unsigned y = 0; y < header.cupsHeight; ++y) {
        if (cupsRasterReadPixels(ras, raw_line.data(), header.cupsBytesPerLine) !=
            header.cupsBytesPerLine) {
          std::fprintf(stderr, "ERROR: short raster read\n");
          cupsRasterClose(ras);
          return 1;
        }
        if (already_1bit) {
          packed.resize((header.cupsWidth + 7) / 8);
          pack_1bit_row(header, raw_line.data(), packed);
          for (unsigned x = 0; x < header.cupsWidth; ++x) {
            const bool on =
                (packed[x / 8] & static_cast<uint8_t>(0x80 >> (x % 8))) != 0;
            toner[static_cast<size_t>(y) * header.cupsWidth + x] =
                on ? 255 : 0;
          }
        } else {
          row_to_toner(header, raw_line.data(), row_toner);
          std::memcpy(toner.data() + static_cast<size_t>(y) * header.cupsWidth,
                      row_toner.data(), header.cupsWidth);
          for (uint8_t t : row_toner) {
            toner_sum += t;
          }
        }
      }
      if (resampling) {
        sisterhl2030::resample_to_grid(toner, out_w, out_h, raster_dpi, grid);
        std::fprintf(stderr, "DEBUG: resampled to the %dx%d dpi grid, %ux%u\n",
                     grid.dpi_x, grid.dpi_y, out_w, out_h);
      }
      // Then down to what the engine can actually paint, in the same place
      // `rendpage` does it. The driver claims 0.01 mm margins so the print
      // dialog cannot scale-to-fit, and the price is that CUPS rasterises the
      // whole sheet; the surplus overruns the band decoder's line buffer and
      // comes back as blank scanlines. See crop_to_imageable in
      // encoder/halftone.h.
      {
        // The crop wants hundredths of a millimetre and the header carries
        // points. cupsPageSize is the precise one -- A4 is 595.276 pt, which
        // is the 21000 the PAPPL app passes, while rounding PageSize's whole
        // 595 pt would crop two pixels away from it.
        const double pt_w = header.cupsPageSize[0] != 0.0f
                                ? static_cast<double>(header.cupsPageSize[0])
                                : static_cast<double>(header.PageSize[0]);
        const double pt_h = header.cupsPageSize[1] != 0.0f
                                ? static_cast<double>(header.cupsPageSize[1])
                                : static_cast<double>(header.PageSize[1]);
        const int sheet_w = static_cast<int>(std::lround(pt_w * 2540.0 / 72.0));
        const int sheet_h = static_cast<int>(std::lround(pt_h * 2540.0 / 72.0));
        const unsigned sheet_pixels_w = out_w;
        const unsigned sheet_pixels_h = out_h;
        sisterhl2030::crop_to_imageable(toner, out_w, out_h, sheet_w, sheet_h,
                                        grid);
        if (out_w != sheet_pixels_w || out_h != sheet_pixels_h) {
          std::fprintf(stderr,
                       "DEBUG: cropped the %ux%u sheet to the engine's "
                       "imageable area, %ux%u (%u bytes/line, was %u)\n",
                       sheet_pixels_w, sheet_pixels_h, out_w, out_h,
                       (out_w + 7) / 8, (sheet_pixels_w + 7) / 8);
        }
      }
      if (!already_1bit || resampling) {
        if (!already_1bit) {
          const double mean =
              static_cast<double>(toner_sum) /
              (static_cast<double>(header.cupsWidth) * header.cupsHeight);
          std::fprintf(stderr, "DEBUG: mean toner before dither %.1f / 255\n",
                       mean);
          const sisterhl2030::DotTransfer dt =
              sisterhl2030::engine_transfer(screen, grid);
          const std::vector<uint8_t> transfer = sisterhl2030::compose_luts(
              ink_lut, sisterhl2030::dot_transfer_lut(dt));
          std::fprintf(stderr,
                       "DEBUG: %s dot transfer %dx%d dpi gain %.2f density "
                       "%.2f ink limit %.0f%%, 25/50/75%% ask for %u/%u/%u\n",
                       screen.name, grid.dpi_x, grid.dpi_y,
                       sisterhl2030::contrast_gain(dt), dt.density,
                       dt.max_toner * 100.0f,
                       transfer[64], transfer[128], transfer[191]);
          sisterhl2030::apply_transfer(toner.data(), toner.size(), transfer);
          sisterhl2030::dither(screen, toner.data(), out_w, out_h);
        } else {
          // 1-bit resampled onto another grid: the box average produced
          // 0..255 again, so re-threshold.
          for (uint8_t& t : toner) {
            t = t >= 128 ? 255 : 0;
          }
        }
      }
      packed.resize((out_w + 7) / 8);
      page_bits.resize(packed.size() * out_h);
      for (unsigned y = 0; y < out_h; ++y) {
        sisterhl2030::pack_toner_row(
            toner.data() + static_cast<size_t>(y) * out_w, out_w,
            packed.data());
        std::memcpy(page_bits.data() + static_cast<size_t>(y) * packed.size(),
                    packed.data(), packed.size());
      }
      // The bits are in page_bits now; the contone page is ~35 MB at 600 dpi
      // and the next page reallocates. See make_page_buffer in
      // encoder/halftone.h -- letting it fall out of scope does not return it.
      sisterhl2030::release_page_buffer(toner);
    }

    // HQ1200's bitmap is twice the 600 dpi page vertically as well, but the
    // engine only resolves 1200 across the scan, so each dithered row of the
    // 1200x600 grid goes out `repeat` times.
    const unsigned repeat =
        grid.dpi_y > 0
            ? static_cast<unsigned>(std::max(1, params.resolution / grid.dpi_y))
            : 1u;
    unsigned row = 0;
    unsigned dup = 0;
    auto next_line = [&](std::vector<uint8_t>& buf) {
      if (row >= out_h) {
        return false;
      }
      buf.assign(page_bits.data() + static_cast<size_t>(row) * packed.size(),
                 page_bits.data() + static_cast<size_t>(row + 1) * packed.size());
      if (++dup >= repeat) {
        dup = 0;
        ++row;
      }
      return true;
    };

    job.encode_page(params, static_cast<int>(out_h * repeat),
                    static_cast<int>(packed.size()), next_line,
                    []() { return interrupted != 0; });
    std::fprintf(stderr, "PAGE: %d %u\n", job.pages(), header.NumCopies);
  }

  cupsRasterClose(ras);
  if (fd != STDIN_FILENO) {
    close(fd);
  }
  if (!job.finish()) {
    std::fprintf(stderr, "ERROR: Failed to write print data\n");
    return 1;
  }
  if (job.pages() == 0) {
    std::fprintf(stderr, "ERROR: No pages in raster\n");
    return 1;
  }
  return 0;
}
