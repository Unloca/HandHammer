#!/usr/bin/env bash
# Copyright 2026 Ji Ang
# SPDX-License-Identifier: Apache-2.0
# 「索引期间关闭目录」健壮性验证：
#   1) 以 HANDHAMMER_BUILD_VERIFY=ON 配置并编译离屏 GUI 探针；
#   2) 在 offscreen 平台运行场景探针（复用 src/ 下的真实实现）。
#
# 用法：./run.sh
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
BUILD_DIR="$(mktemp -d)"

cleanup() { rm -rf "$BUILD_DIR"; }
trap cleanup EXIT

GENERATOR="Ninja"
command -v ninja >/dev/null 2>&1 || GENERATOR="Unix Makefiles"

echo "== 1/3 配置（HANDHAMMER_BUILD_VERIFY=ON）=="
cmake -S "$ROOT" -B "$BUILD_DIR" -G "$GENERATOR" \
    -DCMAKE_BUILD_TYPE=Release -DHANDHAMMER_BUILD_VERIFY=ON >/dev/null

echo "== 2/3 编译探针 =="
cmake --build "$BUILD_DIR" --target index_robustness_probe -j "$(nproc)"

echo "== 3/3 运行离屏 GUI 场景 =="
QT_QPA_PLATFORM=offscreen "$BUILD_DIR/index_robustness_probe"

echo
echo "== 附加：索引进行中直接退出（检查资源释放）=="
start_ms=$(date +%s%3N)
QT_QPA_PLATFORM=offscreen timeout 300 "$BUILD_DIR/index_robustness_probe" --exit-during-index
status=$?
end_ms=$(date +%s%3N)
if [ "$status" -eq 124 ]; then
    echo "  FAIL 索引中退出超时（>300s），疑似无法正常结束"
    exit 1
fi
if [ "$status" -ne 0 ]; then
    echo "  FAIL 索引中退出异常（退出码 $status）"
    exit 1
fi
echo "  PASS 进程正常退出（退出码 0，耗时 $((end_ms - start_ms)) ms）"
