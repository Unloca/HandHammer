#!/usr/bin/env bash
# Copyright 2026 Ji Ang
# SPDX-License-Identifier: Apache-2.0
# AI 面板流式渲染回归：流式期间只替换文档尾部，渲染结果必须与整篇重建一致。
#
# 用法：
#   ./verification/ai_panel_stream/run.sh            # 增量构建并运行全部检查
#   ./verification/ai_panel_stream/run.sh --clean    # 清空测试构建目录后重跑
#   AI_PANEL_STREAM_BUILD_DIR=/tmp/aps ./verification/ai_panel_stream/run.sh
#
# 也可以用 CTest（CMake 3.16 不支持 --test-dir，需进入构建目录）：
#   (cd build/ai-panel-stream-probe && ctest -R ai_panel_stream_probe --output-on-failure)
#
# 退出码：0 全部通过；非 0 表示存在失败项（可直接接入 CI）。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${AI_PANEL_STREAM_BUILD_DIR:-$ROOT/build/ai-panel-stream-probe}"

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
    -DHANDHAMMER_BUILD_AI_PANEL_STREAM_PROBE=ON
cmake --build "$BUILD_DIR" --target ai_panel_stream_probe -j "$jobs"

# 会话文件与 QSettings 都重定向到临时目录：探针绝不碰用户真实历史
SANDBOX="$(mktemp -d)"
trap 'rm -rf "$SANDBOX"' EXIT
QT_QPA_PLATFORM=offscreen \
XDG_CONFIG_HOME="$SANDBOX/config" \
XDG_DATA_HOME="$SANDBOX/data" \
    "$BUILD_DIR/ai_panel_stream_probe" "$@"
