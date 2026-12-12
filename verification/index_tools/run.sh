#!/usr/bin/env bash
# HandHammer 索引工具回归测试
#
# 用法：
#   ./verification/index_tools/run.sh            # 增量构建并运行全部检查
#   ./verification/index_tools/run.sh --clean    # 清空测试构建目录后重跑
#   INDEX_TOOLS_BUILD_DIR=/tmp/it ./verification/index_tools/run.sh
#
# 也可以用 CTest（CMake 3.16 不支持 --test-dir，需进入构建目录）：
#   (cd build/index-tools-probe && ctest -R index_tools_probe --output-on-failure)
#
# 退出码：0 全部通过；非 0 表示存在失败项（可直接接入 CI）。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${INDEX_TOOLS_BUILD_DIR:-$ROOT/build/index-tools-probe}"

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
    -DHANDHAMMER_BUILD_INDEX_TOOLS_PROBE=ON
cmake --build "$BUILD_DIR" --target index_tools_probe -j "$jobs"
"$BUILD_DIR/index_tools_probe" "$@"
