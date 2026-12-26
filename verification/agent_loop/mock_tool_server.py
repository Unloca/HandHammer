#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""AgentLoop 工具循环的本地 mock 服务。

按 URL 前缀触发不同场景，用请求体里的 messages 判断当前处在第几轮
（最后一条是否是 role=tool），因此服务端自身不依赖额外状态：

  /tool-valid/    第 1 轮返回 tool_calls，第 2 轮返回正文 TOOL_OK
  /tool-invalid/  第 1 轮返回非法 JSON 参数，第 2 轮正文按是否收到错误结果区分
  /tool-cache/    前两轮返回完全相同的 tool_call，第 3 轮返回正文 CACHE_OK
  /tool-length/   第 1 轮 finish_reason=length 且含半截 edit 块，第 2 轮正常正文
  /tool-ctx/      持续返回大结果工具调用，直到请求体里出现旧结果打桩标记
  /tool-age/      窗口充裕：持续返回大结果，直到轮龄老化把旧结果替换成短桩
  /tool-age-read/ 轮龄老化 read_file 结果：同时验证读覆盖被丢弃（可普通重读）
  /tool-pin-read/ 同一文件第二次读取后钉住最新正文，后续轮龄老化不得移除
  /tool-age-digest/ 老化桩摘要必须包含首行、末行与总行数
  /tool-nudge/    第 12 轮收敛提示注入后模型立即作答
  /tool-compact-assistant/ 第 9 轮起较早的助手长叙述被截断
  /tool-dup/      两次相同调用：第二次命中缓存并计入 duplicate_calls/bytes
  /tool-trim/     历史超预算被裁剪：请求里只能有一条 system，且带裁剪说明
  /tool-total-timeout/ 每条回复延迟 0.8s，供探针验证活跃时长到点后的优雅收尾
  /tool-task-state/ 第 1 轮登记 plan/todo，第 2 轮拖慢触发挂起；恢复时校验进度已注入

异步分组并行（P1-7，时序断言在探针侧）：
  /tool-async-parallel/     一轮两个不同分组键的异步工具：应并发启动
  /tool-async-same-group/   一轮两个相同分组键的异步工具：应串行
  /tool-async-exclusive/    独占工具（无分组键）后跟可并行工具：应串行

暂存 / 同轮提交（由 staged_tools_probe.cpp 驱动真实 provider 工具集）：
  /tool-staged/         apply_patch → read_file(staged) → run_build(被拒) → commit_edits → read_file(disk)
  /tool-after-commit/   提交后继续 apply_patch：结束时只再弹一次批量确认
  /tool-commit-build/   提交后 run_build：#error 探针必须出现在编译错误里
  /tool-commit-trunc/   提交后再暂存一笔，然后用 finish_reason=length 截断
  /tool-commit-fail/    commit_edits 写入失败：错误回填、暂存不丢
  /tool-evidence/       两次回答：第二个回答的 system 里必须出现上次读过且未变化的文件
  /tool-timeout-staged/ 暂存后拖慢回复，触发总时长收尾，验证补丁未被提交
  /eval-fix/            任务级 eval 自检：修 task_add → 提交 → 由驱动侧构建并跑 CTest

用法：python3 mock_tool_server.py [端口]
"""
import json
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8898

# 各路径的请求计数（/tool-length/ 与 /tool-cache/ 需要按轮次分支）
ATTEMPTS = {}
FLAGS = {}

STUB_MARKER = "older tool result dropped to keep the context small"
AGE_STUB_MARKER = "stubbed by round age"


def sse_event(obj):
    return b"data: " + json.dumps(obj, ensure_ascii=False).encode("utf-8") + b"\n\n"


def text_stream(text, finish_reason="stop", usage=None):
    raw = sse_event({
        "id": "chatcmpl-mock", "object": "chat.completion.chunk", "model": "mock-model",
        "choices": [{"index": 0, "delta": {"role": "assistant", "content": ""},
                     "finish_reason": None}],
    })
    raw += sse_event({
        "id": "chatcmpl-mock", "object": "chat.completion.chunk", "model": "mock-model",
        "choices": [{"index": 0, "delta": {"content": text}, "finish_reason": None}],
    })
    raw += sse_event({
        "id": "chatcmpl-mock", "object": "chat.completion.chunk", "model": "mock-model",
        "choices": [{"index": 0, "delta": {}, "finish_reason": finish_reason}],
    })
    if usage:
        raw += sse_event({
            "id": "chatcmpl-mock", "object": "chat.completion.chunk", "model": "mock-model",
            "choices": [],
            "usage": {"prompt_tokens": usage[0], "completion_tokens": usage[1],
                      "total_tokens": usage[0] + usage[1]},
        })
    raw += b"data: [DONE]\n\n"
    return raw


def tool_call_stream(calls, text="", usage=None):
    """calls: [(id, name, arguments_json_text), ...]；text 为工具轮前的助手叙述。"""
    payload = []
    for index, (call_id, name, arguments) in enumerate(calls):
        payload.append({
            "index": index,
            "id": call_id,
            "type": "function",
            "function": {"name": name, "arguments": arguments},
        })
    raw = sse_event({
        "id": "chatcmpl-mock", "object": "chat.completion.chunk", "model": "mock-model",
        "choices": [{"index": 0,
                     "delta": {"role": "assistant", "content": text, "tool_calls": payload},
                     "finish_reason": None}],
    })
    raw += sse_event({
        "id": "chatcmpl-mock", "object": "chat.completion.chunk", "model": "mock-model",
        "choices": [{"index": 0, "delta": {}, "finish_reason": "tool_calls"}],
    })
    if usage:
        raw += sse_event({
            "id": "chatcmpl-mock", "object": "chat.completion.chunk", "model": "mock-model",
            "choices": [],
            "usage": {"prompt_tokens": usage[0], "completion_tokens": usage[1],
                      "total_tokens": usage[0] + usage[1]},
        })
    raw += b"data: [DONE]\n\n"
    return raw


def last_role(body):
    try:
        messages = json.loads(body).get("messages", [])
    except Exception:
        return ""
    return messages[-1].get("role", "") if messages else ""


def tool_results(body):
    """按出现顺序返回 [(工具名, 结果对象), ...]。

    工具名从前面 assistant.tool_calls 的 id 映射而来（tool 消息本身不带 name），
    结果对象是 AgentLoop 写回的 content（紧凑 JSON）；解析失败时退化成原文。
    """
    try:
        messages = json.loads(body).get("messages", [])
    except Exception:
        return []
    names = {}
    for message in messages:
        for call in message.get("tool_calls") or []:
            names[call.get("id")] = (call.get("function") or {}).get("name")
    results = []
    for message in messages:
        if message.get("role") != "tool":
            continue
        raw = message.get("content") or ""
        try:
            parsed = json.loads(raw)
        except Exception:
            parsed = {"_raw": raw}
        if not isinstance(parsed, dict):
            parsed = {"_raw": parsed}
        results.append((names.get(message.get("tool_call_id"), ""), parsed))
    return results


def verdict(prefix, checks):
    failed = [name for name, ok in checks if not ok]
    return prefix + "_OK" if not failed else prefix + "_FAIL:" + ",".join(failed)


def text_of(result):
    """把结果里的文本字段拼起来，便于做包含判断。"""
    return json.dumps(result, ensure_ascii=False)


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def _count(self, path):
        n = ATTEMPTS.get(path, 0)
        ATTEMPTS[path] = n + 1
        return n

    def _send_sse(self, raw):
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Cache-Control", "no-cache")
        self.send_header("Connection", "close")
        self.end_headers()
        try:
            self.wfile.write(raw)
            self.wfile.flush()
        except (BrokenPipeError, ConnectionResetError):
            pass
        self.close_connection = True

    def do_POST(self):
        length = int(self.headers.get("Content-Length", 0))
        body = self.rfile.read(length).decode("utf-8", "replace")
        path = self.path
        role = last_role(body)

        # 任务级 eval 自检：第 1 轮改正 add 的缺陷，第 2 轮提交，第 3 轮结束。
        # 驱动侧随后用 cmake --build + ctest 判定 task_add 是否真的通过。
        # /eval-fix-cli/ 是同一场景的无头入口路径，分开计数以免两条 selftest 互相干扰。
        if path.startswith("/eval-fix/") or path.startswith("/eval-fix-cli/"):
            n = self._count(path)
            if n == 0:
                self._send_sse(tool_call_stream([(
                    "call_1", "apply_patch",
                    json.dumps({"path": "src/lab.cpp",
                                "old_text": "return a - b;",
                                "new_text": "return a + b;"},
                               ensure_ascii=False))]))
            elif n == 1:
                self._send_sse(tool_call_stream([(
                    "call_2", "commit_edits",
                    json.dumps({"reason": "eval: apply the fix so the build uses it"},
                               ensure_ascii=False))]))
            else:
                self._send_sse(text_stream("EVAL_FIX_DONE"))
            return

        if path.startswith("/tool-valid/"):
            if role == "tool":
                self._send_sse(text_stream("TOOL_OK"))
            else:
                self._send_sse(tool_call_stream(
                    [("call_1", "echo", json.dumps({"text": "hi"}))]))
            return

        # 无头 CLI 冒烟：第一轮调用产品工具 update_task_state，第二轮返回正文。
        # 驱动侧校验 run 快照里的 plan/todo 与 task_id 已落盘。
        if path.startswith("/agent-cli/"):
            if role == "tool":
                self._send_sse(text_stream("AGENT_CLI_OK"))
            else:
                self._send_sse(tool_call_stream([(
                    "call_1", "update_task_state",
                    json.dumps({"plan": ["inspect", "edit", "verify"],
                                "todo": [{"text": "inspect", "status": "done"},
                                         {"text": "edit", "status": "doing"},
                                         {"text": "verify", "status": "pending"}]},
                               ensure_ascii=False))]))
            return

        # 无头 CLI 审批：第一轮请求一条中风险命令（cmake --build）。
        # 没有 --yes 时应拒绝审批、把拒绝原因回填给模型，最终以退出码 3 结束。
        if path.startswith("/agent-command/"):
            if role == "tool":
                self._send_sse(text_stream("APPROVAL_DENIED_OK"))
            else:
                self._send_sse(tool_call_stream([(
                    "call_1", "run_command",
                    json.dumps({"command": "cmake --build build",
                                "purpose": "headless approval test",
                                "risk_hint": "medium"},
                               ensure_ascii=False))]))
            return

        if path.startswith("/tool-invalid/"):
            if role == "tool":
                marker = "INVALID_HANDLED" if "invalid arguments JSON" in body else "INVALID_MISSED"
                self._send_sse(text_stream(marker))
            else:
                self._send_sse(tool_call_stream(
                    [("call_1", "echo", '{"text": "unterminated')]))
            return

        # 重复统计：两次完全相同、可缓存的调用，第二次命中缓存并计入 duplicate_*。
        if path.startswith("/tool-dup/"):
            n = self._count(path)
            if n < 2:
                self._send_sse(tool_call_stream(
                    [("call_%d" % n, "echo", json.dumps({"text": "same"}))]))
            else:
                self._send_sse(text_stream("DUP_OK"))
            return

        if path.startswith("/tool-cache/"):
            n = self._count(path)
            if n < 2:
                self._send_sse(tool_call_stream(
                    [("call_%d" % n, "echo", json.dumps({"text": "same"}))]))
            else:
                self._send_sse(text_stream("CACHE_OK"))
            return

        # 跨回答证据摘要：第二次 send() 的首轮 system 提示里应出现上次读过的文件
        if path.startswith("/tool-evidence/"):
            n = self._count(path)
            if n == 0:
                self._send_sse(tool_call_stream([(
                    "call_1", "read_file",
                    json.dumps({"path": "src/app.c"}, ensure_ascii=False))]))
            elif n == 1:
                self._send_sse(text_stream("FIRST_DONE"))
            else:
                has_ledger = ("Evidence ledger" in body
                              and "src/app.c" in body
                              and "unchanged" in body)
                self._send_sse(text_stream("LEDGER_OK" if has_ledger else "LEDGER_FAIL"))
            return

        # 跨回答读覆盖（T5）：第二次回答读同一文件应拿到短桩（状态经 Provider
        # 重建后仍可复用），第三次 force=true 必须带理由并拿回正文，
        # 第四次 force=true 缺理由必须被拒绝。
        if path.startswith("/tool-read-coverage/"):
            n = self._count(path)
            if n == 0:
                self._send_sse(tool_call_stream([(
                    "call_1", "read_file",
                    json.dumps({"path": "src/app.c"}, ensure_ascii=False))]))
            elif n == 1:
                self._send_sse(text_stream("COVERAGE_FIRST"))
            elif n == 2:
                self._send_sse(tool_call_stream([(
                    "call_2", "read_file",
                    json.dumps({"path": "src/app.c"}, ensure_ascii=False))]))
            elif n == 3:
                results = tool_results(body)
                last = results[-1][1] if results else {}
                checks = [
                    ("stub_not_unchanged", last.get("unchanged") is True),
                    ("stub_sent_content", not last.get("content")),
                    ("stub_bad_source", last.get("source") == "disk"),
                    ("stub_missing_ranges", bool(last.get("already_read"))),
                ]
                self._send_sse(text_stream(verdict("COVERAGE_STUB", checks)))
            elif n == 4:
                self._send_sse(tool_call_stream([(
                    "call_3", "read_file",
                    json.dumps({"path": "src/app.c", "force": True,
                                "reason": "need exact lines to build a patch"},
                               ensure_ascii=False))]))
            elif n == 5:
                results = tool_results(body)
                last = results[-1][1] if results else {}
                checks = [
                    ("force_content_missing", "return 0;" in text_of(last)),
                    ("force_reason_lost",
                     last.get("force_reason") == "need exact lines to build a patch"),
                ]
                self._send_sse(text_stream(verdict("COVERAGE_FORCE", checks)))
            elif n == 6:
                self._send_sse(tool_call_stream([(
                    "call_4", "read_file",
                    json.dumps({"path": "src/app.c", "force": True},
                               ensure_ascii=False))]))
            else:
                results = tool_results(body)
                last = results[-1][1] if results else {}
                checks = [
                    ("missing_reason_not_rejected",
                     "reason" in str(last.get("error", "")).lower()),
                ]
                self._send_sse(text_stream(verdict("COVERAGE_REASON", checks)))
            return

        # 裁剪第 3 级：部分端点只接受首条 system，说明必须并入它而不是另插一条
        if path.startswith("/tool-pin-read/"):
            n = self._count(path)
            if n >= 4:
                # 第二次读取的正文应被钉住；若被老化，正文里的 r 串会消失
                if "data.txt" in body and ("r" * 200) in body:
                    self._send_sse(text_stream("PIN_OK"))
                else:
                    self._send_sse(text_stream("PIN_FAILED"))
            elif n >= 2:
                self._send_sse(tool_call_stream(
                    [("call_%d" % n, "big", json.dumps({"size": 6000}))]))
            else:
                self._send_sse(tool_call_stream(
                    [("call_%d" % n, "read_file",
                      json.dumps({"path": "data.txt"}))]))
            return

        if path.startswith("/tool-trim/"):
            try:
                messages = json.loads(body).get("messages", [])
            except Exception:
                messages = []
            systems = [m for m in messages if m.get("role") == "system"]
            if len(systems) > 1:
                self._send_sse(text_stream("TRIM_FAIL_MULTI_SYSTEM"))
            elif systems and "Earlier conversation was trimmed" in systems[0].get("content", ""):
                self._send_sse(text_stream("TRIM_OK"))
            else:
                self._send_sse(text_stream("TRIM_FAIL_NO_NOTICE"))
            return

        if path.startswith("/tool-length/"):
            n = self._count(path)
            if n == 0:
                self._send_sse(text_stream(
                    "先说明一下：\n```edit path=big.c\nint main(void) {\n",
                    finish_reason="length"))
            else:
                self._send_sse(text_stream("TRUNC_RECOVERED"))
            return

        if path.startswith("/tool-ctx/"):
            n = self._count(path)
            if STUB_MARKER in body:
                self._send_sse(text_stream("CTX_STUBBED"))
            elif n >= 10:
                self._send_sse(text_stream("CTX_TOO_MANY"))
            else:
                # 第一条结果很大、后续很小：预算紧张时最旧的大结果会先被打桩
                size = 20000 if n == 0 else 200
                self._send_sse(tool_call_stream(
                    [("call_%d" % n, "big", json.dumps({"size": size}))]))
            return

        if path.startswith("/tool-age/"):
            n = self._count(path)
            if AGE_STUB_MARKER in body:
                self._send_sse(text_stream("AGE_STUBBED"))
            elif n >= 8:
                self._send_sse(text_stream("AGE_NOT_STUBBED"))
            else:
                # 每轮都返回一个足够大的结果：窗口充裕，只有轮龄老化会打桩
                self._send_sse(tool_call_stream(
                    [("call_%d" % n, "big", json.dumps({"size": 6000}))]))
            return

        if path.startswith("/tool-age-read/"):
            n = self._count(path)
            if AGE_STUB_MARKER in body:
                self._send_sse(text_stream("AGE_READ_STUBBED"))
            elif n >= 8:
                self._send_sse(text_stream("AGE_READ_NOT_STUBBED"))
            else:
                # read_file 结果被轮龄老化后，探针侧断言覆盖已丢弃、普通重读可取回正文
                self._send_sse(tool_call_stream(
                    [("call_%d" % n, "read_file",
                      json.dumps({"path": "data.txt"}))]))
            return

        # P1-3：老化桩的摘要要覆盖首行与末行（命令输出错误多在末尾）。
        # 正文里的首尾标记只有进入 digest 时才会以「 … 」连在一起。
        if path.startswith("/tool-age-digest/"):
            n = self._count(path)
            if AGE_STUB_MARKER in body:
                checks = [
                    ("digest_has_head_and_tail",
                     "AGE_HEAD_TOKEN … AGE_TAIL_TOKEN" in body),
                    ("digest_has_line_count", "(3 lines)" in body),
                ]
                self._send_sse(text_stream(verdict("DIGEST", checks)))
            elif n >= 8:
                self._send_sse(text_stream("DIGEST_NOT_STUBBED"))
            else:
                self._send_sse(tool_call_stream(
                    [("call_%d" % n, "big", json.dumps({"size": 6000}))]))
            return

        # C1：滚动压缩。第 6 轮起先做确定性压缩（状态块），第 12 轮起在压缩时
        # 改用一次语义摘要；摘要请求不带工具，压缩后的 system 必须同时有目标和摘要。
        if path.startswith("/tool-c1-compact/"):
            n = self._count(path)
            try:
                payload = json.loads(body)
            except Exception:
                payload = {}
            messages = payload.get("messages", [])
            system_text = messages[0].get("content", "") if messages else ""
            if "handover note" in system_text:
                FLAGS["c1_summary_ok"] = (
                    "C1_GOAL_PROMPT" in body and "blob" in body and "tools" not in payload)
                self._send_sse(text_stream("SUMMARY_TOKEN"))
                return
            if "summary: SUMMARY_TOKEN" in system_text:
                checks = [
                    ("state_has_goal", "goal: C1_GOAL_PROMPT" in system_text),
                    ("state_has_summary", "summary: SUMMARY_TOKEN" in system_text),
                    ("state_has_reuse_hint", "Re-read a file" in system_text),
                    ("state_has_failed_tests", "failed_tests: task_gcd" in system_text),
                    ("summary_request_ok", FLAGS.get("c1_summary_ok", False)),
                ]
                self._send_sse(text_stream(verdict("C1_STATE", checks)))
                return
            if n >= 18:
                self._send_sse(text_stream("C1_TIMEOUT"))
            elif n == 0:
                # 先跑一次失败测试：失败用例名必须进入压缩后的状态块，
                # 否则模型压缩后只能重跑整套测试来重新发现失败项。
                self._send_sse(tool_call_stream(
                    [("call_%d" % n, "run_command", json.dumps({"command": "ctest"}))]))
            else:
                self._send_sse(tool_call_stream(
                    [("call_%d" % n, "blob", json.dumps({"n": n}))]))
            return

        # C1-4：滚动压缩后仍能用原文 patch。先读目标文件，再用大页读取制造上下文压力，
        # 触发压缩；随后要求请求里仍能看到唯一读取标记，并用精确 old_text 提交补丁。
        if path.startswith("/tool-c1-patch/"):
            n = self._count(path)
            try:
                payload = json.loads(body)
            except Exception:
                payload = {}
            messages = payload.get("messages", [])
            system_text = messages[0].get("content", "") if messages else ""
            blob = json.dumps(messages)
            has_state = "HandHammer task state" in system_text
            if FLAGS.get("c1_patch_sent"):
                self._send_sse(text_stream("C1_PATCH_OK"))
                return
            if n == 0:
                self._send_sse(tool_call_stream(
                    [("call_read", "read_file", json.dumps({"path": "src/target.c"}))]))
                return
            if has_state and "UNIQUE_COMPACT_TOKEN_9c21" not in blob:
                self._send_sse(text_stream("C1_PATCH_LOST_CONTEXT"))
                return
            if has_state:
                FLAGS["c1_patch_sent"] = True
                args = json.dumps({"path": "src/target.c",
                                   "patches": [{"old_text": "MARKER_E = 1;",
                                                "new_text": "MARKER_E = 2;"}]})
                self._send_sse(tool_call_stream([("call_patch", "apply_patch", args)]))
                return
            if n >= 10:
                self._send_sse(text_stream("C1_PATCH_NO_COMPACTION"))
                return
            offset = 100 * n
            self._send_sse(tool_call_stream(
                [("call_%d" % n, "read_file",
                  json.dumps({"path": "src/filler.c", "offset": offset, "limit": 100}))]))
            return

        # P1-1：轮数阶梯收敛提示。第 12 轮请求体里应出现 Efficiency checkpoint。
        if path.startswith("/tool-nudge/"):
            if "Efficiency checkpoint" in body:
                self._send_sse(text_stream("NUDGE_OK"))
            else:
                n = self._count(path)
                self._send_sse(tool_call_stream([("call_%d" % n, "noop", "{}")]))
            return

        # P1-2：助手长叙述按轮龄压缩。第 9 轮起较早的正文应带截断标记，
        # 最近一轮正文必须保留。
        if path.startswith("/tool-compact-assistant/"):
            n = self._count(path)
            if n >= 8:
                checks = [
                    ("old_text_compacted", "earlier reasoning truncated" in body),
                    ("recent_text_kept", "ASSIST_KEEP_8" in body),
                ]
                self._send_sse(text_stream(verdict("COMPACT", checks)))
            else:
                text = "ASSIST_KEEP_%d %s" % (n + 1, "assistant padding " * 40)
                self._send_sse(tool_call_stream(
                    [("call_%d" % n, "noop", "{}")], text=text))
            return

        # P1-3/P1-4：整文件复读命中缓存；重复读 3 次后注入收敛提示
        if path.startswith("/tool-whole-file-cache/"):
            n = self._count(path)
            calls = [
                ("read_file", {"path": "data.txt"}),
                ("read_file", {"path": "data.txt", "limit": 400}),
                ("read_file", {"path": "data.txt", "limit": 50}),
            ]
            if n < len(calls):
                name, args = calls[n]
                self._send_sse(tool_call_stream([(
                    "call_%d" % (n + 1), name,
                    json.dumps(args, ensure_ascii=False))]))
            else:
                results = [item[1] for item in tool_results(body)][-3:]
                try:
                    messages = json.loads(body).get("messages", [])
                except Exception:
                    messages = []
                user_texts = [str(m.get("content", "")) for m in messages
                              if m.get("role") == "user"]
                checks = [
                    ("whole_file_alias_hit",
                     results[1].get("cached") is True
                     and results[2].get("cached") is True),
                    ("whole_file_content_kept",
                     "line5" in str(results[2].get("content", ""))),
                    ("repeat_notice_injected",
                     any("Repeat notice" in text for text in user_texts)),
                ]
                self._send_sse(text_stream(verdict("WHOLE_FILE_CACHE", checks)))
            return

        # P3 回归：glob 归一化（"**" 即全部）+ shell 操作符判定（引号内不算）
        # 阶段一补充：字面搜索零命中时的高置信正则自动重试与边界分支。
        if path.startswith("/tool-glob-shell/"):
            n = self._count(path)
            calls = [
                ("list_files", {"pattern": "**"}),
                ("search_text", {"pattern": "needle|absent", "glob": "**"}),
                ("run_command", {"command": 'git log --grep="a|b"', "purpose": "probe"}),
                ("run_command", {"command": "git status | head", "purpose": "probe"}),
                ("search_text", {"pattern": "needle", "glob": "**", "regex": False}),
                ("search_text", {"pattern": "need.*here", "glob": "**"}),
                ("search_text", {"pattern": "[unclosed", "glob": "**", "regex": True}),
                ("search_text", {"pattern": "zzz|yyy", "glob": "**"}),
                ("search_text", {"pattern": "needle()", "glob": "**"}),
            ]
            if n < len(calls):
                name, args = calls[n]
                self._send_sse(tool_call_stream([(
                    "call_%d" % (n + 1), name,
                    json.dumps(args, ensure_ascii=False))]))
            else:
                results = [item[1] for item in tool_results(body)][-9:]
                (listing, auto_search, quoted, piped, literal_search, dot_search,
                 invalid_regex, zero_search, weak_meta_search) = results
                files = listing.get("files", [])
                quoted_error = str(quoted.get("error", ""))
                piped_error = str(piped.get("error", ""))
                checks = [
                    ("glob_star_star_lists_files",
                     any(str(item).endswith("app.txt") for item in files)),
                    ("literal_regex_auto_retry_hit",
                     auto_search.get("count", 0) >= 1
                     and auto_search.get("regex") is True
                     and auto_search.get("regex_inferred") is True
                     and "retried with regex=true" in str(auto_search.get("note", ""))),
                    ("literal_search_without_inference",
                     literal_search.get("count", 0) >= 1
                     and literal_search.get("regex_inferred") is None),
                    ("dot_star_auto_retry_hit",
                     dot_search.get("count", 0) >= 1
                     and dot_search.get("regex_inferred") is True),
                    ("explicit_invalid_regex_rejected",
                     "invalid regular expression" in str(invalid_regex.get("error", ""))),
                    ("regex_retry_empty_explained",
                     zero_search.get("count") == 0
                     and "automatic regex retry both matched nothing"
                         in str(zero_search.get("hint", ""))),
                    ("weak_meta_not_auto_regex",
                     weak_meta_search.get("count") == 0
                     and weak_meta_search.get("regex_inferred") is None
                     and "set \"regex\": true" in str(weak_meta_search.get("hint", ""))),
                    ("quoted_pipe_allowed",
                     "unsupported_token" not in quoted
                     and "shell syntax" not in quoted_error),
                    ("unquoted_pipe_rejected",
                     "shell syntax" in piped_error
                     and piped.get("unsupported_token") == "|"),
                ]
                self._send_sse(text_stream(verdict("GLOB_SHELL", checks)))
            return

        # 阶段二：语义重复统计（参数微调仍算同一目标）与 git_diff 覆盖复用。
        if path.startswith("/tool-semantic-repeat/"):
            n = self._count(path)
            calls = [
                ("git_diff", {"path": "notes.txt", "context_lines": 6, "max_bytes": 30000}),
                ("git_diff", {"path": "notes.txt", "context_lines": 3, "max_bytes": 20000}),
                ("search_text", {"pattern": "repeatmark", "path": "notes.txt", "limit": 10,
                                 "context_lines": 1}),
                ("search_text", {"pattern": "repeatmark", "path": "notes.txt", "limit": 50,
                                 "context_lines": 0}),
                ("read_file", {"path": "notes.txt", "offset": 1, "limit": 5}),
                ("read_file", {"path": "notes.txt", "offset": 2, "limit": 5}),
            ]
            if n < len(calls):
                name, args = calls[n]
                self._send_sse(tool_call_stream([(
                    "call_%d" % (n + 1), name,
                    json.dumps(args, ensure_ascii=False))]))
            else:
                results = [item[1] for item in tool_results(body)][-len(calls):]
                (diff_wide, diff_narrow, search_first, search_second,
                 read_first, read_second) = results
                checks = [
                    ("diff_full_first",
                     diff_wide.get("ok") is True
                     and diff_wide.get("cached") is None
                     and len(str(diff_wide.get("patch", ""))) > 0),
                    ("diff_coverage_reused",
                     diff_narrow.get("cached") is True
                     and diff_narrow.get("coverage_reused") is True
                     and diff_narrow.get("patch") == diff_wide.get("patch")
                     and "context lines" in str(diff_narrow.get("note", ""))),
                    ("search_first_hit", search_first.get("count", 0) >= 1),
                    ("search_second_hit", search_second.get("count", 0) >= 1),
                    ("read_first_has_content",
                     "repeatmark" in str(read_first.get("content", ""))),
                    ("read_second_overlap_stub",
                     read_second.get("unchanged") is True
                     and read_second.get("already_read") is not None),
                ]
                self._send_sse(text_stream(verdict("SEMANTIC_REPEAT", checks)))
            return

        # 挂起→恢复：首轮拖慢触发超时；恢复请求必须同时带上原任务与续跑指令，
        # 否则返回 RESUME_MISSING_HISTORY。
        if path.startswith("/tool-resume/"):
            try:
                if self._count(path) == 0:
                    time.sleep(0.8)
                    self._send_sse(text_stream("TIMEOUT_BASE"))
                elif "RESUME_BASE_PROMPT" in body and "Continue the unfinished task" in body:
                    self._send_sse(text_stream("RESUME_OK"))
                else:
                    self._send_sse(text_stream("RESUME_MISSING_HISTORY"))
            except (BrokenPipeError, ConnectionResetError):
                pass
            return

        # 计划/待办：第 1 轮登记 plan/todo，第 2 轮拖慢触发挂起；
        # 恢复请求必须带上「上次运行的进度」以及未完成项，才算结构化续做。
        if path.startswith("/tool-task-state/"):
            try:
                n = self._count(path)
                if n == 0:
                    self._send_sse(tool_call_stream([(
                        "call_1", "update_task_state",
                        json.dumps({"plan": ["读取配置", "修改代码"],
                                    "todo": [{"text": "读取配置", "status": "done"},
                                             {"text": "修改代码", "status": "doing"},
                                             {"text": "运行测试", "status": "pending"}]},
                                   ensure_ascii=False))]))
                elif n == 1:
                    time.sleep(3.0)
                    self._send_sse(text_stream("TASK_STATE_TIMEOUT"))
                elif n == 2:
                    self._send_sse(text_stream("TASK_STATE_TIMEOUT"))
                elif ("上次运行的进度" in body and "修改代码" in body
                      and "运行测试" in body and "已完成" in body):
                    self._send_sse(text_stream("TASK_STATE_RESUME_OK"))
                else:
                    self._send_sse(text_stream("TASK_STATE_RESUME_MISSING"))
            except (BrokenPipeError, ConnectionResetError):
                pass
            return

        # 总时长到点：拖慢每条回复，让活跃时长闸门在请求在途时触发；
        # 收尾请求同样延迟后返回正文，验证「优雅收尾而非失败」。
        if path.startswith("/tool-total-timeout/"):
            try:
                time.sleep(0.8)
                self._send_sse(text_stream("TOTAL_TIMEOUT_DONE"))
            except (BrokenPipeError, ConnectionResetError):
                pass
            return

        # P1-7：异步工具的并发分组。一轮里一次给出多个调用，
        # 探针侧按启动/结束时间与并发峰值判断「跨组并行 / 同组串行 / 独占串行」。
        if path.startswith("/tool-async-parallel/"):
            if last_role(body) == "tool":
                self._send_sse(text_stream("ASYNC_PARALLEL_DONE"))
            else:
                self._send_sse(tool_call_stream([
                    ("call_1", "slow", json.dumps({"tag": "a", "group": "g1"})),
                    ("call_2", "slow", json.dumps({"tag": "b", "group": "g2"})),
                ]))
            return

        if path.startswith("/tool-async-same-group/"):
            if last_role(body) == "tool":
                self._send_sse(text_stream("ASYNC_SAME_GROUP_DONE"))
            else:
                self._send_sse(tool_call_stream([
                    ("call_1", "slow", json.dumps({"tag": "a", "group": "g1"})),
                    ("call_2", "slow", json.dumps({"tag": "b", "group": "g1"})),
                ]))
            return

        if path.startswith("/tool-async-exclusive/"):
            if last_role(body) == "tool":
                self._send_sse(text_stream("ASYNC_EXCLUSIVE_DONE"))
            else:
                self._send_sse(tool_call_stream([
                    ("call_1", "exclusive", json.dumps({"tag": "a"})),
                    ("call_2", "slow", json.dumps({"tag": "b", "group": "g2"})),
                ]))
            return

        # P1-2：只读命令（git status）必须带 read_only=true，避免清空工具缓存
        if path.startswith("/tool-read-only-cache/"):
            n = self._count(path)
            if n == 0:
                self._send_sse(tool_call_stream([(
                    "call_1", "run_command",
                    json.dumps({"command": "git status"}, ensure_ascii=False))]))
            else:
                results = [item[1] for item in tool_results(body)]
                checks = [
                    ("read_only_command_kept_cache",
                     results[-1].get("read_only") is True),
                ]
                self._send_sse(text_stream(verdict("READ_ONLY_CACHE", checks)))
            return

        # 路径语义：workdir 三类错误 + list_files 文件/目录分流
        if path.startswith("/tool-path-errors/"):
            n = self._count(path)
            calls = [
                ("run_command", {"command": "git status", "workdir": "build-missing"}),
                ("run_command", {"command": "git status", "workdir": "README.md"}),
                ("run_command", {"command": "git status", "workdir": ".."}),
                ("list_files", {"directory": "README.md"}),
                ("list_files", {"kind": "dirs"}),
            ]
            if n < len(calls):
                name, args = calls[n]
                self._send_sse(tool_call_stream([(
                    "call_%d" % (n + 1), name,
                    json.dumps(args, ensure_ascii=False))]))
            else:
                results = [item[1] for item in tool_results(body)]
                missing, as_file, outside, lf_file, lf_dirs = results[-5:]
                checks = [
                    ("workdir_missing",
                     "workdir not found: build-missing" in str(missing.get("error", ""))
                     and "build" in (missing.get("available_directories") or [])),
                    ("workdir_is_file",
                     "workdir is not a directory" in str(as_file.get("error", ""))),
                    ("workdir_outside",
                     "outside the project" in str(outside.get("error", ""))),
                    ("list_files_is_file",
                     "use read_file" in str(lf_file.get("error", ""))),
                    ("list_files_dirs",
                     {"build", "src"}.issubset(set(lf_dirs.get("directories") or []))),
                ]
                self._send_sse(text_stream(verdict("PATH_ERRORS", checks)))
            return

        # run_tests：不存在的构建目录必须报错；0 套测试必须 ok=false + no_tests
        if path.startswith("/tool-run-tests/"):
            n = self._count(path)
            if n == 0:
                self._send_sse(tool_call_stream([(
                    "call_1", "run_tests",
                    json.dumps({"build_dir": "build-missing"}, ensure_ascii=False))]))
            elif n == 1:
                self._send_sse(tool_call_stream([(
                    "call_2", "run_tests",
                    json.dumps({"build_dir": "build"}, ensure_ascii=False))]))
            else:
                results = tool_results(body)
                missing = results[0][1] if len(results) > 0 else {}
                empty = results[1][1] if len(results) > 1 else {}
                checks = [
                    ("missing_dir_not_rejected",
                     "build directory not found" in str(missing.get("error", ""))
                     and "exit_code" not in missing),
                    ("empty_run_not_marked",
                     empty.get("no_tests") is True
                     and empty.get("ok") is False
                     and empty.get("build_dir") == "build"
                     and empty.get("exit_code") == 0),
                ]
                self._send_sse(text_stream(verdict("RUN_TESTS", checks)))
            return

        # 老化后仍能正确 patch：读取 → 改文件（变热）→ 填充轮 → 原子多段失败并回填 → 修正成功
        if path.startswith("/tool-aged-patch/"):
            n = self._count(path)
            if n == 0:
                self._send_sse(tool_call_stream([(
                    "call_1", "read_file",
                    json.dumps({"path": "src/target.c"}, ensure_ascii=False))]))
            elif n == 1:
                self._send_sse(tool_call_stream([(
                    "call_2", "apply_patch",
                    json.dumps({"path": "src/target.c", "patches": [
                        {"old_text": "MARKER_A = 1;", "new_text": "MARKER_A = 2;"},
                        {"old_text": "MARKER_B = 1;", "new_text": "MARKER_B = 2;"},
                    ]}, ensure_ascii=False))]))
            elif n in (2, 3, 4):
                self._send_sse(tool_call_stream([(
                    "call_%d" % (n + 1), "read_file",
                    json.dumps({"path": "src/filler.c"}, ensure_ascii=False))]))
            elif n == 5:
                # 此时 target.c 的读取已超过老化轮龄；热文件读取必须仍保留原文
                if "UNIQUE_READ_TOKEN_7f3a" not in body:
                    self._send_sse(text_stream("AGED_LOST"))
                    return
                self._send_sse(tool_call_stream([(
                    "call_6", "apply_patch",
                    json.dumps({"path": "src/target.c", "patches": [
                        {"old_text": "MARKER_C = 1;", "new_text": "MARKER_C = 2;"},
                        {"old_text": "NO_SUCH_LINE_ANYWHERE", "new_text": "x"},
                    ]}, ensure_ascii=False))]))
            elif n == 6:
                results = tool_results(body)
                patches = [r for name, r in results if name == "apply_patch"]
                failed = patches[-1] if patches else {}
                if not (failed.get("applied") is False
                        and failed.get("failed_index") == 1
                        and failed.get("stale_read") is True
                        and "MARKER_C = 1;" in str(failed.get("current_excerpt", ""))):
                    self._send_sse(text_stream("PATCH_FAIL_FIELDS"))
                    return
                self._send_sse(tool_call_stream([(
                    "call_7", "apply_patch",
                    json.dumps({"path": "src/target.c", "patches": [
                        {"old_text": "MARKER_C = 1;", "new_text": "MARKER_C = 2;"},
                        {"old_text": "MARKER_D = 1;", "new_text": "MARKER_D = 2;"},
                    ]}, ensure_ascii=False))]))
            else:
                results = tool_results(body)
                patches = [r for name, r in results if name == "apply_patch"]
                checks = [
                    ("first_atomic", bool(patches) and patches[0].get("applied") is True),
                    ("failure_reported", len(patches) >= 3
                     and patches[1].get("applied") is False
                     and patches[1].get("failed_index") == 1),
                    ("retry_applied", len(patches) >= 3 and patches[2].get("applied") is True),
                ]
                self._send_sse(text_stream(verdict("PATCH_AGED", checks)))
            return

        # 总时长到点时的提交抑制：先暂存一笔修改，再拖慢后续回复；
        # 探针断言回答虽收尾，但补丁不得写入工作区。
        if path.startswith("/tool-timeout-staged/"):
            n = self._count(path)
            if n == 0:
                self._send_sse(tool_call_stream([(
                    "call_1", "apply_patch",
                    json.dumps({"path": "src/app.c",
                                "old_text": "return 0;",
                                "new_text": "return 42; /* TIMEOUT_STAGED_MARK */",
                                "purpose": "probe timeout suppression"},
                               ensure_ascii=False))]))
            else:
                try:
                    time.sleep(1.5)
                    self._send_sse(text_stream("TIMEOUT_STAGED_DONE"))
                except (BrokenPipeError, ConnectionResetError):
                    pass
            return

        # 暂存 → 读暂存 → 被拒绝的 run_build → 同轮提交 → 读磁盘
        # 每一步的断言都在 mock 侧对着真实工具结果做，最终正文只回一个判定串。
        if path.startswith("/tool-staged/"):
            n = self._count(path)
            if n == 0:
                self._send_sse(tool_call_stream([(
                    "call_1", "apply_patch",
                    json.dumps({"path": "src/app.c",
                                "old_text": "return 0;",
                                "new_text": "return 42; /* STAGED_MARK */",
                                "purpose": "probe staged read"},
                               ensure_ascii=False))]))
            elif n == 1:
                self._send_sse(tool_call_stream([(
                    "call_2", "read_file",
                    json.dumps({"path": "src/app.c"}, ensure_ascii=False))]))
            elif n == 2:
                self._send_sse(tool_call_stream([("call_3", "run_build", "{}")]))
            elif n == 3:
                self._send_sse(tool_call_stream([(
                    "call_4", "commit_edits",
                    json.dumps({"reason": "probe: build needs the patched code"},
                               ensure_ascii=False))]))
            elif n == 4:
                self._send_sse(tool_call_stream([(
                    "call_5", "read_file",
                    json.dumps({"path": "src/app.c"}, ensure_ascii=False))]))
            else:
                results = tool_results(body)
                by_name = {}
                for name, result in results:
                    by_name.setdefault(name, []).append(result)
                patch = (by_name.get("apply_patch") or [{}])[0]
                reads = by_name.get("read_file") or [{}, {}]
                build = (by_name.get("run_build") or [{}])[0]
                commit = (by_name.get("commit_edits") or [{}])[0]
                staged_read, disk_read = reads[0], reads[-1]
                checks = [
                    ("patch_not_staged", patch.get("applied") is True
                     and patch.get("staged") is True),
                    ("read_not_staged", staged_read.get("source") == "staged"
                     and staged_read.get("pending") is True
                     and "STAGED_MARK" in text_of(staged_read)),
                    ("build_not_blocked", "error" in build
                     and "commit_edits" in str(build.get("error"))
                     and "exit_code" not in build),
                    ("commit_not_applied", commit.get("applied") is True
                     and commit.get("files") == ["src/app.c"]),
                    ("read_not_disk", disk_read.get("source") == "disk"
                     and disk_read.get("pending") is False
                     and "STAGED_MARK" in text_of(disk_read)),
                ]
                self._send_sse(text_stream(verdict("STAGED", checks)))
            return

        # 提交后继续打补丁：回答结束时只应再弹一次批量确认
        if path.startswith("/tool-after-commit/"):
            n = self._count(path)
            if n == 0:
                self._send_sse(tool_call_stream([(
                    "call_1", "apply_patch",
                    json.dumps({"path": "src/app.c", "old_text": "return 0;",
                                "new_text": "return 1; /* FIRST_BATCH */"},
                               ensure_ascii=False))]))
            elif n == 1:
                self._send_sse(tool_call_stream([(
                    "call_2", "commit_edits", json.dumps({"reason": "probe: first batch"}))]))
            elif n == 2:
                self._send_sse(tool_call_stream([(
                    "call_3", "apply_patch",
                    json.dumps({"path": "src/extra.c", "old_text": "int extra(void) { return 0; }",
                                "new_text": "int extra(void) { return 7; }"},
                               ensure_ascii=False))]))
            else:
                results = tool_results(body)
                names = [name for name, _ in results]
                checks = [
                    ("commit_missing", names[:2] == ["apply_patch", "commit_edits"]),
                    ("commit_not_applied", results[1][1].get("applied") is True),
                    ("late_patch_not_staged", results[2][1].get("applied") is True
                     and results[2][1].get("staged") is True),
                ]
                self._send_sse(text_stream(verdict("AFTER_COMMIT", checks)))
            return

        # 提交后立刻 run_build：新代码必须真的被编译（用 #error 探针证明）
        if path.startswith("/tool-commit-build/"):
            n = self._count(path)
            if n == 0:
                self._send_sse(tool_call_stream([(
                    "call_1", "apply_patch",
                    json.dumps({"path": "main.c", "old_text": "int main(void)",
                                "new_text": "#error STAGED_BUILD_MARK\nint main(void)"},
                               ensure_ascii=False))]))
            elif n == 1:
                self._send_sse(tool_call_stream([(
                    "call_2", "commit_edits", json.dumps({"reason": "probe: build new code"}))]))
            elif n == 2:
                self._send_sse(tool_call_stream([("call_3", "run_build", "{}")]))
            else:
                results = tool_results(body)
                build = results[-1][1]
                checks = [
                    ("commit_not_applied", results[1][1].get("applied") is True),
                    ("build_blocked", "commit_edits" not in str(build.get("error", ""))),
                    ("build_did_not_compile_new_code",
                     "STAGED_BUILD_MARK" in text_of(build)),
                ]
                self._send_sse(text_stream(verdict("COMMIT_BUILD", checks)))
            return

        # 提交后又被 length 截断：已提交的留下，未提交的丢弃
        if path.startswith("/tool-commit-trunc/"):
            n = self._count(path)
            if n == 0:
                self._send_sse(tool_call_stream([(
                    "call_1", "apply_patch",
                    json.dumps({"path": "src/app.c", "old_text": "return 0;",
                                "new_text": "return 3; /* KEPT_MARK */"},
                               ensure_ascii=False))]))
            elif n == 1:
                self._send_sse(tool_call_stream([(
                    "call_2", "commit_edits", json.dumps({"reason": "probe: keep this batch"}))]))
            elif n == 2:
                self._send_sse(tool_call_stream([(
                    "call_3", "apply_patch",
                    json.dumps({"path": "src/extra.c", "old_text": "int extra(void) { return 0; }",
                                "new_text": "int extra(void) { return 9; } /* DROPPED_MARK */"},
                               ensure_ascii=False))]))
            else:
                self._send_sse(text_stream("TRUNC_TAIL", finish_reason="length"))
            return

        # 提交写入失败：暂存不能丢，错误要回给模型
        if path.startswith("/tool-commit-fail/"):
            n = self._count(path)
            if n == 0:
                self._send_sse(tool_call_stream([(
                    "call_1", "apply_patch",
                    json.dumps({"path": "src/app.c", "old_text": "return 0;",
                                "new_text": "return 5; /* KEPT_AFTER_FAIL */"},
                               ensure_ascii=False))]))
            elif n == 1:
                self._send_sse(tool_call_stream([(
                    "call_2", "commit_edits", json.dumps({"reason": "probe: write fails"}))]))
            else:
                results = tool_results(body)
                commit = results[-1][1]
                checks = [
                    ("commit_reported_applied", commit.get("applied") is False),
                    ("commit_error_lost", "disk write failed" in str(commit.get("error"))),
                    ("staged_dropped", commit.get("staged") is True),
                ]
                self._send_sse(text_stream(verdict("COMMIT_FAIL", checks)))
            return

        # 异常 1 回归：模型把工具调用写成 DSML 正文（DeepSeek 风格残片）。
        # 首轮只回残片，必须被识别为「tool_calls 缺失」并重试，第二轮才是正文。
        if path.startswith("/tool-dsml/"):
            n = self._count(path)
            if n == 0:
                leak = (
                    '<｜｜DSML｜｜tool_calls>\n'
                    '<｜｜DSML｜｜invoke name="exec_command">\n'
                    '<｜｜DSML｜｜parameter name="command" string="true">ls</｜｜DSML｜｜parameter>\n'
                    '</｜｜DSML｜｜invoke>\n'
                    '</｜｜DSML｜｜tool_calls>'
                )
                self._send_sse(text_stream(leak))
            else:
                self._send_sse(text_stream("DSML_RECOVERED"))
            return

        # 异常 1 回归：别称 exec_command 必须归一到已注册的 run_command，而不是报未知工具
        if path.startswith("/tool-alias/"):
            n = self._count(path)
            if n == 0:
                self._send_sse(tool_call_stream([(
                    "call_1", "exec_command",
                    json.dumps({"command": "git status"}, ensure_ascii=False))]))
            else:
                results = tool_results(body)
                checks = [
                    ("alias_executed",
                     bool(results)
                     and results[-1][1].get("ok") is True
                     and "error" not in results[-1][1]),
                ]
                self._send_sse(text_stream(verdict("ALIAS", checks)))
            return

        # 异常 2 回归：offset 每次不同、窗口还重叠的读取，缓存和整文件复读都识别不到，
        # 必须按「同一文件累计读取行数」触发收敛提示。
        if path.startswith("/tool-overlap-read/"):
            n = self._count(path)
            if n < 6:
                offset = 1 + n * 10
                self._send_sse(tool_call_stream([(
                    "call_%d" % (n + 1), "read_file",
                    json.dumps({"path": "data.txt", "offset": offset, "limit": 20},
                               ensure_ascii=False))]))
            else:
                try:
                    messages = json.loads(body).get("messages", [])
                except Exception:
                    messages = []
                injected = any(
                    "Repeat notice" in str(m.get("content", ""))
                    for m in messages if m.get("role") == "user")
                self._send_sse(
                    text_stream("OVERLAP_OK" if injected else "OVERLAP_FAIL"))
            return

        # Provider 级挂起→恢复：先在总时长到点前暂存一笔补丁，挂起后再从快照恢复。
        # 恢复请求必须同时带上原任务与续跑指令；恢复后的 read_file 应看到暂存内容，
        # 证明补丁没有丢。
        if path.startswith("/tool-resume-staged/"):
            resumed = "PROVIDER_RESUME_BASE" in body and "Continue the unfinished task" in body
            n = self._count(path)
            if resumed:
                if last_role(body) == "tool":
                    results = [item[1] for item in tool_results(body)]
                    last = results[-1] if results else {}
                    ok = (last.get("source") == "staged"
                          and last.get("pending") is True
                          and "PROVIDER_RESUME_MARK" in text_of(last))
                    self._send_sse(text_stream("PROVIDER_RESUME_OK" if ok
                                               else "PROVIDER_RESUME_FAIL"))
                else:
                    self._send_sse(tool_call_stream([(
                        "call_resume_read", "read_file",
                        json.dumps({"path": "src/app.c"}, ensure_ascii=False))]))
                return
            if n == 0:
                self._send_sse(tool_call_stream([(
                    "call_1", "read_file",
                    json.dumps({"path": "src/app.c"}, ensure_ascii=False))]))
            elif n == 1:
                self._send_sse(tool_call_stream([(
                    "call_2", "apply_patch",
                    json.dumps({"path": "src/app.c",
                                "old_text": "return 0;",
                                "new_text": "return 42; /* PROVIDER_RESUME_MARK */",
                                "purpose": "probe provider resume"},
                               ensure_ascii=False))]))
            elif n == 2:
                try:
                    time.sleep(2.0)
                    self._send_sse(text_stream("PROVIDER_BASE_DONE"))
                except (BrokenPipeError, ConnectionResetError):
                    pass
            else:
                self._send_sse(text_stream("PROVIDER_BASE_FINAL"))
            return

        # 预算续期：轮数到点后确认「继续」，总时长应重新给满。
        # 每轮拖 0.3s，前三轮约 0.9s 逼近 1.2s 总时长；续期不重置的话
        # 后续轮次就会到点并改走收尾请求（Do not call any more tools）。
        if path.startswith("/tool-budget/"):
            if "Do not call any more tools" in body:
                self._send_sse(text_stream("BUDGET_FINALIZED"))
                return
            n = self._count(path)
            if n >= 5:
                self._send_sse(text_stream("BUDGET_OK"))
                return
            try:
                time.sleep(0.3)
                self._send_sse(tool_call_stream([("call_%d" % n, "noop", "{}")]))
            except (BrokenPipeError, ConnectionResetError):
                pass
            return

        # 预算续期：超过推荐追加次数后仍必须由用户决定，不能自动收尾。
        # 每轮上报 1M prompt tokens，强制每轮都触顶；第 6 轮返回最终回答。
        if path.startswith("/tool-budget-extend/"):
            if "Do not call any more tools" in body:
                self._send_sse(text_stream("BUDGET_EXT_FINALIZED"))
                return
            n = self._count(path)
            if n >= 5:
                self._send_sse(text_stream("BUDGET_EXT_OK", usage=(1000000, 10)))
                return
            try:
                self._send_sse(tool_call_stream([("call_%d" % n, "noop", "{}")],
                                                usage=(1000000, 10)))
            except (BrokenPipeError, ConnectionResetError):
                pass
            return

        # 审批等待：确认框挂起期间活跃计时应暂停，不能触发总时长收尾
        if path.startswith("/tool-approval/"):
            if "Do not call any more tools" in body:
                self._send_sse(text_stream("APPROVAL_FINALIZED"))
            elif last_role(body) == "tool":
                self._send_sse(text_stream("APPROVAL_OK"))
            else:
                self._send_sse(tool_call_stream([("call_1", "hold_approval", "{}")]))
            return

        # 长工具：单个工具执行时间超过总时长，应在批次边界挂起并保留结果
        if path.startswith("/tool-long-tool/"):
            if "Do not call any more tools" in body:
                ok = "BUILD_DONE" in body and "exit_code" in body
                self._send_sse(text_stream("LONG_TOOL_OK" if ok
                                           else "LONG_TOOL_MISSING_RESULT"))
            elif last_role(body) == "tool":
                self._send_sse(text_stream("LONG_TOOL_UNEXPECTED"))
            else:
                self._send_sse(tool_call_stream([("call_1", "long_build", "{}")]))
            return

        # 未知路径：按普通正文回复，便于排查
        self._send_sse(text_stream("UNKNOWN_SCENARIO"))


def main():
    server = ThreadingHTTPServer(("127.0.0.1", PORT), Handler)
    sys.stderr.write("agent-loop mock listening on %d\n" % PORT)
    sys.stderr.flush()
    server.serve_forever()


if __name__ == "__main__":
    main()
