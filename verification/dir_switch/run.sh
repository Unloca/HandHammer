#!/usr/bin/env bash
# HandHammer 切换目录行为回归测试
#
# 用法：
#   ./verification/dir_switch/run.sh            # 增量构建并运行全部检查
#   ./verification/dir_switch/run.sh --clean    # 清空测试构建目录后重跑
#   DIR_SWITCH_BUILD_DIR=/tmp/ds ./verification/dir_switch/run.sh
#
# 也可以用 CTest（CMake 3.16 不支持 --test-dir，需进入构建目录）：
#   (cd build/dir-switch-probe && ctest -R dir_switch_probe --output-on-failure)
#
# 退出码：0 全部通过；非 0 表示存在失败项（可直接接入 CI）。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${DIR_SWITCH_BUILD_DIR:-$ROOT/build/dir-switch-probe}"

if [[ "${1:-}" == "--clean" ]]; then
    rm -rf "$BUILD_DIR"
    shift
fi

generator=()
if command -v ninja >/dev/null 2>&1; then
    generator=(-G Ninja)
fi
jobs="$(nproc 2>/dev/null || echo 4)"

cmake -S "$ROOT" -B "$BUILD_DIR" "${generator[@]}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DHANDHAMMER_BUILD_DIR_SWITCH_PROBE=ON
cmake --build "$BUILD_DIR" --target dir_switch_probe -j "$jobs"
QT_QPA_PLATFORM=offscreen "$BUILD_DIR/dir_switch_probe" "$@"
