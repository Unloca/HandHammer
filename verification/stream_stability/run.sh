#!/usr/bin/env bash
# Copyright 2026 Ji Ang
# SPDX-License-Identifier: Apache-2.0
# OpenAiCompatProvider 本地验证：
#   1) 编译探针；2) 启动带网络抖动/随机分片/故障场景的本地 mock；
#   3) 跑故障场景探针 + 流式稳定性探针。
#
# 用法：./run.sh [稳定性轮数]，默认 12 轮。
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
ROUNDS="${1:-12}"
PORT="${PORT:-8896}"
BUILD_DIR="$(mktemp -d)"

QT_INC="/usr/include/x86_64-linux-gnu/qt6"
QT_MKSPECS="/usr/lib/x86_64-linux-gnu/qt6/mkspecs/linux-g++"

# moc：Qt6 的 moc 通常位于 libexec，发行版也可能只提供 qtchooser 壳，需用 --version 实测
MOC=""
for candidate in "$(command -v moc-qt6 || true)" \
                 /usr/lib/qt6/libexec/moc \
                 /usr/lib/x86_64-linux-gnu/qt6/libexec/moc \
                 /usr/lib/qt6/bin/moc \
                 "$(command -v moc || true)"; do
    if [ -n "$candidate" ] && [ -x "$candidate" ] && "$candidate" --version >/dev/null 2>&1; then
        MOC="$candidate"
        break
    fi
done
if [ -z "$MOC" ]; then
    echo "找不到可用的 moc，请设置 PATH 或安装 qt6-base-dev-tools" >&2
    exit 1
fi

MOCK_PID=""
cleanup() {
    [ -n "$MOCK_PID" ] && kill -TERM "$MOCK_PID" 2>/dev/null || true
    rm -rf "$BUILD_DIR"
}
trap cleanup EXIT

echo "== 1/4 编译探针 =="
"$MOC" "$ROOT/src/OpenAiCompatProvider.h" -o "$BUILD_DIR/moc_prov.cpp"
"$MOC" "$ROOT/src/AiProvider.h" -o "$BUILD_DIR/moc_aip.cpp"
"$MOC" "$ROOT/src/AgentLoop.h" -o "$BUILD_DIR/moc_agent.cpp"

# OpenAiCompatProvider 的索引工具依赖 IndexBuilder（其为符号解析又依赖 libclang）
LIBCLANG_INC="$(ls -d /usr/lib/llvm-*/include 2>/dev/null | head -1)"
LIBCLANG_LIB="$(ls /usr/lib/llvm-*/lib/libclang.so 2>/dev/null | head -1)"
if [ -z "$LIBCLANG_INC" ] || [ -z "$LIBCLANG_LIB" ]; then
    echo "找不到 libclang（需要 llvm 开发包），请安装 libclang-dev" >&2
    exit 1
fi

INC=(-I "$ROOT/src" -isystem "$QT_INC" -isystem "$QT_INC/QtCore" -isystem "$QT_INC/QtNetwork"
     -isystem "$LIBCLANG_INC" -isystem "$QT_MKSPECS")
DEF=(-DQT_CORE_LIB -DQT_NETWORK_LIB -DQT_NO_DEBUG)

OBJ=("$BUILD_DIR/prov.o" "$BUILD_DIR/moc_prov.o" "$BUILD_DIR/moc_aip.o"
     "$BUILD_DIR/agent.o" "$BUILD_DIR/moc_agent.o"
     "$BUILD_DIR/index_builder.o" "$BUILD_DIR/clang_index.o"
     "$BUILD_DIR/system_info.o" "$BUILD_DIR/tls_policy.o" "$BUILD_DIR/command_allow_list.o")
c++ -std=gnu++17 -fPIC "${DEF[@]}" "${INC[@]}" -c "$ROOT/src/OpenAiCompatProvider.cpp" -o "$BUILD_DIR/prov.o"
c++ -std=gnu++17 -fPIC "${DEF[@]}" "${INC[@]}" -c "$BUILD_DIR/moc_prov.cpp" -o "$BUILD_DIR/moc_prov.o"
c++ -std=gnu++17 -fPIC "${DEF[@]}" "${INC[@]}" -c "$BUILD_DIR/moc_aip.cpp" -o "$BUILD_DIR/moc_aip.o"
c++ -std=gnu++17 -fPIC "${DEF[@]}" "${INC[@]}" -c "$ROOT/src/AgentLoop.cpp" -o "$BUILD_DIR/agent.o"
c++ -std=gnu++17 -fPIC "${DEF[@]}" "${INC[@]}" -c "$BUILD_DIR/moc_agent.cpp" -o "$BUILD_DIR/moc_agent.o"
c++ -std=gnu++17 -fPIC "${DEF[@]}" "${INC[@]}" -c "$ROOT/src/IndexBuilder.cpp" -o "$BUILD_DIR/index_builder.o"
c++ -std=gnu++17 -fPIC "${DEF[@]}" "${INC[@]}" -c "$ROOT/src/ClangIndex.cpp" -o "$BUILD_DIR/clang_index.o"
c++ -std=gnu++17 -fPIC "${DEF[@]}" "${INC[@]}" -c "$ROOT/src/SystemInfo.cpp" -o "$BUILD_DIR/system_info.o"
c++ -std=gnu++17 -fPIC "${DEF[@]}" "${INC[@]}" -c "$ROOT/src/TlsPolicy.cpp" -o "$BUILD_DIR/tls_policy.o"
c++ -std=gnu++17 -fPIC "${DEF[@]}" "${INC[@]}" -c "$ROOT/src/CommandAllowList.cpp" -o "$BUILD_DIR/command_allow_list.o"

for name in stream_stability_probe scenario_probe; do
    c++ -std=gnu++17 -fPIC "${DEF[@]}" "${INC[@]}" -c "$HERE/$name.cpp" -o "$BUILD_DIR/$name.o"
    c++ "$BUILD_DIR/$name.o" "${OBJ[@]}" -lQt6Network -lQt6Core "$LIBCLANG_LIB" \
        -Wl,-rpath,"$(dirname "$LIBCLANG_LIB")" -o "$BUILD_DIR/$name"
done

echo "== 2/4 启动本地 mock（端口 $PORT）=="
python3 "$HERE/netmock_openai.py" "$PORT" >"$BUILD_DIR/mock.log" 2>&1 &
MOCK_PID=$!
sleep 1
if ! kill -0 "$MOCK_PID" 2>/dev/null; then
    echo "mock 启动失败：" >&2
    cat "$BUILD_DIR/mock.log" >&2
    exit 1
fi

echo "== 3/4 故障场景探针 =="
scenario_status=0
QT_QPA_PLATFORM=offscreen "$BUILD_DIR/scenario_probe" "$PORT" || scenario_status=$?

echo
echo "== 校验客户端收线（mock 端证据）=="
if grep -q "abort: client closed" "$BUILD_DIR/mock.log"; then
    echo "  PASS 服务端记录到客户端主动断开（abort: client closed）"
else
    echo "  INFO 未见 abort 记录（尾包可能已被内核缓冲，非致命）"
fi

echo
echo "== 4/4 流式稳定性探针（$ROUNDS 轮）=="
stability_status=0
QT_QPA_PLATFORM=offscreen "$BUILD_DIR/stream_stability_probe" "$ROUNDS" "$PORT" || stability_status=$?

status=$((scenario_status || stability_status))
echo
echo "== mock 端记录 =="
cat "$BUILD_DIR/mock.log" || true
exit "$status"
