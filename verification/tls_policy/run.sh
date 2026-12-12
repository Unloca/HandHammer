#!/usr/bin/env bash
# 复现并验证 TLS 策略：
#   1. 非回环 http 地址必须被拒绝，回环地址仍可用；
#   2. 显式 CA 列表不受 SSL_CERT_FILE/SSL_CERT_DIR 影响；
#   3. TOFU 公钥固定：首次学习、命中放行、不一致拒绝。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT/build/tls-policy-probe}"
FIXTURES="$ROOT/verification/tls_policy/fixtures"

cmake -S "$ROOT" -B "$BUILD_DIR" -DHANDHAMMER_BUILD_TLS_POLICY_PROBE=ON
cmake --build "$BUILD_DIR" --target tls_policy_probe -j"$(nproc)"

# 故意把 OpenSSL 的信任库环境变量指向攻击者 CA：探针必须忽略它。
SSL_CERT_FILE="$FIXTURES/rogue-ca.crt" \
SSL_CERT_DIR="$FIXTURES" \
"$BUILD_DIR/tls_policy_probe"
