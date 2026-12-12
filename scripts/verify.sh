#!/usr/bin/env bash
# Copyright 2026 Ji Ang
# SPDX-License-Identifier: Apache-2.0
# 验证脚本：在一个构建目录内开启全部回归探针 option（35 个）并运行 ctest。
# M0 性能基线探针是一次性测量工具，耗时较长，故意不在此列。
# 替代 CMakePresets（本机 CMake 3.16 不支持 presets）。

set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="$(cd "$HERE/.." && pwd)"

BUILD_DIR="$SRC_DIR/build-verify"
BUILD_TYPE="Release"
JOBS="$(nproc 2>/dev/null || echo 4)"
FILTER=""
DO_CLEAN=0
LIST_ONLY=0

PROBE_OPTIONS=(
    HANDHAMMER_BUILD_VERIFY
    HANDHAMMER_BUILD_INDEX_TOOLS_PROBE
    HANDHAMMER_BUILD_DIR_SWITCH_PROBE
    HANDHAMMER_BUILD_AI_PANEL_STREAM_PROBE
    HANDHAMMER_BUILD_AI_EMOJI_PROBE
    HANDHAMMER_BUILD_AI_SOURCE_SWITCH_PROBE
    HANDHAMMER_BUILD_SESSION_AI_SOURCE_PROBE
    HANDHAMMER_BUILD_COMPLETION_PROBE
    HANDHAMMER_BUILD_COMMAND_DIALOG_PROBE
    HANDHAMMER_BUILD_COMMAND_ALLOWLIST_PROBE
    HANDHAMMER_BUILD_TLS_POLICY_PROBE
    HANDHAMMER_BUILD_EDIT_PROPOSAL_PROBE
    HANDHAMMER_BUILD_STREAM_STABILITY_PROBE
    HANDHAMMER_BUILD_AGENT_LOOP_PROBE
    HANDHAMMER_BUILD_NONATOMIC_WRITES_PROBE
    HANDHAMMER_BUILD_INDEX_RESUME_PROBE
    HANDHAMMER_BUILD_EXTERNAL_MODIFICATION_PROBE
    HANDHAMMER_BUILD_TEXT_IO_PROBE
    HANDHAMMER_BUILD_CREDENTIAL_SECURITY_PROBE
    HANDHAMMER_BUILD_VIEW_ONLY_PROBE
    HANDHAMMER_BUILD_DIAGNOSTICS_PROBE
    HANDHAMMER_BUILD_FTS_SEARCH_PROBE
    HANDHAMMER_BUILD_PARALLEL_INDEX_PROBE
    HANDHAMMER_BUILD_TOKEN_BUDGET_PROBE
    HANDHAMMER_BUILD_LSP_PROBE
    HANDHAMMER_BUILD_STRUCTURED_HISTORY_PROBE
    HANDHAMMER_BUILD_PROMPT_PREFIX_PROBE
    HANDHAMMER_BUILD_PROJECT_CONTEXT_PROBE
    HANDHAMMER_BUILD_WORKSPACE_CHECKPOINT_PROBE
    HANDHAMMER_BUILD_GIT_TOOLS_PROBE
    HANDHAMMER_BUILD_TRACE_EXPORT_PROBE
    HANDHAMMER_BUILD_TREE_LAZY_PROBE
    HANDHAMMER_BUILD_EMOJI_RENDER_PROBE
    HANDHAMMER_BUILD_WORD_WRAP_PROBE
    HANDHAMMER_BUILD_DOCUMENT_OPEN_PROBE
)

usage() {
    cat <<'EOF'
用法: ./scripts/verify.sh [选项]

  -b, --build-dir DIR   构建目录（默认 build-verify）
  -d, --debug           Debug 构建（默认 Release）
  -j N                  并行编译任务数（默认 CPU 核数）
  -R REGEX              只运行名称匹配的 ctest 用例
  -l, --list            只配置并列出用例，不编译、不运行
  -c, --clean           删除构建目录后重新配置
  -h, --help            显示本帮助

说明：33 个 option 全部置 ON（含主程序 HANDHAMMER_BUILD_VERIFY；M0 性能基线不参与）；CMake 3.16 不支持 presets，故用脚本代替。
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        -b|--build-dir) shift; BUILD_DIR="${1:?-b/--build-dir 需要一个目录}" ;;
        -d|--debug) BUILD_TYPE="Debug" ;;
        -j) shift; JOBS="${1:?-j 需要一个数字}" ;;
        -R) shift; FILTER="${1:?-R 需要一个正则}" ;;
        -l|--list) LIST_ONLY=1 ;;
        -c|--clean) DO_CLEAN=1 ;;
        -h|--help) usage; exit 0 ;;
        *) echo "未知选项: $1" >&2; usage >&2; exit 2 ;;
    esac
    shift
done

if [ ! -f "$SRC_DIR/CMakeLists.txt" ]; then
    echo "找不到 $SRC_DIR/CMakeLists.txt" >&2
    exit 1
fi

case "$BUILD_DIR" in
    ""|"/"|"$SRC_DIR")
        echo "拒绝使用构建目录: $BUILD_DIR" >&2
        exit 1
        ;;
esac

if [ "$DO_CLEAN" -eq 1 ] && [ -d "$BUILD_DIR" ]; then
    echo "== 清理 $BUILD_DIR"
    rm -rf "$BUILD_DIR"
fi

GENERATOR="Unix Makefiles"
if command -v ninja >/dev/null 2>&1; then
    GENERATOR="Ninja"
fi

OPTION_FLAGS=()
for opt in "${PROBE_OPTIONS[@]}"; do
    OPTION_FLAGS+=("-D${opt}=ON")
done

echo "== 配置（$GENERATOR, $BUILD_TYPE）"
cmake -S "$SRC_DIR" -B "$BUILD_DIR" -G "$GENERATOR" \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
    "${OPTION_FLAGS[@]}"

if [ "$LIST_ONLY" -eq 1 ]; then
    echo "== 用例列表"
    ( cd "$BUILD_DIR" && ctest -N )
    exit 0
fi

echo "== 编译（-j $JOBS）"
cmake --build "$BUILD_DIR" --parallel "$JOBS"

if [ -z "${QT_QPA_PLATFORM:-}" ] && [ -z "${DISPLAY:-}" ] && [ -z "${WAYLAND_DISPLAY:-}" ]; then
    export QT_QPA_PLATFORM=offscreen
fi

# The UI language follows the system locale on first run, while the probes assert the
# English source strings. Pin the locale so results do not depend on the host.
export LC_ALL=C
export LANG=C

CTEST_ARGS=(--output-on-failure)
if [ -n "$FILTER" ]; then
    CTEST_ARGS+=(-R "$FILTER")
fi

echo "== 运行 ctest"
( cd "$BUILD_DIR" && ctest "${CTEST_ARGS[@]}" )
