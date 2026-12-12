#!/usr/bin/env bash
# Copyright 2026 Ji Ang
# SPDX-License-Identifier: Apache-2.0
# CTest 入口：启动本地 mock 服务，用真实的 handhammer --agent 二进制验证
# 无头主链路（成功、审批拒绝、预算挂起后续跑）。
#
# 用法：ctest_run.sh <handhammer 可执行文件>
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MOCK="${HERE}/../agent_loop/mock_tool_server.py"
BIN="${1:?缺少 handhammer 路径}"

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
WORK="$(mktemp -d)"
cleanup() {
    [ -n "$MOCK_PID" ] && kill -TERM "$MOCK_PID" 2>/dev/null || true
    rm -rf "$MOCK_LOG" "$WORK"
}
trap cleanup EXIT

python3 "$MOCK" "$PORT" >"$MOCK_LOG" 2>&1 &
MOCK_PID=$!
sleep 1
if ! kill -0 "$MOCK_PID" 2>/dev/null; then
    echo "mock 启动失败：" >&2
    cat "$MOCK_LOG" >&2
    exit 1
fi

fail() {
    echo "FAIL: $*" >&2
    echo "== mock 端记录（节选）==" >&2
    tail -20 "$MOCK_LOG" >&2 || true
    exit 1
}

# 每个用例独立配置与工程目录，避免 QSettings / 快照相互影响。
case_dir() {
    local name="$1"
    local dir="${WORK}/${name}"
    mkdir -p "${dir}/proj" "${dir}/cfg"
    printf '%s\n' "$dir"
}

run_cli() {
    local dir="$1"; shift
    XDG_CONFIG_HOME="${dir}/cfg" "$BIN" --agent --project "${dir}/proj" \
        --model mock-model --api-key x --json "$@"
}

json_get() {
    python3 - "$@" <<'PY'
import json, sys
data = json.load(open(sys.argv[1], encoding="utf-8"))
value = data
for key in sys.argv[2].split("."):
    value = value[int(key)] if key.isdigit() else value[key]
print(value)
PY
}

# 1) 成功：工具调用 + 最终正文，退出码 0。
D="$(case_dir ok)"
set +e
run_cli "$D" --prompt smoke --base-url "http://127.0.0.1:${PORT}/agent-cli/" \
    >"${D}/out.json" 2>"${D}/err.log"
status=$?
set -e
[ "$status" -eq 0 ] || fail "成功用例退出码 $status，期望 0（见 ${D}/err.log）"
[ "$(json_get "${D}/out.json" text)" = "AGENT_CLI_OK" ] || fail "成功用例正文不符"
[ "$(json_get "${D}/out.json" task.tool_calls)" -ge 1 ] || fail "成功用例未记录工具调用"

# 2) 审批拒绝：未加 --yes 时中风险命令被拒，退出码 3。
D="$(case_dir denied)"
set +e
run_cli "$D" --prompt cmd --base-url "http://127.0.0.1:${PORT}/agent-command/" \
    >"${D}/out.json" 2>"${D}/err.log"
status=$?
set -e
[ "$status" -eq 3 ] || fail "审批拒绝用例退出码 $status，期望 3（见 ${D}/err.log）"
[ "$(json_get "${D}/out.json" approvals.0.allowed)" = "False" ] || fail "审批拒绝未被记录"

# 3) 预算挂起后 --resume：先以 1 轮上限挂起（退出码 2），再续跑完成（退出码 0）。
D="$(case_dir resume)"
set +e
run_cli "$D" --prompt smoke --base-url "http://127.0.0.1:${PORT}/agent-cli/" \
    --max-rounds 1 >"${D}/out1.json" 2>"${D}/err1.log"
status=$?
set -e
[ "$status" -eq 2 ] || fail "挂起用例退出码 $status，期望 2（见 ${D}/err1.log）"
[ "$(json_get "${D}/out1.json" status)" = "budget_exhausted" ] || fail "挂起用例状态不符"

RID="$(json_get "${D}/out1.json" run_id)"
TID="$(json_get "${D}/out1.json" task_id)"
set +e
run_cli "$D" --resume "$RID" --task-id "$TID" --max-rounds 8 \
    --base-url "http://127.0.0.1:${PORT}/agent-cli/" \
    >"${D}/out2.json" 2>"${D}/err2.log"
status=$?
set -e
[ "$status" -eq 0 ] || fail "续跑用例退出码 $status，期望 0（见 ${D}/err2.log）"
[ "$(json_get "${D}/out2.json" resumed)" = "True" ] || fail "续跑用例未标记 resumed"
[ "$(json_get "${D}/out2.json" text)" = "AGENT_CLI_OK" ] || fail "续跑用例正文不符"
[ "$(json_get "${D}/out2.json" task.runs)" -ge 2 ] || fail "续跑未累计到同一任务"

echo "agent_cli_probe: PASS"
