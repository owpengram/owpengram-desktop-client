#!/usr/bin/env bash
#
# Packages an already-built OwpenGram binary as an .rpm for Fedora and the
# Red Hat family (RHEL / Rocky / Alma 9 and newer). Does NOT build anything -
# run build-linux.sh --docker first. Same binary and same install layout as
# package-deb-linux.sh: /usr/bin/OwpenGram, the .desktop entry, AppStream
# metainfo, the D-Bus activation service and hicolor icons.
#
# Usage:
#   OWPENGRAM_BUILD=11 ./package-rpm-linux.sh [--docker] [path-to-OwpenGram-binary]
#
# OWPENGRAM_BUILD is the release number (tag O11 -> 11, O11.1 -> 11.1), the
# same one the binary was built with; it goes into the package version.
#
# Needs rpmbuild (Fedora: `dnf install rpm-build`, Ubuntu: `apt install rpm`).
# --docker runs the packaging inside an almalinux:9 container instead, so a
# Debian/Ubuntu build machine needs nothing but Docker. EL9 is the oldest
# target, so a package built there installs on every newer Fedora too.
#
# Without a binary argument, picks the first one found among:
#   out-docker/Release, out-docker/Debug, out/Release, out/Debug
#
# Output: owpengram-desktop-<version>-1.x86_64.rpm in the repo root. Releases
# ship it as OwpenGram.rpm - the name the in-app updater downloads for an
# .rpm install (owpengram_updater.cpp, WantedAssetName).
#
# Dependencies: rpmbuild's own ELF scanner turns the binary's NEEDED entries
# into Requires (glibc >= 2.28, glib2, cairo, pango, fontconfig, freetype -
# all in Fedora and in the EL9 BaseOS/AppStream). Libraries the binary
# dlopen()s through Implib.so stubs never show up there: GTK 3 (libgdk-3) is
# listed as a hard Requires, because its stub aborts the app at start when
# it is missing (seen on a minimal Fedora 45 / Rocky 9); the display stack
# (X11, xcb, EGL/GL, Wayland, ...) and sound are Recommends - dnf installs
# them by default and every desktop has them, and the app starts without the
# rest.
#
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

USE_DOCKER=0
BIN_SRC=""
for arg in "$@"; do
    case "$arg" in
        --docker) USE_DOCKER=1 ;;
        -h|--help) sed -n '2,35p' "$0"; exit 0 ;;
        *) BIN_SRC="$arg" ;;
    esac
done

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
    echo "        Build first (scripts/build-linux.sh --docker), or pass the binary path." >&2
    exit 1
fi
BIN_SRC="$(cd "$(dirname "$BIN_SRC")" && pwd)/$(basename "$BIN_SRC")"

OWPENGRAM_BUILD="${OWPENGRAM_BUILD:-0}"
if ! [[ "$OWPENGRAM_BUILD" =~ ^[0-9]+(\.[0-9]+)?$ ]]; then
    echo "[ERROR] OWPENGRAM_BUILD must be N or N.M, got '$OWPENGRAM_BUILD'." >&2
    exit 1
fi

if [ "$USE_DOCKER" = "1" ]; then
    if ! command -v docker >/dev/null 2>&1; then
        echo "[ERROR] --docker given but docker is not installed." >&2
        exit 1
    fi
    IMAGE="${OWPENGRAM_RPM_IMAGE:-almalinux:9}"
    echo "Packaging inside $IMAGE"
    # The repo is mounted read-only; the result lands in /out and is handed
    # back to the calling user, not left owned by root.
    exec docker run --rm --platform linux/amd64 \
        -v "$ROOT:/src:ro" \
        -v "$BIN_SRC:/in/OwpenGram:ro" \
        -v "$ROOT:/out" \
        -e OWPENGRAM_BUILD="$OWPENGRAM_BUILD" \
        -e OWPENGRAM_RPM_OUT=/out \
        -e OWPENGRAM_RPM_CHOWN="$(id -u):$(id -g)" \
        -e OWPENGRAM_RPM_SHOW_DIR="$ROOT" \
        "$IMAGE" bash -c '
            set -e
            dnf -y -q install rpm-build >/dev/null
            bash /src/package-rpm-linux.sh /in/OwpenGram'
fi

if ! command -v rpmbuild >/dev/null 2>&1; then
    echo "[ERROR] rpmbuild not found. Install it (Fedora: sudo dnf install rpm-build," >&2
    echo "        Ubuntu/Debian: sudo apt install rpm), or rerun with --docker." >&2
    exit 1
fi

ART_DIR="$ROOT/Telegram/Resources/OwpenGram/art"
XDG_DIR="$ROOT/lib/xdg"
UPSTREAM_VERSION="$(awk '/^AppVersionStrSmall/{print $2}' "$ROOT/Telegram/build/version")"
# Same version string as the .deb: <upstream>+o<release>. RPM allows '+' in
# Version and compares it as a plain separator, so 7.5.2+o11.1 sorts above
# 7.5.2+o11 (one more segment) and above a plain 7.5.2 dev package, and a
# newer upstream (7.6.0+o12) wins on its first segments. Not '~': that sorts
# BELOW the bare version, so a dev 7.5.2 would count as newer than a release.
# Dev builds (OWPENGRAM_BUILD=0) get the bare upstream version.
VERSION="$UPSTREAM_VERSION"
if [ "$OWPENGRAM_BUILD" != "0" ]; then
    VERSION="$VERSION+o$OWPENGRAM_BUILD"
fi
PKG_NAME="owpengram-desktop"
OUT_DIR="${OWPENGRAM_RPM_OUT:-$ROOT}"

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
STAGE="$WORK/stage"

echo "Packaging $BIN_SRC as ${PKG_NAME}-${VERSION}-1.x86_64.rpm"

mkdir -p "$STAGE/usr/bin" \
    "$STAGE/usr/share/applications" \
    "$STAGE/usr/share/dbus-1/services" \
    "$STAGE/usr/share/metainfo"

install -m 755 "$BIN_SRC" "$STAGE/usr/bin/OwpenGram"

ICON_SIZES="16 32 48 64 128 256 512"
for size in $ICON_SIZES; do
    dir="$STAGE/usr/share/icons/hicolor/${size}x${size}/apps"
    mkdir -p "$dir"
    install -m 644 "$ART_DIR/icon${size}.png" "$dir/org.owpengram.desktop.png"
done

# Absolute Exec= (not just "OwpenGram"), as in the .deb.
sed -E "s#^(Exec|TryExec)=OwpenGram#\1=/usr/bin/OwpenGram#" \
    "$XDG_DIR/org.owpengram.desktop.desktop" \
    > "$STAGE/usr/share/applications/org.owpengram.desktop.desktop"

sed "s#@CMAKE_INSTALL_FULL_BINDIR@#/usr/bin#" \
    "$XDG_DIR/org.owpengram.desktop.service" \
    > "$STAGE/usr/share/dbus-1/services/org.owpengram.desktop.service"

# The metainfo is a CMake template; fill in the values Telegram/CMakeLists.txt
# sets (branding_*), so software centres see the real id and name.
sed -e "s#@branding_bundle_identifier@#org.owpengram.desktop#g" \
    -e "s#@branding_short_app_name@#OwpenGram#g" \
    -e "s#@branding_company_name@#OwpenGram#g" \
    "$XDG_DIR/org.owpengram.desktop.metainfo.xml" \
    > "$STAGE/usr/share/metainfo/org.owpengram.desktop.metainfo.xml"

ICON_FILES=""
for size in $ICON_SIZES; do
    ICON_FILES="$ICON_FILES
%{_datadir}/icons/hicolor/${size}x${size}/apps/org.owpengram.desktop.png"
done

cat > "$WORK/owpengram-desktop.spec" <<EOF
# The binary is already stripped and carries its own static Qt/WebRTC: no
# debuginfo subpackage, no brp-* post-processing, no /usr/lib/.build-id links.
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:           $PKG_NAME
Version:        $VERSION
Release:        1
Summary:        Open messenger for your own server, a public one or Telegram
License:        GPL-3.0-only WITH OpenSSL-exception
URL:            https://owpengram.org/
ExclusiveArch:  x86_64
# Owns the hicolor directories the icons go into.
Requires:       hicolor-icon-theme
# dlopen()ed, but the app aborts at start without it (gtk3).
Requires:       libgdk-3.so.0()(64bit)
# dlopen()ed at runtime, invisible to the ELF scanner; see the script header.
Recommends:     libX11.so.6()(64bit)
Recommends:     libX11-xcb.so.1()(64bit)
Recommends:     libxcb.so.1()(64bit)
Recommends:     libxcb-keysyms.so.1()(64bit)
Recommends:     libxcb-record.so.0()(64bit)
Recommends:     libEGL.so.1()(64bit)
Recommends:     libGLX.so.0()(64bit)
Recommends:     libOpenGL.so.0()(64bit)
Recommends:     libgbm.so.1()(64bit)
Recommends:     libdrm.so.2()(64bit)
Recommends:     libwayland-client.so.0()(64bit)
Recommends:     libwayland-cursor.so.0()(64bit)
Recommends:     libwayland-egl.so.1()(64bit)
Recommends:     libdbus-1.so.3()(64bit)
Recommends:     libasound.so.2()(64bit)
Recommends:     libpulse.so.0()(64bit)

%description
OwpenGram is an open-source, Telegram-compatible messenger. Use your own
server, a public one or your Telegram account, several accounts side by side.

Portable build: Qt and WebRTC are bundled; GTK 3 and the X11/EGL client
libraries are loaded at runtime.

%install
cp -a "$STAGE/." "%{buildroot}/"

%post
/usr/bin/update-desktop-database -q %{_datadir}/applications &>/dev/null || :
/usr/bin/touch --no-create %{_datadir}/icons/hicolor &>/dev/null || :
/usr/bin/gtk-update-icon-cache -q %{_datadir}/icons/hicolor &>/dev/null || :

%postun
/usr/bin/update-desktop-database -q %{_datadir}/applications &>/dev/null || :
if [ \$1 -eq 0 ]; then
    /usr/bin/touch --no-create %{_datadir}/icons/hicolor &>/dev/null || :
    /usr/bin/gtk-update-icon-cache -q %{_datadir}/icons/hicolor &>/dev/null || :
fi

%files
%attr(0755,root,root) %{_bindir}/OwpenGram
%{_datadir}/applications/org.owpengram.desktop.desktop
%{_datadir}/dbus-1/services/org.owpengram.desktop.service
%{_datadir}/metainfo/org.owpengram.desktop.metainfo.xml$ICON_FILES
EOF

# sed output follows the caller's umask (0002 gives 0664): 0755/0644 only.
chmod -R u+rwX,go+rX,go-w "$STAGE"

rpmbuild -bb \
    --define "_topdir $WORK/rpmbuild" \
    --define "_rpmdir $WORK/out" \
    --define "_build_name_fmt %%{NAME}-%%{VERSION}-%%{RELEASE}.%%{ARCH}.rpm" \
    --define "_buildhost owpengram-build" \
    "$WORK/owpengram-desktop.spec"

RPM_FILE="$(ls "$WORK/out/"*.rpm)"
OUT="$OUT_DIR/$(basename "$RPM_FILE")"
cp "$RPM_FILE" "$OUT"
if [ -n "${OWPENGRAM_RPM_CHOWN:-}" ]; then
    chown "$OWPENGRAM_RPM_CHOWN" "$OUT"
fi

SHOWN="$OUT"
if [ -n "${OWPENGRAM_RPM_SHOW_DIR:-}" ]; then
    SHOWN="$OWPENGRAM_RPM_SHOW_DIR/$(basename "$OUT")"
fi
echo ""
echo "Built: $SHOWN"
echo "Release asset name: OwpenGram.rpm"
echo "Install with: sudo dnf install ./$(basename "$OUT")"
