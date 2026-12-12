#!/usr/bin/env python3
# Copyright 2026 Ji Ang
# SPDX-License-Identifier: Apache-2.0
"""检查源码里的 tr() 字符串在每份 .ts 中都有对应条目。

只比对“有没有”这一件事，不比对译文好坏：
  * lrelease 的 unfinished 计数不会暴露“条目根本不存在”，
    tr() 查不到时会静默回退成源串（英文），必须在切语言时才看得出来。
  * 这里按 context（类名）逐条核对，所以改 source 字符串后
    忘记同步 .ts 的情况能直接报出来。

用法：python3 scripts/check-translations.py
退出码：0 全部存在；1 有缺失。
"""

from __future__ import annotations

import os
import re
import sys
import xml.etree.ElementTree as ET

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC_DIR = os.path.join(ROOT, "src")
TS_DIR = os.path.join(ROOT, "translations")

# tr("src") / tr("src", "disambiguation")
# src/comment 可能是多段相邻字面量（编译器会拼接，lupdate 也按拼接后的整串处理）。
_STRING = r'"(?:[^"\\]|\\.)*"'
_STRING_SEQ = _STRING + r'(?:\s*' + _STRING + r')*'
TR_RE = re.compile(
    r'(?:(?P<qual>[A-Za-z_]\w*)::)?\btr\(\s*(?P<src>' + _STRING_SEQ + r')'
    r'(?:\s*,\s*(?P<comment>' + _STRING_SEQ + r'))?\s*[,)]')
# QCoreApplication::translate("ctx", "src"[, "disambiguation"])
TRANSLATE_RE = re.compile(
    r'\btranslate\(\s*(?P<context>' + _STRING_SEQ + r')\s*,\s*'
    r'(?P<src>' + _STRING_SEQ + r')'
    r'(?:\s*,\s*(?P<comment>' + _STRING_SEQ + r'))?\s*[,)]')
# 函数定义的限定名：void MainWindow::navigateBack(...) / Foo::Foo(...) / Foo::~Foo(...)
QUALIFIED_FUNC_RE = re.compile(r'\b([A-Za-z_]\w*)::~?([A-Za-z_]\w*)\s*\(')
_STRING_LIT_RE = re.compile(r'"((?:[^"\\]|\\.)*)"')
# 参数表右括号之后允许出现的内容（const/noexcept、尾置返回类型、构造初始化列表）
_FUNC_TAIL_RE = re.compile(
    r'\s*(?:(?:const|noexcept|override|final)\b\s*|->[^;{}]*|:\s*[^;{}]*)?\s*')


def unescape(text: str) -> str:
    """还原 C++ 字符串字面量里的转义，与 lupdate 的结果对齐。"""
    out = []
    i = 0
    while i < len(text):
        ch = text[i]
        if ch == "\\" and i + 1 < len(text):
            nxt = text[i + 1]
            out.append({"n": "\n", "t": "\t", "r": "\r", '"': '"', "\\": "\\"}.get(nxt, nxt))
            i += 2
            continue
        out.append(ch)
        i += 1
    return "".join(out)


def merge_literals(sequence: str) -> str:
    """把相邻字面量拼成编译器最终看到的整串（"a" "b" -> "ab"）。"""
    return "".join(unescape(m.group(1)) for m in _STRING_LIT_RE.finditer(sequence))


def skip_literal(text: str, start: int) -> int:
    """跳过从 start 处引号开始的字符串/字符字面量，返回结束后的位置。"""
    quote = text[start]
    i = start + 1
    while i < len(text):
        ch = text[i]
        if ch == "\\":
            i += 2
            continue
        if ch == quote:
            return i + 1
        i += 1
    return len(text)


def matching_paren(text: str, open_pos: int) -> int:
    """返回与 open_pos 处 '(' 匹配的 ')' 下标；找不到返回 -1。"""
    depth = 0
    i = open_pos
    while i < len(text):
        ch = text[i]
        if ch in "\"'":
            i = skip_literal(text, i)
            continue
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
            if depth == 0:
                return i
        i += 1
    return -1


def function_context(header: str) -> str:
    """判断函数头是否为 Class::method(...) 定义，是则返回类名作为 context。"""
    for match in QUALIFIED_FUNC_RE.finditer(header):
        close = matching_paren(header, match.end() - 1)
        if close < 0:
            continue
        # 右括号后只允许 const/noexcept、尾置返回类型、构造初始化列表；
        # 形如 if (Foo::check(x)) 的调用会剩下一个 ')'，在这里被排除
        if not _FUNC_TAIL_RE.fullmatch(header[close + 1:]):
            continue
        return match.group(1)
    return ""


def function_spans(text: str) -> list[tuple[int, int, str]]:
    """扫描花括号，返回 [(函数体起点, 终点, 类名)]。

    只记录 Class::method(...) 形式的定义；lambda、if/for 块等不计入，
    取 context 时向上找最近的函数体，lambda 里的 tr() 仍归属所在类。
    """
    spans: list[tuple[int, int, str]] = []
    stack: list[tuple[int, str]] = []
    boundary = 0  # 上一个 ; { } 之后的位置，也就是当前函数头的起点
    i = 0
    while i < len(text):
        ch = text[i]
        if ch == '"' or (ch == "'" and (i == 0 or not text[i - 1].isalnum())):
            i = skip_literal(text, i)
            continue
        if ch == "/" and i + 1 < len(text):
            nxt = text[i + 1]
            if nxt == "/":
                end = text.find("\n", i)
                i = len(text) if end < 0 else end
                continue
            if nxt == "*":
                end = text.find("*/", i + 2)
                i = len(text) if end < 0 else end + 2
                continue
        if ch == "{":
            stack.append((i, function_context(text[boundary:i])))
            i += 1
            boundary = i
            continue
        if ch == "}":
            if stack:
                start, context = stack.pop()
                if context:
                    spans.append((start, i + 1, context))
            i += 1
            boundary = i
            continue
        if ch == ";":
            boundary = i + 1
        i += 1
    return spans


def load_ts(path: str) -> set[tuple[str, str, str]]:
    """返回 {(context, source, comment)}。"""
    keys: set[tuple[str, str, str]] = set()
    root = ET.parse(path).getroot()
    for ctx in root.findall("context"):
        name = ctx.findtext("name") or ""
        for msg in ctx.findall("message"):
            source = msg.findtext("source") or ""
            comment = msg.findtext("comment") or ""
            translation = msg.find("translation")
            # obsolete / vanished 条目运行时不生效，不能算存在
            if translation is not None and translation.get("type") in ("obsolete", "vanished"):
                continue
            keys.add((name, source, comment))
    return keys


def scan_cpp(path: str) -> list[tuple[int, str, str, str]]:
    """返回 [(line, context, source, comment)]。"""
    with open(path, encoding="utf-8", errors="replace") as handle:
        text = handle.read()

    # 按真实函数体范围判定 context：带返回类型的定义（void Foo::bar()）
    # 不再因为“行首不是 Class::”而丢掉类名。
    spans = function_spans(text)

    def context_at(offset: int) -> str:
        found = ""
        found_start = -1
        for start, end, name in spans:
            if start <= offset < end and start > found_start:
                found = name
                found_start = start
        return found

    hits: list[tuple[int, str, str, str]] = []
    for match in TRANSLATE_RE.finditer(text):
        line = text.count("\n", 0, match.start()) + 1
        hits.append((line, merge_literals(match.group("context")),
                     merge_literals(match.group("src")),
                     merge_literals(match.group("comment") or "")))
    for match in TR_RE.finditer(text):
        line = text.count("\n", 0, match.start()) + 1
        # QObject::tr() 这类显式限定名本身就是 context；裸 tr() 才看所在类
        context = match.group("qual") or context_at(match.start())
        hits.append((line, context, merge_literals(match.group("src")),
                     merge_literals(match.group("comment") or "")))
    return hits


def main() -> int:
    ts_files = sorted(
        os.path.join(TS_DIR, name)
        for name in os.listdir(TS_DIR)
        if name.endswith(".ts")
    )
    if not ts_files:
        print("translations/ 下没有 .ts 文件")
        return 1

    catalogs = {os.path.basename(p): load_ts(p) for p in ts_files}

    cpp_files = sorted(
        os.path.join(SRC_DIR, name)
        for name in os.listdir(SRC_DIR)
        if name.endswith((".cpp", ".h"))
    )

    missing = 0
    checked = 0
    for cpp in cpp_files:
        for line, context, source, comment in scan_cpp(cpp):
            checked += 1
            for name, keys in catalogs.items():
                if (context, source, comment) in keys:
                    continue
                missing += 1
                print(f"{name}: {os.path.relpath(cpp, ROOT)}:{line} "
                      f"[{context}] {source!r}")
                if comment:
                    print(f"    注释（disambiguation）：{comment!r}")

    print(f"\n已检查 {checked} 处 tr()/translate()，"
          f"缺失 {missing} 条（共 {len(catalogs)} 份 .ts）")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())