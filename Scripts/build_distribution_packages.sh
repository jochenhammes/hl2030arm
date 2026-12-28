#!/bin/bash
# Modified for hl2030arm, 2026-12-28: arm64 only; a CUPS filter and a PPD instead
# of the printer application.
#
# Build the three .pkg installers in distrib/:
#   InstallSisterDrivers.pkg    - the arm64 driver
#   UninstallSisterDrivers.pkg  - removes it
#   UninstallBrotherDrivers.pkg - removes the official Intel Brother package
#
# The binaries are built in distrib/build-arm64 with the Xcode Command Line
# Tools alone, against the CUPS that macOS ships.
#
# Signed with a Developer ID when signing identities are configured through
# SISTER_INSTALLER_IDENTITY and SISTER_APP_IDENTITY (or Scripts/signing.local.sh,
# and SISTER_NOTARY_PROFILE for notarization); ad-hoc signed with a warning
# otherwise.
set -euo pipefail

c_red=$'\033[31m'
c_bold=$'\033[1m'
c_reset=$'\033[0m'
if [[ ! -t 1 ]]; then
  c_red=""; c_bold=""; c_reset=""
fi

warn_unsigned() {
  echo "${c_red}${c_bold}WARNING: building UNSIGNED packages.${c_reset}" >&2
  echo "${c_red}$*${c_reset}" >&2
  echo "${c_red}Gatekeeper will refuse a double-click install. Right-click the${c_reset}" >&2
  echo "${c_red}.pkg in Finder, choose Open, then Open again; if that is refused,${c_reset}" >&2
  echo "${c_red}open it once more via System Settings > Privacy & Security > Open Anyway.${c_reset}" >&2
}

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
DISTRIB="$ROOT/distrib"
VERSION="$(sed -n 's/^project(sisterhl2030 VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"

SIGNING_LOCAL="$SCRIPT_DIR/signing.local.sh"
if [ -f "$SIGNING_LOCAL" ]; then
  # shellcheck source=/dev/null
  . "$SIGNING_LOCAL"
fi

# Pinned to the SHA-1 fingerprint, not the display name: the certificate
# ended up in both the login and System keychains (Keychain Access's default
# import target differs from where `security import` put the matching
# private key), so a name lookup matches twice and pkgbuild's --sign
# resolution becomes ambiguous. The fingerprint is unambiguous either way.
#
# Any identity left unset means an unsigned build, not an error: the script
# warns (in red) and builds everything unsigned instead. An identity that IS
# set but is not found in the keychain is still a hard error, since that
# means a misconfigured signing.local.sh rather than a deliberate choice.
SIGN_ID="${SISTER_INSTALLER_IDENTITY:-}"
if [ -n "$SIGN_ID" ] && ! security find-identity -v 2>/dev/null | grep -q "$SIGN_ID"; then
  echo "No \"$SIGN_ID\" identity in the keychain. Import your Developer ID" >&2
  echo "Installer certificate first." >&2
  exit 1
fi

# "Developer ID Application" (not "Installer") signs the binaries *inside*
# the payload. Notarization rejects binaries that are only ad-hoc signed
# (which is all _privileged-update-filter.sh does post-install, to survive
# Tahoe's OS_REASON_CODESIGNING kill) — it wants a Developer ID signature
# with the hardened runtime and a secure timestamp.
APP_SIGN_ID="${SISTER_APP_IDENTITY:-}"
if [ -n "$APP_SIGN_ID" ] && ! security find-identity -v -p codesigning 2>/dev/null | grep -q "$APP_SIGN_ID"; then
  echo "No \"$APP_SIGN_ID\" identity in the keychain. Import your Developer ID" >&2
  echo "Application certificate first." >&2
  exit 1
fi

# Notarization credential profile, created once with:
#   xcrun notarytool store-credentials <profile> \
#       --apple-id "you@example.com" --team-id TEAMID --password app-specific-pw
NOTARY_PROFILE="${SISTER_NOTARY_PROFILE:-}"

SIGNED=0
if [ -n "$SIGN_ID" ] && [ -n "$APP_SIGN_ID" ]; then
  SIGNED=1
fi

NOTARIZE=0
if [ "$SIGNED" = 1 ]; then
  if [ -z "$NOTARY_PROFILE" ]; then
    echo "SISTER_NOTARY_PROFILE is not set: packages will be signed but NOT notarized." >&2
    echo "Gatekeeper on other Macs will still ask for a Right-click > Open on first install." >&2
    echo "Run 'xcrun notarytool store-credentials <profile>' and set it in" >&2
    echo "Scripts/signing.local.sh to notarize." >&2
  elif ! xcrun notarytool history --keychain-profile "$NOTARY_PROFILE" >/dev/null 2>&1; then
    echo "No \"$NOTARY_PROFILE\" notarytool credential profile in the keychain." >&2
    echo "Run 'xcrun notarytool store-credentials $NOTARY_PROFILE' first." >&2
    exit 1
  else
    NOTARIZE=1
  fi
fi

if [ "$SIGNED" = 0 ]; then
  missing=""
  [ -z "$SIGN_ID" ] && missing="${missing} SISTER_INSTALLER_IDENTITY"
  [ -z "$APP_SIGN_ID" ] && missing="${missing} SISTER_APP_IDENTITY"
  warn_unsigned "Missing:${missing}."
  if [ -n "$NOTARY_PROFILE" ]; then
    echo "Skipping notarization: only signed packages can be notarized." >&2
  fi
fi

# Wrapper commands that add --sign only in a signed build. (Plain functions
# rather than an arg array: macOS ships bash 3.2, where expanding an empty
# array under `set -u` aborts the script.)
pkgbuild_signed() {
  if [ "$SIGNED" = 1 ]; then
    pkgbuild --sign "$SIGN_ID" "$@"
  else
    pkgbuild "$@"
  fi
}

productbuild_signed() {
  if [ "$SIGNED" = 1 ]; then
    productbuild --sign "$SIGN_ID" "$@"
  else
    productbuild "$@"
  fi
}

sign_binary() {
  local bin="$1"
  if [ "$SIGNED" = 1 ]; then
    codesign --force --options runtime --timestamp \
      --sign "$APP_SIGN_ID" "$bin"
  else
    # Same ad-hoc signature the privileged install scripts apply, so the
    # unsigned payload at least runs on the build Mac (Tahoe kills a wholly
    # unsigned binary under /Library/Printers). It carries no identity and
    # Gatekeeper still treats the package as unsigned.
    codesign --force --sign - "$bin"
  fi
}

notarize_and_staple() {
  local pkg="$1"
  if [ "$NOTARIZE" = 0 ]; then
    return 0
  fi
  echo "Submitting $(basename "$pkg") for notarization (this can take a few minutes)…"
  xcrun notarytool submit "$pkg" --keychain-profile "$NOTARY_PROFILE" --wait
  echo "Stapling notarization ticket to $(basename "$pkg")…"
  xcrun stapler staple "$pkg"
}

# Nothing in the payload may load a library from outside the OS.
assert_system_only() {
  local bin="$1" strays
  strays="$(otool -L "$bin" | tail -n +2 |
            grep -vE '^[[:space:]]+(/usr/lib/|/System/Library/)' || true)"
  if [ -n "$strays" ]; then
    echo "$(basename "$bin") links libraries the user's Mac will not have:" >&2
    echo "$strays" >&2
    exit 1
  fi
}

if [ "$(uname -m)" != arm64 ]; then
  echo "This driver is built on an Apple Silicon Mac only." >&2
  exit 1
fi

MIN="${SISTER_MACOS_MIN:-11.0}"
BUILD="$DISTRIB/build-arm64"
mkdir -p "$BUILD/generated"

sha="$(git -C "$ROOT" rev-parse --short=12 HEAD 2>/dev/null || echo unknown)"
[ -z "$(git -C "$ROOT" status --porcelain 2>/dev/null)" ] || sha="$sha-dirty"
cat > "$BUILD/generated/version.h" <<VERSION_H
#define SISTER_VERSION "$VERSION"
#define SISTER_VERSION_FULL "$VERSION+$sha"
VERSION_H

# compile OUTPUT SOURCE... [linker flags]
compile() {
  local out="$1"; shift
  xcrun clang++ -std=c++17 -Os -arch arm64 -mmacosx-version-min="$MIN" \
    -fno-exceptions -fno-rtti -Wall -Wextra -Werror=unguarded-availability-new \
    -I"$ROOT/src" -I"$BUILD/generated" "$@" -o "$out" -Wl,-dead_strip -Wl,-x
  assert_system_only "$out"
}

PAYLOAD="$DISTRIB/root-install/Library/Printers/SisterHL2030"
PPD_DEST="$DISTRIB/root-install/Library/Printers/PPDs/Contents/Resources"
rm -rf "$DISTRIB/root-install"
mkdir -p "$PAYLOAD" "$PPD_DEST"

echo "Building rastertosisterhl2030 and sister-status ($VERSION; arm64)…"
compile "$PAYLOAD/rastertosisterhl2030" \
  "$ROOT/src/cups/rastertosisterhl2030.cpp" \
  "$ROOT"/src/encoder/*.cc "$ROOT/src/status/pjl.cc" -lcups -lcupsimage
compile "$PAYLOAD/sister-status" \
  "$ROOT/src/tools/sister_status.cpp" "$ROOT/src/status/usb_printer.cc" \
  "$ROOT/src/status/pjl.cc" -framework IOKit -framework CoreFoundation

cp "$ROOT/ppd/brother-hl2030.ppd" "$PPD_DEST/brother-hl2030-hl2030arm.ppd"
chmod 755 "$PAYLOAD/rastertosisterhl2030" "$PAYLOAD/sister-status"
chmod 644 "$PPD_DEST/brother-hl2030-hl2030arm.ppd"

if [ "$SIGNED" = 1 ]; then
  echo "Signing the binaries for notarization…"
else
  echo "Ad-hoc signing the binaries (unsigned build)…"
fi
sign_binary "$PAYLOAD/rastertosisterhl2030"
sign_binary "$PAYLOAD/sister-status"

# The queue's icon, which the PPD names, from the one tracked source image.
icon_tmp="$(mktemp -d)"
trap 'rm -rf "$icon_tmp"' EXIT
iconset="$icon_tmp/sister.iconset"
mkdir -p "$iconset"
for size in 16 32 128 256 512; do
  sips -z "$size" "$size" "$ROOT/docs/sister.png" \
    --out "$iconset/icon_${size}x${size}.png" >/dev/null
  sips -z "$((size * 2))" "$((size * 2))" "$ROOT/docs/sister.png" \
    --out "$iconset/icon_${size}x${size}@2x.png" >/dev/null
done
iconutil -c icns -o "$PAYLOAD/.sister.icns" "$iconset"
chmod 644 "$PAYLOAD/.sister.icns"
rm -rf "$icon_tmp"
trap - EXIT

echo "Building the install component ($VERSION)…"
pkgbuild_signed \
  --root "$DISTRIB/root-install" \
  --identifier com.ruinelson.sisterhl2030.pkg.install \
  --version "$VERSION" \
  --install-location / \
  --scripts "$DISTRIB/scripts-install" \
  "$DISTRIB/component-install.pkg"

# Wraps the component in a distribution package so Installer.app shows a
# welcome pane first (uninstall Brother's drivers, connect the printer). The
# pane text is localized via .lproj folders.
echo "Building InstallSisterDrivers.pkg ($VERSION)…"
dist_xml="$(cat "$ROOT/distrib/distribution-install.xml.in")"
dist_xml="${dist_xml//@VERSION@/$VERSION}"
dist_xml="${dist_xml//@TITLE@/Sister HL-2030}"
printf '%s\n' "$dist_xml" > "$DISTRIB/distribution-install.xml"
productbuild_signed \
  --distribution "$DISTRIB/distribution-install.xml" \
  --package-path "$DISTRIB" \
  --resources "$ROOT/distrib/resources-install" \
  "$DISTRIB/InstallSisterDrivers.pkg"
notarize_and_staple "$DISTRIB/InstallSisterDrivers.pkg"

# Retired with print-style: earlier releases built one installer per style.
# Leaving them in distrib/ would let a stale one ride along to a release.
rm -f "$DISTRIB/InstallSisterDrivers.NewspaperStyle.pkg" \
      "$DISTRIB/InstallSisterDrivers.PencilStyle.pkg"

echo "Building UninstallSisterDrivers.pkg ($VERSION)…"
pkgbuild_signed \
  --nopayload \
  --identifier com.ruinelson.sisterhl2030.pkg.uninstall-sister \
  --version "$VERSION" \
  --scripts "$DISTRIB/scripts-uninstall-sister" \
  "$DISTRIB/UninstallSisterDrivers.pkg"
notarize_and_staple "$DISTRIB/UninstallSisterDrivers.pkg"

echo "Building UninstallBrotherDrivers.pkg ($VERSION)…"
pkgbuild_signed \
  --nopayload \
  --identifier com.ruinelson.sisterhl2030.pkg.uninstall-brother \
  --version "$VERSION" \
  --scripts "$DISTRIB/scripts-uninstall-brother" \
  "$DISTRIB/UninstallBrotherDrivers.pkg"
notarize_and_staple "$DISTRIB/UninstallBrotherDrivers.pkg"

echo
if [ "$SIGNED" = 1 ] && [ "$NOTARIZE" = 1 ]; then
  echo "Verifying signatures and notarization…"
  for pkg in InstallSisterDrivers UninstallSisterDrivers UninstallBrotherDrivers; do
    echo "--- $pkg.pkg ---"
    pkgutil --check-signature "$DISTRIB/$pkg.pkg"
    spctl --assess --type install -vv "$DISTRIB/$pkg.pkg"
  done
elif [ "$SIGNED" = 1 ]; then
  echo "Verifying signatures (signed but NOT notarized: spctl assessment is skipped,"
  echo "it only passes with a stapled notarization ticket)…"
  for pkg in InstallSisterDrivers UninstallSisterDrivers UninstallBrotherDrivers; do
    echo "--- $pkg.pkg ---"
    pkgutil --check-signature "$DISTRIB/$pkg.pkg"
  done
else
  echo "Verifying package structure (unsigned build: no signature to assess)…"
  for pkg in InstallSisterDrivers UninstallSisterDrivers UninstallBrotherDrivers; do
    echo "--- $pkg.pkg ---"
    pkgutil --check-signature "$DISTRIB/$pkg.pkg" || true
  done
  echo
  warn_unsigned "The packages above install, but only via the Gatekeeper bypass."
fi
