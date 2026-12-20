#!/usr/bin/env bash
#
# macOS build for OwpenGram Desktop: one universal app (Apple Silicon + Intel).
#
#   1. Libraries   Telegram/build/prepare/mac.sh (Qt, WebRTC, ffmpeg, ...) into
#                  ../Libraries next to this checkout. ~30-60 min the first
#                  time; later runs only rebuild what changed.
#   2. Configure   Telegram/configure.sh -> out/Telegram.xcodeproj, with the
#                  API credentials from api_credentials.local.sh.
#   3. Compile     xcodebuild, universal (arm64 + x86_64), ad-hoc signed.
#   4. Package     (Release only) out/package/OwpenGram-macos.dmg + .zip +
#                  SHA256SUMS.txt: stripped binary, ad-hoc signature.
#
# Needs: Xcode (+ command line tools), Homebrew with
#   git automake libtool cmake wget pkg-config gnu-tar ninja nasm meson
# CMake 4 cannot configure this project (CMP0156 + -Werror=deprecated), so a
# private CMake 3.31 is put in ../cmake3 (Python venv) the first time.
#
# Usage:
#   scripts/build-mac.sh                    # Release + package
#   scripts/build-mac.sh --debug            # Debug, no package
#   scripts/build-mac.sh --skip-prepare     # libraries are known to be fine
#   scripts/build-mac.sh --no-package       # Release, no dmg/zip
#   scripts/build-mac.sh --no-monitor       # no live LAN page
#
# Env:
#   OWPENGRAM_BUILD        Release number, N or N.M as in tag ON / ON.M (default 0 = dev build)
#   OWPENGRAM_BUILD_JOBS   Parallel compile jobs (default: all cores)
#   OWPENGRAM_BUILD_MONITOR_PORT  Port of the live build page (default 8090)
#
# Not notarized: users open it with right-click -> Open the first time. The
# in-app updater is off on macOS, updates are manual.
#
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
PARENT_DIR="$(cd "$REPO_ROOT/.." && pwd)"
cd "$REPO_ROOT"

# shellcheck source=lib/build-monitor.sh
source "$SCRIPT_DIR/lib/build-monitor.sh"

step() { printf '\n\033[1;33m>> %s\033[0m\n' "$1"; }
ok()   { printf '\033[1;32m[OK]\033[0m %s\n' "$1"; }
warn() { printf '\033[1;33m[WARN]\033[0m %s\n' "$1"; }
fail() { printf '\033[1;31m[ERROR]\033[0m %s\n' "$1" >&2; exit 1; }

CONFIGURATION="Release"
RUN_PREPARE=1
PACKAGE=1
for arg in "$@"; do
    case "$arg" in
        --debug) CONFIGURATION="Debug" ;;
        --release) CONFIGURATION="Release" ;;
        --skip-prepare) RUN_PREPARE=0 ;;
        --no-package) PACKAGE=0 ;;
        --no-monitor) OWPENGRAM_BUILD_MONITOR=0 ;;
        -h|--help)
            sed -n '2,34p' "$0" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *) fail "Unknown argument: $arg (see --help)" ;;
    esac
done
[ "$CONFIGURATION" = "Debug" ] && PACKAGE=0

[ "$(uname -s)" = "Darwin" ] || fail "This script builds the macOS app; run it on a Mac."

OWPENGRAM_BUILD="${OWPENGRAM_BUILD:-0}"
if ! [[ "$OWPENGRAM_BUILD" =~ ^[0-9]+(\.[0-9]+)?$ ]]; then
    fail "OWPENGRAM_BUILD must be N or N.M (for example 10 or 10.1), got '$OWPENGRAM_BUILD'."
fi

owpg_build_log_start mac "OwpenGram · macOS build" \
    "$(scutil --get ComputerName 2>/dev/null || hostname) · branch $(git rev-parse --abbrev-ref HEAD 2>/dev/null || echo '?') · $CONFIGURATION · universal (arm64 + x86_64) · release $OWPENGRAM_BUILD"

# --- Environment -----------------------------------------------------------

step "Checking the toolchain"
# Non-login shells (ssh, cron) don't run brew's shellenv from ~/.zprofile.
for brew in /opt/homebrew/bin/brew /usr/local/bin/brew; do
    if [ -x "$brew" ]; then eval "$("$brew" shellenv)"; break; fi
done
command -v brew >/dev/null || fail "Homebrew not found. Install it from https://brew.sh first."
xcodebuild -version >/dev/null 2>&1 || fail "Xcode not found (or its license not accepted: sudo xcodebuild -license accept)."
for tool in git cmake ninja python3 pkg-config; do
    command -v "$tool" >/dev/null || fail "$tool not found: brew install git automake libtool cmake wget pkg-config gnu-tar ninja nasm meson"
done
JOBS="${OWPENGRAM_BUILD_JOBS:-$(sysctl -n hw.ncpu)}"
ok "$(xcodebuild -version | head -1), $(sw_vers -productName) $(sw_vers -productVersion), $JOBS jobs"
echo "Release number: $OWPENGRAM_BUILD $([ "$OWPENGRAM_BUILD" = "0" ] && echo '(local dev build)' || echo "(tag O$OWPENGRAM_BUILD)")"

# API credentials: never fall back to Telegram's public test pair for a
# release - that shipped-by-accident risk is why this is a hard error.
CREDS="$REPO_ROOT/api_credentials.local.sh"
if [ -f "$CREDS" ]; then
    # shellcheck source=/dev/null
    source "$CREDS"
fi
if [ -z "${TDESKTOP_API_ID:-}" ] || [ -z "${TDESKTOP_API_HASH:-}" ]; then
    if [ "$OWPENGRAM_BUILD" != "0" ]; then
        fail "api_credentials.local.sh is missing or incomplete. A release build needs OwpenGram's own API id/hash (copy api_credentials.local.sh.example and fill it in)."
    fi
    warn "api_credentials.local.sh missing - dev build with Telegram's public TEST credentials (17349). Never ship this."
    TDESKTOP_API_ID=17349
    TDESKTOP_API_HASH=344583e45741c457fe1862106095a5eb
fi
ok "API id $TDESKTOP_API_ID (hash hidden)"

# Keep the Mac awake for the whole build (until this script exits).
caffeinate -dimsu -w $$ &

# --- 1. Libraries ----------------------------------------------------------

if [ "$RUN_PREPARE" -eq 1 ]; then
    step "Building libraries (Telegram/build/prepare) into $PARENT_DIR/Libraries"
    git submodule update --init --recursive
    "$REPO_ROOT/Telegram/build/prepare/mac.sh" silent
    ok "Libraries ready"
else
    [ -d "$PARENT_DIR/Libraries" ] || fail "--skip-prepare, but $PARENT_DIR/Libraries does not exist."
    warn "Skipping libraries (--skip-prepare)"
fi

# --- 2. Configure ----------------------------------------------------------

step "Configuring OwpenGram (Xcode project)"
CMAKE_MAJOR="$(cmake --version | head -1 | sed -E 's/[^0-9]*([0-9]+).*/\1/')"
if [ "$CMAKE_MAJOR" -ge 4 ]; then
    CMAKE3_DIR="$PARENT_DIR/cmake3"
    if [ ! -x "$CMAKE3_DIR/bin/cmake" ]; then
        echo "CMake $CMAKE_MAJOR.x can't configure this project; installing CMake 3.31 into $CMAKE3_DIR"
        python3 -m venv "$CMAKE3_DIR"
        "$CMAKE3_DIR/bin/pip" install --quiet "cmake>=3.31,<4"
    fi
    export PATH="$CMAKE3_DIR/bin:$PATH"
fi
ok "$(cmake --version | head -1)"
(
    cd "$REPO_ROOT/Telegram"
    # DESKTOP_APP_DISABLE_AUTOUPDATE=OFF compiles the update machinery in,
    # as on Windows and Linux: OwpenGram's own GitHub updater needs it, and
    # Contents/Frameworks/Updater is what relaunches the app after an update.
    ./configure.sh \
        -D TDESKTOP_API_ID="$TDESKTOP_API_ID" \
        -D TDESKTOP_API_HASH="$TDESKTOP_API_HASH" \
        -D DESKTOP_APP_DISABLE_AUTOUPDATE=OFF \
        -D OWPENGRAM_BUILD="$OWPENGRAM_BUILD"
)

# --- 3. Compile ------------------------------------------------------------

step "Compiling OwpenGram ($CONFIGURATION, universal)"
# The explicit generic destination + ARCHS matter: with only -scheme, Xcode
# picks "My Mac" and silently builds arm64 alone.
(
    cd "$REPO_ROOT/out"
    xcodebuild -project Telegram.xcodeproj -scheme Telegram \
        -destination "generic/platform=macOS" \
        -configuration "$CONFIGURATION" -jobs "$JOBS" \
        ONLY_ACTIVE_ARCH=NO "ARCHS=arm64 x86_64" \
        CODE_SIGN_IDENTITY=- DEVELOPMENT_TEAM= \
        build
)
APP="$REPO_ROOT/out/$CONFIGURATION/OwpenGram.app"
[ -d "$APP" ] || fail "Build finished but $APP is missing."
BIN="$APP/Contents/MacOS/$(defaults read "$APP/Contents/Info" CFBundleExecutable)"
ARCHS="$(lipo -archs "$BIN")"
case "$ARCHS" in
    *arm64*x86_64*|*x86_64*arm64*) ok "Built $APP ($ARCHS)" ;;
    *) fail "Expected a universal binary, got: $ARCHS" ;;
esac
# Relaunches the app after a self-update (launcher_mac.mm); without it the
# update is installed but the app does not come back up.
[ -x "$APP/Contents/Frameworks/Updater" ] || fail "$APP has no Contents/Frameworks/Updater - was DESKTOP_APP_DISABLE_AUTOUPDATE left ON?"
# The test hash itself is always in the binary on purpose: mtp_instance.cpp
# (kSelfHostedApiHash) sends it to self-hosted servers. What must not happen
# is a release built WITH it as its Telegram credentials, so check the hash
# the build was given, and that this hash really made it into the binary.
TEST_API_HASH=344583e45741c457fe1862106095a5eb
if [ "$TDESKTOP_API_HASH" = "$TEST_API_HASH" ]; then
    if [ "$OWPENGRAM_BUILD" != "0" ]; then fail "Built with Telegram's TEST api_hash as its credentials - refusing to package a release."; fi
    warn "Built with Telegram's TEST api_hash (dev build)."
elif ! LC_ALL=C grep -aqF "$TDESKTOP_API_HASH" "$BIN"; then
    fail "The binary does not contain the configured api_hash - the credentials did not reach the build."
fi

if [ "$PACKAGE" -eq 0 ]; then
    ok "Done (no package). App: $APP"
    exit 0
fi

# --- 4. Package ------------------------------------------------------------

step "Packaging (dmg + zip)"
PKG_DIR="$REPO_ROOT/out/package"
STAGE="$PKG_DIR/stage"
rm -rf "$PKG_DIR"
mkdir -p "$STAGE"
ditto "$APP" "$STAGE/OwpenGram.app"
STAGED_BIN="$STAGE/OwpenGram.app/Contents/MacOS/$(basename "$BIN")"
# Xcode's Release binary keeps its symbols (~1.9 GB universal); upstream's
# build.sh strips it the same way before shipping (~0.6 GB).
strip "$STAGED_BIN"
codesign --force --deep --sign - "$STAGE/OwpenGram.app"
codesign --verify --deep --strict "$STAGE/OwpenGram.app"
ok "Stripped to $(du -sh "$STAGED_BIN" | cut -f1), ad-hoc signed"

ln -s /Applications "$STAGE/Applications"
hdiutil create -volname OwpenGram -srcfolder "$STAGE" -ov -format UDZO "$PKG_DIR/OwpenGram-macos.dmg" >/dev/null
rm "$STAGE/Applications"
ditto -c -k --keepParent "$STAGE/OwpenGram.app" "$PKG_DIR/OwpenGram-macos.zip"
( cd "$PKG_DIR" && shasum -a 256 OwpenGram-macos.dmg OwpenGram-macos.zip > SHA256SUMS.txt )
# Drop the staged copy: every extra OwpenGram.app on disk shows up as one more
# "OwpenGram" in Spotlight / the Applications launcher.
LSREGISTER=/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister
"$LSREGISTER" -u "$STAGE/OwpenGram.app" 2>/dev/null || true
rm -rf "$STAGE"

ok "Package ready in $PKG_DIR:"
ls -lh "$PKG_DIR"/OwpenGram-macos.* "$PKG_DIR/SHA256SUMS.txt"
echo ""
echo "Release assets: OwpenGram-macos.dmg (and .zip). Not notarized: first launch = right-click -> Open."
