#!/usr/bin/env bash
# Copyright 2026 Ji Ang
# SPDX-License-Identifier: Apache-2.0
# CTest 入口：启动本地 mock 服务，依次运行已由 CMake 编译好的
# 故障场景探针与流式稳定性探针，最后关闭 mock。
#
# 用法：ctest_run.sh <stream_stability_probe> <scenario_probe> [稳定性轮数]
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
STREAM_BIN="${1:?缺少 stream_stability_probe 路径}"
SCENARIO_BIN="${2:?缺少 scenario_probe 路径}"
ROUNDS="${3:-4}"

# 端口交给内核挑一个空闲的，避免与手工运行的 run.sh（默认 8896）冲突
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

python3 "$HERE/netmock_openai.py" "$PORT" >"$MOCK_LOG" 2>&1 &
MOCK_PID=$!
sleep 1
if ! kill -0 "$MOCK_PID" 2>/dev/null; then
    echo "mock 启动失败：" >&2
    cat "$MOCK_LOG" >&2
    exit 1
fi

status=0
QT_QPA_PLATFORM=offscreen "$SCENARIO_BIN" "$PORT" || status=$?
echo
QT_QPA_PLATFORM=offscreen "$STREAM_BIN" "$ROUNDS" "$PORT" || status=$?

echo
echo "== mock 端记录（节选）=="
tail -20 "$MOCK_LOG" || true
exit "$status"
