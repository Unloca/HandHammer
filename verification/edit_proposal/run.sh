#!/usr/bin/env bash
# 验证整文件改写围栏的解析规则：
#   1. 显式结束标记「```edit end」优先，内容可包含成对的 ``` 代码围栏；
#   2. 无标记时回退到旧格式（单独成行的 ``` 收尾）；
#   3. 未闭合块、行内示例、行数边界与 CRLF 的处理。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT/build/edit-proposal-probe}"

cmake -S "$ROOT" -B "$BUILD_DIR" -DHANDHAMMER_BUILD_EDIT_PROPOSAL_PROBE=ON
cmake --build "$BUILD_DIR" --target edit_proposal_probe -j"$(nproc)"
"$BUILD_DIR/edit_proposal_probe"
