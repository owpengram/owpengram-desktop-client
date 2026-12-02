#!/usr/bin/env bash
#
# Terminal entry point for the macOS build, like build-linux.sh: asks
# Release or Debug and the release number (unless given), then runs
# scripts/build-mac.sh - see scripts/build-mac.sh --help.
#
#   ./build-mac.sh                       # asks
#   OWPENGRAM_BUILD=10.1 ./build-mac.sh --release
#
# A live progress page runs on http://<this-mac>:8090 while it builds
# (--no-monitor to skip it).
#
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

CONFIGURATION=""
PASS=()
for arg in "$@"; do
    case "$arg" in
        --debug) CONFIGURATION="Debug" ;;
        --release) CONFIGURATION="Release" ;;
        *) PASS+=("$arg") ;;
    esac
done

if [ -z "$CONFIGURATION" ]; then
    echo "OwpenGram Desktop build (macOS)"
    echo "Repo: $ROOT"
    echo ""
    while [ -z "$CONFIGURATION" ]; do
        read -r -p "Build type: [R]elease or [D]ebug [R]: " answer
        case "$(echo "$answer" | tr '[:upper:]' '[:lower:]')" in
            ""|r|release) CONFIGURATION="Release" ;;
            d|debug) CONFIGURATION="Debug" ;;
            *) echo "  Please enter R or D." ;;
        esac
    done
fi

# OWPENGRAM_BUILD is the release number this build ships under - the N (or
# N.M) in tag ON / ON.M. Skip the prompt when it's already in the environment.
if [ -z "${OWPENGRAM_BUILD:-}" ]; then
    while :; do
        read -r -p "Release number for this build (N or N.M as in tag ON / ON.M; blank = local dev build) [0]: " answer
        answer="${answer:-0}"
        if [[ "$answer" =~ ^[0-9]+(\.[0-9]+)?$ ]]; then
            OWPENGRAM_BUILD="$answer"
            break
        fi
        echo "  Enter N or N.M (for example 10 or 10.1), or leave blank for a local dev build."
    done
fi
export OWPENGRAM_BUILD

ARGS=("--$(echo "$CONFIGURATION" | tr '[:upper:]' '[:lower:]')")
exec "$ROOT/scripts/build-mac.sh" "${ARGS[@]}" ${PASS[@]+"${PASS[@]}"}
