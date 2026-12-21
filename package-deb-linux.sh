#!/usr/bin/env bash
#
# Packages an already-built OwpenGram binary as a .deb for Debian/Ubuntu
# systems. Does NOT build anything - run build-linux.sh first. Does NOT
# require Debian/apt to run: dpkg-deb builds a valid archive on any Linux
# that has the `dpkg` package installed (e.g. `pacman -S dpkg` on Arch).
#
# Usage:
#   OWPENGRAM_BUILD=11 ./package-deb-linux.sh [path-to-OwpenGram-binary]
#
# OWPENGRAM_BUILD is the release number (tag O11 -> 11, O11.1 -> 11.1), the
# same one the binary was built with; it goes into the package version.
#
# Without an argument, picks the first binary found among:
#   out-docker/Release, out-docker/Debug, out/Release, out/Debug
#
# Output: owpengram-desktop_<version>_amd64.deb in the repo root.
#
# Dependency note: the binary lazy-loads Qt/WebRTC/X11/EGL/GL via
# Implib.so stub archives (dlopen at runtime), so `ldd` shows only base
# system libraries (glibc >= 2.28, glib2, cairo, pango, fontconfig,
# freetype). GTK 3 is dlopen()ed too, but its stub aborts the app at start
# when it is missing (seen on a minimal Debian/Ubuntu), so it is a Depends -
# and it pulls in every library `ldd` shows. The display stack (X11, xcb,
# EGL/GL, Wayland, ...) and sound are Recommends: apt installs them by
# default, a desktop has them anyway, and the app starts without them.
# Ubuntu 24.04+ / Debian 13 ship the t64 renames (libgtk-3-0t64, ...),
# which Provide the old names used here.
#
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if ! command -v dpkg-deb >/dev/null 2>&1; then
    echo "[ERROR] dpkg-deb not found. Install it first, e.g.:" >&2
    echo "        sudo pacman -S --needed dpkg" >&2
    exit 1
fi

BIN_SRC="${1:-}"
if [ -z "$BIN_SRC" ]; then
    for candidate in \
        "$ROOT/out-docker/Release/OwpenGram" \
        "$ROOT/out-docker/Debug/OwpenGram" \
        "$ROOT/out/Release/OwpenGram" \
        "$ROOT/out/Debug/OwpenGram"
    do
        if [ -f "$candidate" ]; then BIN_SRC="$candidate"; break; fi
    done
fi
if [ -z "$BIN_SRC" ] || [ ! -f "$BIN_SRC" ]; then
    echo "[ERROR] No built OwpenGram binary found under out-docker/ or out/." >&2
    echo "        Build first (./build-linux.sh), or pass the binary path explicitly." >&2
    exit 1
fi

ART_DIR="$ROOT/Telegram/Resources/OwpenGram/art"
XDG_DIR="$ROOT/lib/xdg"
VERSION="$(awk '/^AppVersionStrSmall/{print $2}' "$ROOT/Telegram/build/version")"
# The upstream version alone repeats across OwpenGram releases (O11 and O11.1
# can both be 7.5.2), and apt skips a package whose version did not change.
# The release number makes every release a newer package: 7.5.2+o11.1 sorts
# above 7.5.2+o11 and above the plain 7.4.1 of releases packaged before this.
OWPENGRAM_BUILD="${OWPENGRAM_BUILD:-0}"
if ! [[ "$OWPENGRAM_BUILD" =~ ^[0-9]+(\.[0-9]+)?$ ]]; then
    echo "[ERROR] OWPENGRAM_BUILD must be N or N.M, got '$OWPENGRAM_BUILD'." >&2
    exit 1
fi
if [ "$OWPENGRAM_BUILD" != "0" ]; then
    VERSION="$VERSION+o$OWPENGRAM_BUILD"
fi
PKG_NAME="owpengram-desktop"
ARCH="amd64"
DEB_DEPENDS="libc6 (>= 2.28), libgtk-3-0"
DEB_RECOMMENDS="libx11-6, libx11-xcb1, libxcb1, libxcb-keysyms1, libxcb-record0, libegl1, libopengl0, libglx0, libgbm1, libdrm2, libwayland-client0, libwayland-cursor0, libwayland-egl1, libdbus-1-3, libasound2t64 | libasound2, libpulse0"

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT

echo "Packaging $BIN_SRC as ${PKG_NAME}_${VERSION}_${ARCH}.deb"

mkdir -p "$STAGE/DEBIAN"
mkdir -p "$STAGE/usr/bin"
mkdir -p "$STAGE/usr/share/applications"
mkdir -p "$STAGE/usr/share/dbus-1/services"
mkdir -p "$STAGE/usr/share/metainfo"

install -m 755 "$BIN_SRC" "$STAGE/usr/bin/OwpenGram"

for size in 16 32 48 64 128 256 512; do
    dir="$STAGE/usr/share/icons/hicolor/${size}x${size}/apps"
    mkdir -p "$dir"
    install -m 644 "$ART_DIR/icon${size}.png" "$dir/org.owpengram.desktop.png"
done

# Absolute Exec= (not just "OwpenGram") so launching doesn't depend on PATH
# ordering ever putting something else named OwpenGram first.
sed -E "s#^(Exec|TryExec)=OwpenGram#\1=/usr/bin/OwpenGram#" \
    "$XDG_DIR/org.owpengram.desktop.desktop" \
    > "$STAGE/usr/share/applications/org.owpengram.desktop.desktop"

sed "s#@CMAKE_INSTALL_FULL_BINDIR@#/usr/bin#" \
    "$XDG_DIR/org.owpengram.desktop.service" \
    > "$STAGE/usr/share/dbus-1/services/org.owpengram.desktop.service"

# The metainfo is a CMake template; fill in the values Telegram/CMakeLists.txt
# sets (branding_*), so software centres see the real id and name.
if [ -f "$XDG_DIR/org.owpengram.desktop.metainfo.xml" ]; then
    sed -e "s#@branding_bundle_identifier@#org.owpengram.desktop#g" \
        -e "s#@branding_short_app_name@#OwpenGram#g" \
        -e "s#@branding_company_name@#OwpenGram#g" \
        "$XDG_DIR/org.owpengram.desktop.metainfo.xml" \
        > "$STAGE/usr/share/metainfo/org.owpengram.desktop.metainfo.xml"
    chmod 644 "$STAGE/usr/share/metainfo/org.owpengram.desktop.metainfo.xml"
fi

DOC_DIR="$STAGE/usr/share/doc/$PKG_NAME"
mkdir -p "$DOC_DIR"
cat > "$DOC_DIR/copyright" <<'EOF_COPYRIGHT'
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: OwpenGram Desktop
Source: https://github.com/owpengram/owpengram-desktop-client

Files: *
Copyright: Telegram Desktop authors, OwpenGram contributors
License: GPL-3 with OpenSSL exception
 Based on Telegram Desktop. The full license text, including the OpenSSL
 exception, is in LICENSE in the source repository; the GPL itself is in
 /usr/share/common-licenses/GPL-3.
EOF_COPYRIGHT

INSTALLED_SIZE="$(du -sk "$STAGE/usr" | cut -f1)"

cat > "$STAGE/DEBIAN/control" <<EOF
Package: $PKG_NAME
Version: $VERSION
Section: net
Priority: optional
Architecture: $ARCH
Depends: $DEB_DEPENDS
Recommends: $DEB_RECOMMENDS
Installed-Size: $INSTALLED_SIZE
Maintainer: OwpenGram <noreply@example.com>
Description: OwpenGram Desktop - open messenger for your own server
 Open-source, Telegram-compatible messenger. Use your own server, a public
 one or your Telegram account.
 .
 Portable build - Qt and WebRTC are bundled; GTK 3 and the X11/EGL client
 libraries are loaded at runtime.
EOF

OUT="$ROOT/${PKG_NAME}_${VERSION}_${ARCH}.deb"
# mktemp/mkdir follow the caller's umask (0002 on Ubuntu gives 0775 dirs):
# make the package tree 0755/0644, the binary stays 0755.
chmod -R u+rwX,go+rX,go-w "$STAGE"

# xz, not the zstd newer dpkg-deb defaults to: dpkg before 1.21.18 (Debian
# 10/11, Ubuntu 18.04/20.04) cannot unpack a zstd .deb.
dpkg-deb -Zxz --build --root-owner-group "$STAGE" "$OUT"

echo ""
echo "Built: $OUT"
echo "Install with: sudo apt install ./$(basename "$OUT")"
echo "(or on a non-apt system: sudo dpkg -i $(basename "$OUT"))"
