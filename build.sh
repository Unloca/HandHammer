#!/usr/bin/env bash
# Copyright 2026 Ji Ang
# SPDX-License-Identifier: Apache-2.0
# Build script: configure and build HandHammer (Qt6 + libclang, CMake/Ninja).

set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$HERE"

BUILD_DIR="$HERE/build"
BUILD_TYPE="Release"
JOBS="$(nproc 2>/dev/null || echo 4)"
TARGET="handhammer"
DO_CLEAN=0
DO_FRESH=0
DO_RUN=0

usage() {
    cat <<'EOF'
Usage: ./build.sh [options]

  -c, --clean      remove all build output directories (build, build-*) and exit
  -f, --fresh      remove the build directory and configure from scratch
  -d, --debug      Debug build (Release by default)
  -j N             number of parallel jobs (default: CPU cores)
  -t TARGET        build only the given target (default: handhammer)
  -r, --run        start the program after a successful build
  -h, --help       show this help
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        -c|--clean) DO_CLEAN=1 ;;
        -f|--fresh) DO_FRESH=1 ;;
        -d|--debug) BUILD_TYPE="Debug" ;;
        -j) shift; JOBS="${1:?-j needs a number}" ;;
        -t) shift; TARGET="${1:?-t needs a target name}" ;;
        -r|--run)   DO_RUN=1 ;;
        -h|--help)  usage; exit 0 ;;
        *) echo "Unknown option: $1" >&2; usage >&2; exit 2 ;;
    esac
    shift
done

# On some distributions /usr/bin/lrelease is only a qtchooser shim and the real
# binary is missing, which makes the Qt6 .qm generation fail. Pick a Qt6 bin
# directory whose lrelease actually works and prepend it to PATH.
setup_qt_tools() {
    if command -v lrelease >/dev/null 2>&1 && lrelease -version >/dev/null 2>&1; then
        return 0
    fi
    local candidates=(
        "${QT_BIN:-}"
        /usr/lib/qt6/bin
        /usr/lib/x86_64-linux-gnu/qt6/bin
        /usr/lib/qt6/libexec
    )
    local dir
    for dir in "${candidates[@]}"; do
        [ -n "$dir" ] || continue
        [ -x "$dir/lrelease" ] || continue
        if "$dir/lrelease" -version >/dev/null 2>&1; then
            export PATH="$dir:$PATH"
            echo "== Using Qt tools from: $dir =="
            return 0
        fi
    done
    echo "Note: no usable lrelease found; using the pre-generated translations/*.qm in the repository"
}

if [ "$DO_CLEAN" -eq 1 ]; then
    shopt -s nullglob
    clean_dirs=(build build-*)
    shopt -u nullglob
    cleaned=0
    for dir in "${clean_dirs[@]}"; do
        [ -d "$HERE/$dir" ] || continue
        echo "== Removing build output: $HERE/$dir =="
        rm -rf "${HERE:?}/$dir"
        cleaned=1
    done
    [ "$cleaned" -eq 1 ] || echo "== Nothing to clean =="
    exit 0
fi

setup_qt_tools

if [ "$DO_FRESH" -eq 1 ]; then
    echo "== Removing build directory: $BUILD_DIR =="
    rm -rf "$BUILD_DIR"
fi

echo "== Configuring ($BUILD_TYPE, $BUILD_DIR) =="
if [ -f "$BUILD_DIR/CMakeCache.txt" ]; then
    cmake -S "$HERE" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE="$BUILD_TYPE"
else
    GENERATOR="Ninja"
    command -v ninja >/dev/null 2>&1 || GENERATOR="Unix Makefiles"
    cmake -S "$HERE" -B "$BUILD_DIR" -G "$GENERATOR" -DCMAKE_BUILD_TYPE="$BUILD_TYPE"
fi

echo "== Building target: $TARGET (jobs: $JOBS) =="
cmake --build "$BUILD_DIR" --target "$TARGET" -j "$JOBS"

echo "== Done: $BUILD_DIR/$TARGET =="

if [ "$DO_RUN" -eq 1 ]; then
    echo "== Starting HandHammer =="
    "$BUILD_DIR/handhammer"
fi
