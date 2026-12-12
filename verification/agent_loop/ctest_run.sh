#!/usr/bin/env bash
# Copyright 2026 Ji Ang
# SPDX-License-Identifier: Apache-2.0
# CTest 入口：启动本地 mock 服务并运行 AgentLoop 工具循环探针。
#
# 用法：ctest_run.sh <agent_loop_probe>
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROBE_BIN="${1:?缺少 agent_loop_probe 路径}"

# 端口交给内核挑一个空闲的，避免与本机其它 mock 冲突
PORT="$(python3 - <<'PY'
import socket
s = socket.socket()
s.bind(("127.0.0.1", 0))
print(s.getsockname()[1])
s.close()
PY
)"

MOCK_LOG="$(mktemp)"
MOCK_PID=""
cleanup() {
    [ -n "$MOCK_PID" ] && kill -TERM "$MOCK_PID" 2>/dev/null || true
    rm -f "$MOCK_LOG"
}
trap cleanup EXIT

python3 "$HERE/mock_tool_server.py" "$PORT" >"$MOCK_LOG" 2>&1 &
MOCK_PID=$!
sleep 1
if ! kill -0 "$MOCK_PID" 2>/dev/null; then
    echo "mock 启动失败：" >&2
    cat "$MOCK_LOG" >&2
    exit 1
fi

status=0
QT_QPA_PLATFORM=offscreen "$PROBE_BIN" "$PORT" || status=$?

if [ "$status" -ne 0 ]; then
    echo
    echo "== mock 端记录（节选）=="
    tail -20 "$MOCK_LOG" || true
fi
exit "$status"
