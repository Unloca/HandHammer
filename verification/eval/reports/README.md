# eval 报告目录

本目录存放 `verification/eval/` 的运行产物（`eval_runner` 输出的 JSON）。文件名格式：

```
<日期>-<模型>-<场景>[-c1|-noc1][-<窗口>].json
```

- `c1` / `noc1`：是否启用 C1 滚动压缩（`AgentLoop` 的 `compactHistoryRolling`）。
- `128k` / `16k` / `16k-hard`：`--context-window` 设置；`16k-hard` 只跑 8 条 `hard_*` 任务。
- `long-v3`：使用最终代码（含老化回归修复）复测的长程任务集。

## C1 滚动压缩 A/B 明细（2026-12-04，qianwen/deepseek-v4.1-flash）

> 数据自 `archive/成本优化任务清单.md` C1-4 迁出，作为历史记录保留；清单只保留结论。

| # | 场景 | 通过率 C1 vs 无 C1 | tokens/task | 轮数 | 压缩次数 |
|---|---|---|---|---|---|
| 1 | 128k 全量 18 | 17/18 vs 16/18 | 74800 vs 75419（-0.8%） | — | 0（默认窗口下不触发，差异属模型随机性） |
| 2 | 16k hard 8（强制小窗口） | 8/8 vs 8/8 | 96096 vs 85707（**+12.1%**） | 11.75 vs 10.75 | 9 |
| 3 | 调参后复测 16k hard<br>（阈值 60%→80%、保留轮次 3→2、digest 预算 1200→600） | 8/8 vs 8/8 | 90029 vs 88600（+1.6%） | 11.38 vs 10.75 | 8 |
| 4 | 长程集 16k v1<br>（3 条 × 5–6 缺陷，22–41 轮） | **2/3 vs 3/3** | 312340 vs 221242（**+41.2%**） | 29.67 vs 20.67 | 16 |
| 5 | 长程集 v2（重构保留策略，证据仍从消息扫描） | 3/3 vs 3/3 | 247237 vs 272914（-9.4%） | 23.67 vs 24.67（-4.1%） | — |
| 6 | 长程集 v3（修复老化回归后，最终代码） | 3/3 vs 3/3 | 244855 vs 344516（**-28.9%**） | 25.33 vs 29.00（-12.6%） | 13 |

### 结论

- **门槛达成**：v3 tokens/task -28.9%，通过率 3/3 持平。C1 保持默认开启。
- 收益集中在多文件长任务：`long_fix_five` -39.6%、`long_fix_mixed` -49.9%。
- 单文件密集修复 `long_fix_six` 反弹 38.5%（压缩后重读），需用 C5 分档继续观察。
- 第 2、4 行说明：**未调参/未修回归前 C1 是负收益**，且长程集曾导致通过率下降。任何 C1 参数改动都必须重跑长程集 A/B 才能上线。

### 报告文件对照

| # | C1 | 无 C1 |
|---|---|---|
| 1 | `2026-12-04-qianwen-deepseek-v4.1-flash-ab-c1-128k.json` | `2026-12-04-qianwen-deepseek-v4.1-flash-ab-noc1-128k.json` |
| 2 | `2026-12-04-qianwen-deepseek-v4.1-flash-ab-c1-16k-hard.json` | `2026-12-04-qianwen-deepseek-v4.1-flash-ab-noc1-16k-hard.json` |
| 3 | `2026-12-04-qianwen-deepseek-v4.1-flash-tuned-c1-16k-hard.json` | `2026-12-04-qianwen-deepseek-v4.1-flash-tuned-noc1-16k-hard.json` |
| 4 | `2026-12-04-qianwen-deepseek-v4.1-flash-long-c1-16k.json` | `2026-12-04-qianwen-deepseek-v4.1-flash-long-noc1-16k.json` |
| 6 | `2026-12-04-qianwen-deepseek-v4.1-flash-long-v3-c1-16k.json` | `2026-12-04-qianwen-deepseek-v4.1-flash-long-v3-noc1-16k.json` |

基线：`2026-12-02-deepseek-flash.json`（10 条）、`2026-12-02-deepseek-flash-18.json`（18 条）。
第 5 行（v2）报告未单独归档，数据见提交 `f76019f`。

## C4-1 暂存即校验（2026-12-04，qianwen/deepseek-v4.1-flash）

| 场景 | 通过 | tokens/task | 轮数 | 校验 调用/失败/修正 |
|---|---|---|---|---|
| smoke 开启 `patchVerify` | 1/1 | 91415 | 12 | 1/0/0 |
| smoke 关闭（`--no-patch-verify`） | 1/1 | 65909 | 9 | 0/0/0 |
| 长程 v3 开启（对照 C1 基线） | 3/3 vs 3/3 | **195257 vs 244855（-20.3%）** | **19.67 vs 25.33（-22.3%）** | 12/0/0 |

### 结论

- 机制生效：每次暂存 C/C++ 文件后自动 `-fsyntax-only`，结果合并且不影响落盘；基础设施失败只标 `verify_skipped`，不阻断。
- **本轮 12 次校验 0 失败**，长程降幅不能归因于 C4，主要是运行方差；C4 的价值是零回归、开销可忽略，并让后续 patch 失败率可度量。
- smoke 为单任务，轮数/token 差异同样属方差，仅用于验证开关与埋点通路。

| 场景 | 报告 |
|---|---|
| smoke 开启 | `2026-12-04-qianwen-deepseek-v4.1-flash-c4-smoke-verify.json` |
| smoke 关闭 | `2026-12-04-qianwen-deepseek-v4.1-flash-c4-smoke-noverify.json` |
| 长程 v3 开启 | `2026-12-04-qianwen-deepseek-v4.1-flash-long-v3-c4-16k.json` |
## C5-4 结构化跨文件任务（2026-12-05）

新增 5 条 `xfile_*` 任务，均在 `fixtures/lab` 的 `contacts`/`reporting` 模块上制造跨文件不一致，要求模型在头文件、实现与消费方之间恢复一致：

| 任务 | 类型/难度 | 跨文件改动 |
|---|---|---|
| `xfile_rename_phone` | implement/medium | 函数重命名（header + impl + consumer） |
| `xfile_field_rename` | implement/medium | 结构体字段重命名（header + impl + consumer） |
| `xfile_return_type` | implement/hard | 返回类型变更（header + impl + consumer） |
| `xfile_api_rename_consumer` | implement/medium | 公共 API 重命名（header + impl，消费方/测试仍用旧名） |
| `xfile_config_constant` | implement/medium | 共享常量重命名（config + text，consumer 未同步） |

全部 26 条任务（10 `task_*` + 8 `hard_*` + 3 `long_*` + 5 `xfile_*`）已带 `type`（debug/implement）与 `difficulty`（easy/medium/hard）标签；`eval_runner` 报告新增 `by_type` / `by_difficulty` 聚合（total/passed/avg_prompt_tokens/avg_rounds/avg_cache_hit_pct）。只读类样本尚未覆盖（当前 oracle 只支持"构建 + ctest"补丁型任务）。
