#!/usr/bin/env bash
# Copyright 2026 Ji Ang
# SPDX-License-Identifier: Apache-2.0
# CTest 入口：启动本地 mock 服务并跑 eval 驱动的端到端自检。
# 自检覆盖「应用补丁 → 同轮提交 → cmake --build → ctest」，不访问真实模型。
#
# 用法：ctest_run.sh <eval_runner>
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RUNNER_BIN="${1:?缺少 eval_runner 路径}"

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

python3 "$HERE/../agent_loop/mock_tool_server.py" "$PORT" >"$MOCK_LOG" 2>&1 &
MOCK_PID=$!
sleep 1
if ! kill -0 "$MOCK_PID" 2>/dev/null; then
    echo "mock 启动失败：" >&2
    cat "$MOCK_LOG" >&2
    exit 1
fi

status=0
"$RUNNER_BIN" selftest "$PORT" || status=$?
if [ "$status" -eq 0 ]; then
    # 第二遍走真实的 handhammer --agent --json 无头入口（路径分开计数）。
    "$RUNNER_BIN" selftest "$PORT" --via-cli || status=$?
fi

if [ "$status" -ne 0 ]; then
    echo
    echo "== mock 端记录（节选）=="
    tail -20 "$MOCK_LOG" || true
fi
exit "$status"
