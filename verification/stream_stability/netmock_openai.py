#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""OpenAI 兼容接口的本地 mock 服务（带网络抖动、随机分片与故障场景）。

面向两类验证：
  A. 稳定性：按 **任意字节边界** 切分响应（会切在 `data:` 行中间、JSON 中间，
     甚至 UTF-8 多字节字符中间），分片间加随机延迟，每轮切分方案不同；
  B. 故障场景：用不同的 URL 前缀触发，验证客户端的容错行为。

场景路由（POST 路径前缀）：
  /v1/...           正常流式回复（稳定性用例）
  /idle/...         先发少量数据，然后**长时间不再发送**（半死连接）
  ...

用法：python3 netmock_openai.py [端口]，默认 8896。
"""
import json
import random
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8896

# 回复正文按 delta 组织，其中 ```edit 代码块会被拆到多个 delta 里
DELTAS = [
    "",  # 仅 role 的空 delta
    "已为你改写 demo.c，并新增一个工具文件。\n\n",
    "```edit path=demo.c\n",
    "#include <stdio.h>\n",
    "int main(void) {\n",
    "    puts(\"hello\");\n",
    "    return 0;\n",
    "}\n",
    "```\n",
    "\n另外新增：\n",
    "```edit path=src/util.c\nint add(int a, int b) { return a + b; }\n```edit end\n",
    "",
]

# 随机分片与延迟参数（可调）
FRAG_MIN, FRAG_MAX = 6, 72          # 每个 TCP 分片的字节数
DELAY_MIN, DELAY_MAX = 0.002, 0.030  # 分片之间的随机延迟（秒）

IDLE_STALL_SEC = 6  # /idle/ 场景：发完数据后停发多久
BULK_CHUNK = 64 * 1024  # 超大响应场景的写出块大小

# 各故障路径的请求计数（验证重试行为的场景需要「第 N 次才成功」）
ATTEMPTS = {}


def sse_event(obj):
    return b"data: " + json.dumps(obj, ensure_ascii=False).encode("utf-8") + b"\n\n"


def content_event(text, finish_reason=None):
    return sse_event({
        "id": "chatcmpl-mock", "object": "chat.completion.chunk", "model": "mock-model",
        "choices": [{"index": 0, "delta": {"content": text}, "finish_reason": finish_reason}],
    })


def build_stream(deltas=DELTAS, finish_reason="stop"):
    """拼出完整的 SSE 字节流（与切分无关，切分在发送阶段做）。"""
    raw = b""
    last = len(deltas) - 1
    for i, text in enumerate(deltas):
        if i == 0:
            delta = {"role": "assistant", "content": ""}
        elif i == last:
            delta = {}
        else:
            delta = {"content": text}
        raw += sse_event({
            "id": "chatcmpl-mock", "object": "chat.completion.chunk", "model": "mock-model",
            "choices": [{"index": 0, "delta": delta,
                         "finish_reason": finish_reason if i == last else None}],
        })
    raw += b"data: [DONE]\n\n"
    return raw


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def _start_sse(self):
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Cache-Control", "no-cache")
        self.send_header("Connection", "close")
        self.end_headers()

    def _plain_json(self, status, obj, extra_headers=None):
        payload = json.dumps(obj).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        for key, value in (extra_headers or {}).items():
            self.send_header(key, value)
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def _count(self, path):
        n = ATTEMPTS.get(path, 0)
        ATTEMPTS[path] = n + 1
        return n

    def _normal_stream(self):
        self._start_sse()
        self._write_fragmented(build_stream())
        self.close_connection = True

    def _write_fragmented(self, raw):
        """按随机字节边界写出；客户端提前断开时返回 False。"""
        sent = 0
        fragments = 0
        while sent < len(raw):
            size = random.randint(FRAG_MIN, FRAG_MAX)
            try:
                self.wfile.write(raw[sent:sent + size])
                self.wfile.flush()
            except (BrokenPipeError, ConnectionResetError):
                sys.stderr.write("abort: client closed after %d/%d bytes\n"
                                 % (sent, len(raw)))
                sys.stderr.flush()
                return False
            sent += size
            fragments += 1
            time.sleep(random.uniform(DELAY_MIN, DELAY_MAX))
        sys.stderr.write("round: %d bytes in %d fragments\n" % (len(raw), fragments))
        sys.stderr.flush()
        return True

    def _write_bulk(self, raw):
        """按大块快速写出（用于超大响应场景，避免逐字节限速把测试拖慢）。"""
        sent = 0
        while sent < len(raw):
            try:
                self.wfile.write(raw[sent:sent + BULK_CHUNK])
                self.wfile.flush()
            except (BrokenPipeError, ConnectionResetError):
                sys.stderr.write("abort: client closed after %d/%d bytes\n"
                                 % (sent, len(raw)))
                sys.stderr.flush()
                return False
            sent += BULK_CHUNK
        sys.stderr.write("bulk: %d bytes written\n" % len(raw))
        sys.stderr.flush()
        return True

    def do_POST(self):
        length = int(self.headers.get("Content-Length", 0))
        body = self.rfile.read(length).decode("utf-8", "replace")
        path = self.path

        # 非流式：直接用普通 JSON 响应
        if '"stream":true' not in body.replace(" ", ""):
            payload = json.dumps({
                "choices": [{"message": {"role": "assistant", "content": "Non-stream reply"}}]
            }).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)
            return

        # 场景：前 2 次返回 503，之后成功（验证可重试故障最终恢复）
        if path.startswith("/fail503-2/"):
            if self._count(path) < 2:
                self._plain_json(503, {"error": {"message": "mock upstream unavailable",
                                                 "type": "server_error"}})
                return
            self._normal_stream()
            return

        # 场景：始终返回 400（请求本身有问题，不应重试）
        if path.startswith("/fail400/"):
            self._plain_json(400, {"error": {"message": "mock bad request",
                                             "type": "invalid_request_error"}})
            return

        # 场景：首次返回 429 并带 Retry-After，之后成功（验证退避遵循服务端指示）
        if path.startswith("/ratelimit-once/"):
            if self._count(path) < 1:
                self._plain_json(429, {"error": {"message": "mock rate limited",
                                                 "type": "rate_limit_error"}},
                                 {"Retry-After": "1"})
                return
            self._normal_stream()
            return

        # 场景：发完少量数据后长时间停发（模拟半死连接）
        if path.startswith("/idle/"):
            self._start_sse()
            self._write_fragmented(build_stream(["", "第一段内容。", "第二段内容。", ""]))
            time.sleep(IDLE_STALL_SEC)  # 保持连接但不再发送任何字节
            self.close_connection = True
            return

        # 场景：HTTP 200 的 SSE 流中夹带 error 事件（其后正常收尾）
        if path.startswith("/streamerror/"):
            self._start_sse()
            raw = (content_event("正常内容。")
                   + sse_event({"error": {"message": "mock mid-stream failure",
                                          "type": "server_error"}})
                   + b"data: [DONE]\n\n")
            self._write_fragmented(raw)
            self.close_connection = True
            return

        # 场景：error 事件之后**继续推流**，验证客户端会立刻收线
        if path.startswith("/streamerror-more/"):
            self._start_sse()
            head = (content_event("正常内容。")
                    + sse_event({"error": {"message": "mock mid-stream failure",
                                           "type": "server_error"}}))
            tail = (content_event("错误之后的内容不应出现。")
                    + b"data: [DONE]\n\n")
            self._write_fragmented(head)
            time.sleep(0.5)  # 留出时间让客户端收线，使 RST 先到达
            self._write_fragmented(tail)
            self.close_connection = True
            return

        # 场景：正常流，但以 finish_reason=length 收尾（回答被长度上限截断）
        if path.startswith("/truncated/"):
            self._start_sse()
            self._write_fragmented(build_stream(finish_reason="length"))
            self.close_connection = True
            return

        # 场景：一直推流却始终没有换行（不是合法 SSE），验证客户端不会被残行缓冲撑爆
        if path.startswith("/oversize-line/"):
            self._start_sse()
            self._write_bulk(b"data: " + b"A" * (6 * 1024 * 1024))
            self.close_connection = True
            return

        # 场景：正文总量超过上限，验证累积的助手正文同样有上限
        if path.startswith("/oversize-answer/"):
            self._start_sse()
            event = content_event("A" * 4096)
            self._write_bulk(event * 4400)  # 约 17 MB，超过 16 MB 上限
            self.close_connection = True
            return

        # 默认：正常流式回复（稳定性用例）
        self._start_sse()
        self._write_fragmented(build_stream())
        self.close_connection = True


if __name__ == "__main__":
    sys.stderr.write("netmock openai on 127.0.0.1:%d\n" % PORT)
    sys.stderr.flush()
    ThreadingHTTPServer(("127.0.0.1", PORT), Handler).serve_forever()
