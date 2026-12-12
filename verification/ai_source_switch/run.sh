#!/usr/bin/env bash
# Copyright 2026 Ji Ang
# SPDX-License-Identifier: Apache-2.0
# AI 来源变更记录回归：使用过程中切换 AI 来源（TRAE CLI / 各 API 模型）后，
# 下一次请求时才写一条分界线（延迟合并，净变化为零则不写）；启动、重复选择
# 同一来源、空会话切换都不写，且记录里不含接口地址与 API 密钥。
#
# 用法：
#   ./verification/ai_source_switch/run.sh            # 增量构建并运行全部检查
#   ./verification/ai_source_switch/run.sh --clean    # 清空测试构建目录后重跑
#   AI_SOURCE_SWITCH_BUILD_DIR=/tmp/ass ./verification/ai_source_switch/run.sh
#
# 也可以用 CTest（CMake 3.16 不支持 --test-dir，需进入构建目录）：
#   (cd build/ai-source-switch-probe && ctest -R ai_source_switch_probe --output-on-failure)
#
# 退出码：0 全部通过；非 0 表示存在失败项（可直接接入 CI）。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${AI_SOURCE_SWITCH_BUILD_DIR:-$ROOT/build/ai-source-switch-probe}"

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
    -DHANDHAMMER_BUILD_AI_SOURCE_SWITCH_PROBE=ON
cmake --build "$BUILD_DIR" --target ai_source_switch_probe -j "$jobs"

# 设置与会话文件都重定向到临时目录：探针绝不碰用户真实配置与历史
SANDBOX="$(mktemp -d)"
trap 'rm -rf "$SANDBOX"' EXIT
QT_QPA_PLATFORM=offscreen \
XDG_CONFIG_HOME="$SANDBOX/config" \
XDG_DATA_HOME="$SANDBOX/data" \
    "$BUILD_DIR/ai_source_switch_probe" "$@"