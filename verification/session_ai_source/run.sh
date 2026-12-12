#!/usr/bin/env bash
# Copyright 2026 Ji Ang
# SPDX-License-Identifier: Apache-2.0
# 会话级模型来源回归：模型配置 id 的迁移/去重、会话来源字段往返、
# 切会话/切工程/重启后的模型恢复，以及「继续运行」不会被恢复逻辑切回外部命令。
#
# 用法：
#   ./verification/session_ai_source/run.sh            # 增量构建并运行全部检查
#   ./verification/session_ai_source/run.sh --clean    # 清空测试构建目录后重跑
#   SESSION_AI_SOURCE_BUILD_DIR=/tmp/sas ./verification/session_ai_source/run.sh
#
# 也可以用 CTest（CMake 3.16 不支持 --test-dir，需进入构建目录）：
#   (cd build/session-ai-source-probe && ctest -R session_ai_source_probe --output-on-failure)
#
# 退出码：0 全部通过；非 0 表示存在失败项（可直接接入 CI）。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${SESSION_AI_SOURCE_BUILD_DIR:-$ROOT/build/session-ai-source-probe}"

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
    -DHANDHAMMER_BUILD_SESSION_AI_SOURCE_PROBE=ON
cmake --build "$BUILD_DIR" --target session_ai_source_probe -j "$jobs"

# 设置与会话文件都重定向到临时目录：探针绝不碰用户真实配置与历史
SANDBOX="$(mktemp -d)"
trap 'rm -rf "$SANDBOX"' EXIT
QT_QPA_PLATFORM=offscreen \
XDG_CONFIG_HOME="$SANDBOX/config" \
XDG_DATA_HOME="$SANDBOX/data" \
HOME="$SANDBOX/home" \
    "$BUILD_DIR/session_ai_source_probe" "$@"
