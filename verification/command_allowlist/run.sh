#!/usr/bin/env bash
# HandHammer「AI 命令白名单」回归测试
#
# 用法：
#   ./verification/command_allowlist/run.sh            # 增量构建并运行全部检查
#   ./verification/command_allowlist/run.sh --clean    # 清空测试构建目录后重跑
#   COMMAND_ALLOWLIST_BUILD_DIR=/tmp/ca ./verification/command_allowlist/run.sh
#
# 退出码：0 全部通过；非 0 表示存在失败项（可直接接入 CI）。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${COMMAND_ALLOWLIST_BUILD_DIR:-$ROOT/build/command-allowlist-probe}"

if [[ "${1:-}" == "--clean" ]]; then
    rm -rf "$BUILD_DIR"
    shift
fi

# 只在新建构建目录时指定生成器：已有 CMakeCache.txt 时由缓存决定，
# 否则 CMake 会因生成器不一致直接报错退出
generator=()
if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]] && command -v ninja >/dev/null 2>&1; then
    generator=(-G Ninja)
fi
jobs="$(nproc 2>/dev/null || echo 4)"

cmake -S "$ROOT" -B "$BUILD_DIR" "${generator[@]}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DHANDHAMMER_BUILD_COMMAND_ALLOWLIST_PROBE=ON
cmake --build "$BUILD_DIR" --target command_allowlist_probe -j "$jobs"
"$BUILD_DIR/command_allowlist_probe" "$@"
