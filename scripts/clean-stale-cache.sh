#!/usr/bin/env bash
# Copyright 2026 Ji Ang
# SPDX-License-Identifier: Apache-2.0
# 清理脚本：检测构建目录中记录的源码/缓存路径是否与当前仓库一致，
# 不一致说明该目录是从别处拷贝来的旧缓存，直接删除，避免 CMake 报
# "CMakeCache.txt directory ... is different"。

set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="$(cd "$HERE/.." && pwd)"
ASSUME_YES=0
TARGETS=()

usage() {
    cat <<'EOF'
用法: ./scripts/clean-stale-cache.sh [-y] [构建目录...]

  默认检查 build 与 build-verify。
  -y, --yes   不询问，直接删除
  -h, --help  显示本帮助

仅删除 CMakeCache.txt 中记录的源码目录或缓存目录与当前仓库不一致的目录。
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        -y|--yes) ASSUME_YES=1 ;;
        -h|--help) usage; exit 0 ;;
        -*) echo "未知选项：$1" >&2; usage >&2; exit 2 ;;
        *) TARGETS+=("$1") ;;
    esac
    shift
done

if [ ${#TARGETS[@]} -eq 0 ]; then
    TARGETS=("$SRC_DIR/build" "$SRC_DIR/build-verify")
fi

for dir in "${TARGETS[@]}"; do
    # 转成绝对路径，便于与缓存中记录的值比较
    if [ -d "$dir" ]; then
        dir="$(cd "$dir" && pwd)"
    fi

    case "$dir" in
        ""|"/"|"$SRC_DIR")
            echo "拒绝处理目录：$dir" >&2
            exit 1
            ;;
    esac

    cache="$dir/CMakeCache.txt"
    if [ ! -f "$cache" ]; then
        echo "跳过（无 CMakeCache.txt）：$dir"
        continue
    fi

    recorded_cache_dir="$(sed -n 's/^CMAKE_CACHEFILE_DIR:INTERNAL=//p' "$cache")"
    recorded_src_dir="$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' "$cache")"

    if [ "$recorded_cache_dir" = "$dir" ] && [ "$recorded_src_dir" = "$SRC_DIR" ]; then
        echo "跳过（缓存有效）：$dir"
        continue
    fi

    echo "发现过期缓存：$dir"
    echo "  记录缓存目录：${recorded_cache_dir:-<无>}"
    echo "  记录源码目录：${recorded_src_dir:-<无>}"
    echo "  当前源码目录：$SRC_DIR"

    if [ "$ASSUME_YES" -ne 1 ]; then
        read -r -p "删除该目录？[y/N] " reply
        case "$reply" in
            y|Y) ;;
            *) echo "未删除：$dir"; continue ;;
        esac
    fi

    rm -rf "$dir"
    echo "已删除：$dir"
done
