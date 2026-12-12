# 变更说明：patch 暂存后自动语法校验（C4-1）

日期：2026-12-04

## 概要

- `apply_patch` / `create_file` 暂存 C/C++ 文件后立即做 `-fsyntax-only` 校验，复用
  `Diagnostics::check` 的 staged overlay，校验的是内存暂存内容而非磁盘旧文件。
- 校验失败时把 `file:line`、错误码、前 5 行诊断并入 patch 结果，提示模型当轮修正；
  无编译器、超时等基础设施问题只标 `verify_skipped`，不阻断补丁暂存。
- 新增设置项 `http.patchVerify`（默认开启，设置对话框可关闭，`QSettings` 持久化）；
  run JSON 新增 `patch_verify_calls` / `patch_verify_failures` / `patch_verify_fixes`。
- `eval_runner run` 新增 `--no-patch-verify` 用于 A/B 对照（仅 direct 模式）。
- 新增专项探针 `patch_verify_probe` 与 CMake 选项 `HANDHAMMER_BUILD_PATCH_VERIFY_PROBE`。
- 实测长程 v3 集 3/3 通过，195257 tokens/task / 19.7 轮（C1 基线 244855 / 25.3）；
  本轮 12 次校验 0 失败，降幅主要来自运行方差，C4 本身零回归、开销可忽略。

---

# 变更说明：统一「AI 后端」文案，工具栏新增自动换行

日期：2026-12-02

## 概要

- 用户可见的「AI 来源」统一改为「AI 后端」：面板标签、会话提示（`AI 后端：…`、
  `已切换 AI 后端：…`）与状态栏提示；同步更新中/英/西/葡翻译与回归探针。
- 工具栏在「跳转」旁新增「自动换行」按钮，与「视图」菜单共用同一可勾选动作，
  快捷键 `Alt+Z`；仅在文本编辑器标签页可用，十六进制/图片标签页灰显。
- AI 面板原「管理模型」与「设置」两个按钮合并为一个按当前后端分发的按钮：
  TRAE CLI 后端显示「TRAE CLI 设置」，API 后端显示「管理模型」，不再出现禁用按钮。
- 工具栏改为流式布局：窗口变窄时控件自动折成多行，不再把尾部动作收进右侧
  `>>` 溢出菜单；窗口变宽后自动收回一行。
- 会话里的来源分界线改为延迟合并：切换后不立即写，等下一次请求时按「上次请求
  使用的来源 → 本次来源」写一条；来回切换但净变化为零时一条都不写。
- 「清理切换提示」同时识别旧版 `AI 来源：…` 与当前 `AI 后端：…` 首问标记。
- AgentLoop 新增工具结果「按轮龄老化」：保留最近两轮原文，更早且超过 400 token
  的结果替换成带 `tool`/`target` 的短桩，不再等单次窗口溢出才裁剪；收尾请求跳过
  老化，避免最终摘要丢失依据。新增 `tool-age` mock 场景回归。

---

# 变更说明：libclang 最低版本升至 14，索引 `-std` 可配置

日期：2026-11-26

## 概要

- 最低要求 LLVM/libclang 14（原先无下限、`llvm-10` 兜底）。低于 14 时 CMake 直接
  `FATAL_ERROR` 并给出安装提示；无法从路径推断版本时告警。
  - 依据：Qt6 已排除 Ubuntu 20.04（无 Qt6），而 22.04 官方源自带 LLVM 14，
    因此 `llvm-10` 兜底实际是死代码。
- 符号索引解析 C++ 源文件的 `-std` 由硬编码 `c++14` 改为可配置
  `HANDHAMMER_INDEX_CXX_STANDARD`（默认 `17`，可选 `14/17/20/23`）。
  C++17 的命名空间嵌套定义、结构化绑定、`if constexpr`、inline 变量不再是语法错误。
- `ClangIndex` 在运行期解析 `clang_getClangVersion()`，主版本低于 14 时告警一次，
  避免旧 libclang 静默丢符号。
- `NOTICE` 补充 libclang/libLLVM 最低版本与同版本约束；`MIGRATION.md` 补最低版本
  与 `-DHANDHAMMER_INDEX_CXX_STANDARD` 说明。

## 验证

- 本机 LLVM 14：`cmake` 正确识别 `/usr/lib/llvm-14`，全量 21 套 ctest 通过。
- `build/compile_commands.json` 已确认 `-DHANDHAMMER_INDEX_CXX_STANDARD=17` 传入
  `ClangIndex.cpp`。

---

# 变更说明：AI 来源变更记入会话，并新增 14 场景探针

日期：2026-11-26

## 概要

- 会话记录新增两种来源分界线（`notice` 角色，不回放给模型）：
  - 空会话第一问前写一条 `AI 来源：<来源>`，事后可确认当时用的是哪个后端/模型；
  - 会话已有对话后，来源或模型发生变化时写 `已切换 AI 来源：<原> → <新>`；
    同一来源重复选择不再写（`MainWindow::m_lastAiSourceLabel` 去重）。
- 来源判定覆盖三条路径：后端切换（`external` / `openai`）、API 模型档位切换、
  外部命令配置变更——命令改名、TRAE CLI 内置模型变更都算，只改超时等无关项不算。
- 分界线只记程序名与模型名，不写入 `baseUrl` 与 `apiKey`；
  `AiPanel::historyForRequest()` 跳过 `notice`，不污染模型上下文。
- `MainWindow` 新增 4 个仅供验证使用的友元转发入口（`aiProbeApplyExternalConfig`、
  `aiProbeSwitchBackend`、`aiProbeSwitchModel`、`aiProbeCancelRequest`），
  供离屏探针调用没有公开信号的私有槽；按需授出 4 个名字而不是整个 struct，
  也不使用 `#define private public`（那会连 Qt 头一起改坏，违反 ODR）。

## 测试补充

- 新增 `verification/ai_source_switch/ai_source_switch_probe.cpp`，14 个场景：
  启动不写、空会话切换不写、提问后切换写一条且文案含「从 → 到」、重复选择去重、
  同后端换模型、跨配置切换、不落密钥/地址、不回放上下文、显示在会话视图、
  沙箱开关不算变更、重启后分界线仍在、外部命令改名、TRAE CLI 换内置模型、
  首问标记只写一次。
- 请求结束的判定改为按「结束次数」计数（`awaitSettled`）：失败请求同样会先发
  `runningChanged(false)`，用布尔标志会把上一轮残留的 false 算进下一轮。
- `cmake -S . -B build -DHANDHAMMER_BUILD_AI_SOURCE_SWITCH_PROBE=ON` 后
  `ctest -R ai_source_switch_probe` 通过，14 个场景全部 PASS（约 36s）。
- 翻译：安装 `qt6-l10n-tools`（6.2.4）后补齐本功能条目并重生成 `.qm`。
  实际是 10 条（比先前估计的 9 条多出 `AiPanel` 的标签 `TRAE CLI 模型`）：
  `AI 来源：%1` → `AI source: %1`、`已切换 AI 来源：%1 → %2` → `AI source switched: %1 → %2`、
  `API 模型` → `API model`、`API 模型 · %1` → `API model · %1`、
  `API 模型 · %1 · %2` → `API model · %1 · %2`、`外部命令 · %1` → `External command · %1`、
  `外部命令（未配置）` → `External command (not configured)`、
  `TRAE CLI 模型：%1` → `TRAE CLI model: %1`、`TRAE CLI 模型：默认` → `TRAE CLI model: default`、
  `TRAE CLI 模型` → `TRAE CLI model`；西班牙文对应
  `Origen de IA: %1` / `Origen de IA cambiado: %1 → %2` / `Modelo de API` /
  `Modelo de API · %1` / `Modelo de API · %1 · %2` / `Comando externo · %1` /
  `Comando externo (sin configurar)` / `Modelo de TRAE CLI: %1` /
  `Modelo de TRAE CLI: predeterminado` / `Modelo de TRAE CLI`。
- 构建：`/usr/bin/lrelease` 只是 qtchooser 外壳（`could not find a Qt installation`），
  CMake 的 `find_program` 会先命中它并判定不可用；配置时显式指定
  `-DLRELEASE_EXECUTABLE=/usr/lib/qt6/bin/lrelease` 后 `LRELEASE_USABLE` 为 TRUE，
  `translations` 目标改走真实 `lrelease`，不再复制仓库中的预生成 `.qm`。
- `lupdate src -locations none -no-obsolete` 同步结果：两个 `.ts` 各 785 条，
  新增 359 条未完成、移除 16 条过时条目（其中 9 条是源码文案已改、以新文案重新进入，
  净消失 7 条）。
- 全量翻译补齐：除上述本功能 10 条外，把 `lupdate` 标记未完成的 349 条一并译完
  （含 18 条靠 same-text 启发式填充、译文与原文相同的条目，如 `TRAE CLI`、`%1 ms`）。
  两个 `.ts` 现均为 785/785，`lrelease` 输出 `785 finished and 0 unfinished`，
  不再有 `Ignored untranslated` 条目，en/es 下不再回退中文。
- 译法先对齐既有已译条目再动笔，避免同概念两种译法：英文用
  `fingerprint` / `issuer` / `subject` / `allow list` / `staged` / `tool call` /
  `budget` / `wrap-up`，西文用 `huella` / `emisor` / `sujeto` /
  `lista de comandos permitidos` / `preparados` / `llamada a herramienta` /
  `presupuesto` / `cierre`；引号沿用既有风格（西文 `«»`、英文 `"`）。
- 校验：`ElementTree` 解析两文件通过，0 条 `unfinished`、0 条空译文、
  0 条中文残留（正则扫 CJK 与全角区）；逐条比对 `%1`–`%N` 数量与顺序，
  两语言均 0 处不匹配；`lconvert -i` 反查 `.qm` 确认两语言内容正确且无交叉污染。

# 变更说明：构建与运行迁移到 Qt 6

日期：2026-11-25

## 概要

- 构建标准由 C++14 提升到 C++17（Qt6 最低要求），`CMakeLists.txt` 改为查找
  `Qt6::Widgets / Network / Concurrent / Core5Compat`；
- GB18030 编解码继续使用 `QTextCodec`，由 Qt5 兼容模块 `Qt6::Core5Compat` 提供；
- 替换 Qt6 已移除/改名的 API：`QString::SkipEmptyParts` → `Qt::SkipEmptyParts`、
  `QTextStream::setCodec` → `setEncoding(QStringConverter::Utf8)`、
  `QString::midRef` → `mid`、`QKeySequence` 修饰键 `+` → `|`、
  `QWheelEvent::pos()` / `QMouseEvent::pos()` → `position().toPoint()`、
  `QTextCharFormat::setFontFamily` → `setFontFamilies`；
- 验证探针适配：`QTreeWidget::setItemExpanded/isItemExpanded` → `QTreeWidgetItem::setExpanded/isExpanded`；
  侧栏默认宽度断言按 Qt6 字体度量下的最小宽度取值。
- 修复非系统前缀下直接运行可执行文件失败的问题：把 libLLVM 作为直接依赖链入并写入
  RPATH（解决 `libLLVM-14.so.1: cannot open shared object file`），同时在构建目录生成
  `qt.conf` 指向实际 Qt 插件目录（解决 `Could not find the Qt platform plugin`）。
- 多版本 LLVM 共存时按 libclang 的主版本选择同版本 `libLLVM`，避免误链其它版本；
- 清理 Qt6 下的弃用/格式告警：`QMessageBox::setButtonText` → `button()->setText()`、
  `QLibraryInfo::location` → `path`、`QTranslator::load` 返回值显式忽略、日志参数中的
  `qsizetype` 显式转换为 `int`。

## 测试补充

- 使用发行版 Qt6（`qt6-base-dev` + `libqt6core5compat6-dev` + `libclang-14-dev`）全新构建，
  0 编译告警；
- 全量探针在 Qt 6.2.4 / GCC 11 下构建通过，`ctest` 17/17 通过；
- `handhammer` 脱离环境变量直接启动通过（`offscreen` 与默认 `xcb` 平台均正常）。

# 变更说明：执行轨迹改为可折叠视图

日期：2026-11-23

## 概要

- `AiPanel::appendToolEvent` 不再把轨迹拼成一行 `notice`，改存独立的 `trace` 消息
  （正文为 `toolEvent` 紧凑 JSON），执行轨迹与普通提示分流；
- 轨迹渲染为「▸ 工具 …」一行摘要，点击展开参数、路径、耗时、缓存、结果、截断与错误明细，
  再次点击收起；
- 展开状态按消息正文哈希记录，切换会话或重建文档后保持；普通外链仍交给系统浏览器。

## 测试补充

- `handhammer` 编译通过；Markdown → QTextBrowser 冒烟验证锚点保留、收起不含明细、展开显示明细。
- `verification/ai_panel_stream/ai_panel_stream_probe.cpp` 已补全此前截断的 8 个场景，
  并在 `CMakeLists.txt` 为其补链 `Qt5::Concurrent`；`ctest -R ai_panel_stream_probe` 通过。

# 变更说明：修复 `index_tools_probe` 的 v5 基线断言

日期：2026-11-23

## 概要

`index_tools_probe` 构造内存索引时漏写 `fileStats`，写盘后 `#!stat` 段落为空，导致
「v5 索引含文件 mtime/size 基线」与「文件基线条数与构建结果一致（6）」两条断言失败。
现补写 `disk.fileStats = built.fileStats`，仅改测试，不动产品代码。

## 测试补充

- `verification/index_tools/index_tools_probe.cpp` 补齐 `fileStats` 后重跑，157 项全过。

# 变更说明：两条确认流合并为单一 `editsProposed`

日期：2026-11-23

## 概要

`AiProvider` 原本同时提供 `editProposed(path, content)` 与
`editsProposed(QVector<EditProposal>)` 两条信号，`MainWindow` 各接一处，最终都进入
`AiController::applyEdits`。现在只保留 `editsProposed`，单文件以单元素批量发出，
行为不变：单文件静默应用，多文件一次确认并做快照/整体回滚。

## 行为变更

- `AiProvider` 删除 `editProposed`，只保留 `editsProposed(const QVector<EditProposal> &)`。
- `ExternalCommandProvider` 改为 `emit editsProposed({EditProposal{path, content}})`。
- `OpenAiCompatProvider::extractEditProposals` 对旧式文本改写仍逐个单文件提出；
  `commit_edits` 的批量暂存路径不变。
- `MainWindow` 删除重复的 `connect`，只保留一处 `editsProposed` → `AiController::applyEdits`。

## 测试补充

- `verification/stream_stability/stream_stability_probe.cpp` 改为监听 `editsProposed`
  并展开每个提案，原有断言（正文与两个 `edit` 块）不变。

# 变更说明：用量成本估算与会话累计

日期：2026-11-23

## 概要

模型配置新增输入/输出单价（元/百万 token）。每次回答结束时，「本轮用量」会多显示一项
估算费用；同时按会话累计 tokens 与费用，并在同一条提示里追加「本会话累计」。
未配置价格时只显示 token，不猜测费用。

## 行为变更

- `AiModelProfile` 新增 `priceInPerMTok` / `priceOutPerMTok`（默认 0）；
  `AiModelStore::load/save` 读写这两个字段（值为 0 时不写入 JSON）。
- 「AI 模型设置」新增「输入价格」「输出价格」两个输入框，`isModified` 把价格纳入比较。
- `MainWindow` 的 `usage` 回调按当前模型单价计算本轮费用；未配置价格时不显示金额。
- `AiPanel::recordUsage` 按会话 id 累计 tokens 与费用，切换会话不会串账；
  未配置价格的请求会让累计标注「部分请求未配置价格」。清空或删除会话时对应累计清零，
  切换会话文件时全部清零。
- 累计只在进程内保留，不写入 `ai_sessions.json`：单价会变，落盘金额容易失真。

# 变更说明：上下文裁剪第 3 级健壮性（单 system + 有限次溢出恢复）

日期：2026-11-23

## 概要

超出模型窗口时，第 3 级裁剪原本会在 `index 1` 再插一条 system 说明；部分兼容端点
只接受首条 system，会直接拒绝请求。现在把裁剪说明并入首条 system，并把「溢出后重试」
从一次性改为有限次计数，且没有内容可裁时立即停止。

## 行为变更

- `AgentLoop::summarizeOldHistory`：不再插入第二条 system，说明并入首条 system；
  只有消息里没有 system 时才补一条。压缩阈值由 `keepMessages + 2` 调整为
  `keepMessages + 1`（消息里只剩一条 system）。
- `AgentLoop::recoverFromContextOverflow`：`bool m_overflowRecovered` 改为
  `int m_overflowRecoveries`，最多重试 3 次；`trimContextForBudget(true)` 返回未裁剪时
  不再重试，避免同一个 4xx 空转；删除恢复路径中重复的一次裁剪调用。
- 配置的窗口大于服务端实际窗口时，现在能连续裁剪几轮后再发起请求。

## 测试补充

- `verification/agent_loop/mock_tool_server.py` 新增 `/tool-trim/`：按请求里的
  `role=system` 条数返回 `TRIM_OK` / `TRIM_FAIL_MULTI_SYSTEM` / `TRIM_FAIL_NO_NOTICE`。
- `agent_loop_probe` 新增场景 6：用 4K 窗口与 24KB 历史强制走到第 3 级裁剪，
  断言请求里只有一条 system 且带裁剪说明。工具循环场景共 7 个，全部通过。

# 变更说明：会话轨迹持久化（跨重启记住改过什么）

日期：2026-11-23

## 概要

每轮回答只记录**成功的写文件与命令执行**摘要（修改/新建/删除的文件、提交的文件列表、
执行过的命令、构建/测试通过），随回答写入 `ai_sessions.json`。重启程序或切换会话后，
`historyForRequest` 会把上一轮摘要以「[该回答已执行的操作]」附在对应回答后面回放给模型，
模型不必再从零确认「我改过什么」。读类工具不记录，避免把上下文又撑回读文件清单。

## 行为变更

- `AiSessionMessage` 新增可选 `meta` 字段；`AiSessionStore::load/save` 读写它，
  旧会话文件（无 `meta`）保持可读；`kMaxMessages` / `kMaxSessions` 不变。
- 新增 `AiSessionStore::setLastMeta`：只写「最近一条 user 之后」的 assistant 消息；
  纯工具回答没有正文时，自动新建一条空正文 assistant 消息承载摘要；相同摘要重复写入
  返回 `false`（幂等）。
- `AiPanel` 新增 `recordToolAction` / `flushExchangeTrace`：摘要与「显示执行轨迹」开关
  无关，按 `apply_patch` / `create_file` / `delete_file` / `commit_edits` / `run_command` /
  `run_build` / `run_tests` 生成，同一行去重；请求结束、开始下一轮、清空与退出时冲刷落盘。
- `historyForRequest` 在预算裁剪前把 `meta` 拼进对应 assistant 文本，跳过 notice 与
  工具调用残片的规则不变。
- `AgentLoop::recordToolResult` 的 `toolEvent` 补 `delete_file` 的 `path` 与
  `commit_edits` 的 `files`，供摘要生成。

## 测试补充

- `index_tools_probe` 新增 10 项会话存储检查：摘要落盘→读回、纯工具回答的空正文消息、
  幂等写入、以及新一轮摘要不会覆盖上一轮；探针共 157 项。

## 影响与兼容性

- 摘要只存在会话文件里，不改变与 OpenAI `messages` / `tool_calls` 的协议结构。
- 跨回答证据台账（读侧事实）仍在进程内，未落盘；两者用途不同，互不替代。

# 变更说明：索引新鲜度自动增量更新（v5 文件基线）

日期：2026-11-23

## 概要

索引现在记录每个已索引文件的 `mtime` / `size`。工程载入后每 60 秒检查一次（目录树刷新也会
触发），发现文件在应用外被修改、删除或新增时，后台自动增量重解析并落盘；状态栏短暂显示
「正在自动更新索引…」，完成后提示新增 / 修改 / 删除数量。不会触发全量重建。

## 行为变更

- 索引格式 v4 → v5：新增 `#!stat` 段（`mtimeMs\tsize\t相对路径`）。旧索引没有该段时，
  首次载入自动补写基线，不会把所有文件误报为已修改。
- 新增 `IndexBuilder::detectChanges` / `captureFileStats`：只做 `stat`，不读文件内容，
  返回 `modified` / `deleted` 列表；`onlyDirs` 预留按目录局部检查。
- 新增 `IndexBuilder::findNewFiles`：扫描已索引范围（全量索引为工程根，部分索引为 `#!dirs`
  里的目录），返回未收录的新文件；新增的非源码文本进入文件清单参与全文搜索，源码文件
  同时解析入库。扫描 180 秒节流，避免反复遍历大目录。
- `MainWindow::autoRefreshIndex` 在 `QtConcurrent` 后台任务里重解析变化文件，回 UI 线程合并
  记录、文件清单与基线后 `persistIndex`；删除与处理时消失的文件同步从索引中剔除。
- 一致性保护：应用内保存 / AI 提交会递增 `m_indexGeneration`，正在跑的自动任务因代数不一致
  被丢弃；解析前后各取一次基线，解析期间又被改动的文件不更新基线，下次检查重试。
- 应用内保存与 AI 提交仍由 `reindexFile` 增量更新并刷新该文件基线，不会触发自动任务。
- 索引任务（手动重建 / 添加索引）进行中跳过自动更新；关闭目录或退出时会取消并等待其收尾。

## 测试补充

- `index_tools_probe` 新增 13 项新鲜度检查：v5 基线落盘/读回、无变化、外部修改、外部删除、
  补写基线后不再报告、旧索引 `baselineMissing`；
- 新增 5 项 `findNewFiles` 检查：整工程扫描只返回未收录文件、按目录范围扫描、已知文件
  齐全时为空；探针共 147 项。

## 影响与兼容性

- 旧 v4 索引可直接读取；首次载入后会重写为 v5。
- 外部变化较多时（如 `git pull` 改动几千个文件）表现为一次较长的后台增量任务，界面仍可用。
- 未实现「静默全量重建」；部分索引工程不会擅自扩大索引范围到全工程。

# 变更说明：AI 侧「能改代码」闭环——暂存可见、同轮提交与跨回答证据台账

日期：2026-11-23

## 概要

此前 AI 侧只完成了「读」：`apply_patch` 只把改动放进暂存，而读工具读磁盘、构建工具编译磁盘，
于是同一次回答里模型看到的和它刚改的**不是同一份代码**——最坏情况是打完补丁就编译旧代码、
通过后向用户宣布「已修改且编译通过」（假绿）。本轮把这条链路接通，并补齐结构性文件操作：

- 暂存补丁对读侧与执行工具可见（读侧叠加快照，执行侧诚实拒绝）；
- 新增 `create_file` / `delete_file`，删除走墓碑 + 旧内容恢复；
- 索引 `endLine` 回灌到符号定位，不再靠花括号配平猜函数体边界；
- 同轮 `commit_edits`：用户确认后立刻落盘，`run_build` / `run_tests` 可在**同一次回答内**
  编译新代码；
- 新增跨回答「证据台账」：后一次回答直接复用前一次已确认的文件事实，不重复读；
- 工具轮数 / 输入 token 预算耗尽时改为询问「继续执行 / 停止并总结」。

## 行为变更

### 1. 暂存补丁对读侧与执行工具可见

暂存生命周期仍是「单次请求」，但请求内所有读写工具现在共享同一份内容源：

- `read_file` / `search_text` / `symbol_context` / `callees_of` 命中暂存时返回暂存内容
  并带 `"pending": true`；优先级为 **编辑器未保存内容 > 暂存 > 磁盘**，
  结果里的 `source` 说明内容来自 `editor` / `disk`；
- `list_files` 能看到暂存新建的文件、不返回已暂存删除的文件；
- 8 个纯索引工具（`index_summary`、`search_symbol`、`find_definition`、`find_references`、
  `callers_of`、`callees_of`、`file_outline`、`symbol_context`）在暂存期带
  `"index_stale": true`，提示索引未反映本轮改动；
- `run_build` / `run_tests` 在暂存非空时**直接返回错误**，不再编译磁盘旧代码；
- `run_command` 不做硬拦截，只在结果里附一句「存在未落盘的暂存修改」——模型仍可用它
  绕过构建检查，这一点在设计文档里明确保留；
- 回答被 `finish_reason=length` 截断、或请求失败时，未确认的暂存被丢弃并明确提示。

`read_file` 命中脏编辑器内容时会附带说明：该文件有未保存修改，`apply_patch` / `create_file`
会被拒绝，应先让用户保存或放弃修改——避免模型反复尝试补丁。

### 2. 新增 `create_file` / `delete_file`

只读工具之外新增两个写入工具，与 `apply_patch` 共用暂存、确认与回滚链路：

- `create_file`：等价于目标不存在的整篇写入，走同一套暂存；
- `delete_file`：暂存层记墓碑（`m_stagedDeletes`），`EditProposal` 增加 `deleted` 语义，
  与被删文件的旧内容一起进入 `FileEditHistory`，撤销与回滚能真正把文件恢复回磁盘
  （此前只有「应用删除」路径，回滚只会打开一个空编辑器）；
- 多文件提交固定「先写后删」，失败时倒序回滚，避免「先删后建同名」丢数据；
- 一次回答内的所有改动（含新建、删除）仍只弹**一次**批量确认。

### 3. 索引 `endLine` 回灌到定位逻辑

建索引时使用 `CXTranslationUnit_SkipFunctionBodies`，函数游标 extent 只到签名末尾，
因此 `endLine` 对函数不可靠。现在：

- `ClangIndex::functionBodyEndLine` 按源码补算函数体结束行（跳过字符串/字符/注释），
  类型、宏等仍用游标 extent；
- `enclosingSymbol` 用 `[line, endLine]` 判断归属，旧索引缺 `endLine` 时回退到原启发式；
- `bodyFromDefinition` 加硬边界，`symbol_context` 不再读进下一个函数。

### 4. 可选的执行轨迹（默认关闭）

`AgentLoop::toolEvent` 经 `AiProvider` 转发到 `AiPanel`，面板新增「显示执行轨迹」开关，
每步输出工具名、参数摘要、耗时、`cached`、结果字节数、`truncated`、`ok`/`error`，
`apply_patch` 附带文件与 +/− 行数。

**限制**：渲染仍是普通 `notice` 文本（与普通提示同一通道，会写入会话文件的 `notice` 消息），
尚未实现可折叠控件，无法单独展开/隐藏。这是已知欠账，不是本轮回归。

### 5. 同轮提交工具 `commit_edits`

`commit_edits(reason)` 仅在存在暂存时可用：

- 调用后界面弹**一次**确认框（文件列表 + 行数变化）；确认后走
  `AiController::applyEditsSync` 落盘，结果（`applied` / `files` / `added_lines` /
  `removed_lines`）回填给模型，随后即可 `run_build` 验证新代码；
- 用户拒绝或写入失败时**保留暂存**并把错误回填，模型可修正后重试；
- 提交前的原子粒度由「一次回答」降为「一次 `commit`」；已提交的文件不回滚，
  撤销仍走 `FileEditHistory`；
- 提交后再次 `apply_patch` 只暂存新一批，回答结束时仍只弹一次批量确认；
- 提交成功的文件记入 `m_committedFiles`，使索引类工具在索引更新前继续报告 `index_stale`，
  不会因为「已落盘」而误认为索引已同步。

### 6. 跨回答证据台账

新增 `AgentLoop::evidenceObserved` → provider 的 `recordEvidence` / `evidenceLedgerText`：

- 只记录真正来自磁盘的 `read_file` / `file_outline` 结果（含读到的行区间与当时的 `mtime`）；
  暂存内容、编辑器未保存内容、写操作一律不计入；
- 下一次回答的 system 提示里列出「已确认事实」，并区分
  `unchanged` / `modified since it was read` / `missing now`；
- 最多保留 64 条、注入时取最近的 30 条；切换工程根或会话历史为空时清空；
- 目的：避免同一个文件在连续几轮回答里被反复整篇读取，省 token 也省时间。

### 7. 调用预算耗尽改为询问，而不是硬停

工具轮数与单次回答累计输入 token 都是硬预算。到点后不再直接截断：

- 弹窗让用户选「继续执行」（追加预算，轮数至少 +16）或「停止并总结」；
- 无界面接收时自动收尾；
- 收尾回答在正文里留一条可见的边界说明，避免「预算耗尽」看起来像模型自己说完了。

### 8. 清理

- 删除死 API `AiController::applySingleEdit`（全仓 0 调用者）；
- `canEdit()` 能力探测当时未实现（`allowEdits` 为唯一判据）；现已实现（`OpenAiCompatProvider.cpp:998`，2026-11-23 复核）。

## 测试补充

- 新增 `verification/agent_loop/staged_tools_probe.cpp`（471 行，6 个端到端场景），
  由 `agent_loop_probe` 调用，挂的是**真实**的 `OpenAiCompatProvider` 工具集：
  1. `/tool-staged/`：暂存 → `read_file` 读到暂存内容 → `run_build` 被拒绝 →
     `commit_edits` → 磁盘为新内容；断言只弹一次提交确认、`run_build` 走会话预放行、
     已提交的改动不会在回答结束时再确认一遍；
  2. `/tool-after-commit/`：提交后继续打补丁，结束时只再弹一次批量确认且只含后一批；
  3. `/tool-commit-build/`：在临时 CMake 工程里真实 `cmake` 构建，用 `#error` 探针断言
     **编译错误里出现该探针**——这是「提交后编译的是新代码」的正面证据，而不是仅凭
     「暂存已清空」推断；
  4. `/tool-commit-trunc/`：提交后被 `length` 截断，已提交的保留、未提交的丢弃并提示；
  5. `/tool-commit-fail/`：提交写入失败，错误回填、暂存不丢、结束时仍会批量确认；
  6. `/tool-evidence/`：两次回答验证证据台账（第二次直接复用「未变化」结论）。
- `mock_tool_server.py` 相应新增 5 个工具场景与证据场景。
- `index_tools_probe` 覆盖暂存可见性、`apply_patch` 的多 hunk / 唯一命中 / start_line
  校验，以及 `commit_edits` 的成功 / 拒绝 / 脏编辑器三条路径。
- `index_robustness` 注册进 CTest（`add_test(NAME index_robustness_probe ...)`），
  CTest 现为 **11 套**；`verification/index_robustness/run.sh` 不再是唯一入口。

## 影响与兼容性

- **行为变化**：启用「允许改代码」后，一次回答内可能多弹一次「应用暂存修改」确认；
  暂存期 `run_build` / `run_tests` 的错误文案改为指引模型调用 `commit_edits`。
- **行为变化**：`read_file` 遇到脏编辑器文件会附带「补丁会被拒绝」的说明。
- **行为变化**：预算耗尽时会弹确认框（此前是直接收尾）。
- 无索引文件格式变更；证据台账与暂存都只存在于进程内，不落盘、不跨会话。
- `commit_edits` 是新增工具，旧模型/提示不调用它时完全退回原路径（回答结束时一次性确认）。
- 探针运行方式变化：`agent_loop_probe` 依赖 mock 服务与 libclang，必须用
  `ctest -R agent_loop_probe` 启动；直接执行二进制会因缺少端口参数而假失败。

---

# 变更说明：目录树索引徽标（整目录 / 部分索引）

日期：2026-11-23

## 概要

目录树此前只给「添加索引」明确指定的子目录标 `[已索引]`：对整个工程建索引后根目录没有任何
提示；只对子目录建索引时，其祖先目录也看不出「下面有一部分已索引」。本轮补齐两种状态：

- 工程根目录被整目录索引覆盖时显示绿色的 `[已索引]`；
- 只有部分子目录被索引时，其祖先目录（含工程根）聚合显示蓝色的 `[部分索引]`。

## 行为变更

### 1. 根目录整目录索引后显示 `[已索引]`

整目录索引由 `IndexBuilder::build()` 覆盖 rootDir 下全部文件，但索引文件的 `#!dirs`
（显式添加索引的子目录）为空，旧逻辑因此永远标不到根节点。现在：

- 整目录构建完成时在索引文件末尾写入 `#!full` 标记；加载索引时据此认定根目录已整体索引；
- 旧索引文件没有该标记，兼容判定为「完整 + 无 `#!dirs` 条目 + 文件清单多于 1 条」即视为
  整目录索引，避免升级后已有索引需要重建才能看到徽标；
- `reindex` / 添加子目录索引等操作落盘时保留该状态；删除子目录索引后清除整目录状态。

见 `src/IndexBuilder.cpp`（`#!full` 解析与写入、`ProjectIndex::full`）与
`src/MainWindow.cpp`（`loadDiskIndex`、整目录构建完成、`persistIndex`、删除目录索引）。

### 2. 祖先目录聚合显示 `[部分索引]`

- 对每个已索引目录向上遍历到工程根，非完整索引的祖先统一标记为 `[部分索引]`：
  蓝色 `#1d4ed8`、不加粗，节点文本后缀为 `  [部分索引]`，提示为
  「该目录下只有部分子目录已加入索引」；
- 目录本身仍显示绿色加粗的 `  [已索引]`；
- 整目录索引覆盖全工程时不再标注任何 `[部分索引]`，避免「根目录已整体索引、子目录却显示
  部分索引」的矛盾；
- 目录树重建、节点删除、索引进行中的「正在创建索引」状态恢复时同步维护两类标记。

见 `src/MainWindow.cpp` 的 `applyPartialIndexedDirMark()` 与 `refreshIndexedDirMarks()`。

## 测试补充

用离屏探针加载真实工程目录，断言节点文本与颜色：

- `sourceinsight`（整目录索引，`#!dirs` 为空）：根节点
  `sourceinsight  [已索引]`，绿色 `#1a7f37`；
- `tos-master.p2636`（仅 `MH1913-M2831/kernel` 加入索引）：
  根节点与 `MH1913-M2831` 均为 `[部分索引]`、蓝色 `#1d4ed8`，`kernel` 为
  `[已索引]`、绿色 `#1a7f37`。

`index_tools_probe` 全量通过；`dir_switch_probe` 的失败项为沙箱下 QSettings / 会话恢复
写入受限导致的既有环境问题，与本改动无关。

## 影响与兼容性

- 索引文件新增可选标记行 `#!full`，旧版本读取时按未知 `#!` 行忽略，不影响解析；
- 旧索引文件无需重建即可获得根目录 `[已索引]` 徽标；
- 仅影响目录树展示，不改变索引内容、文件清单与搜索/跳转行为。

---

# 变更说明：AI 命令确认交互与命令白名单

日期：2026-11-20

## 概要

「AI 请求执行命令」确认对话框此前把「取消」设为默认按钮：用户在 AI 面板里刚用回车
发送提示，紧接着弹出的对话框会把这一次回车判成「拒绝执行」，AI 于是在用户毫无察觉的
情况下放弃或改写方案。本轮把回车从两种语义里彻底摘出来，并引入命令白名单——同一目录下、
程序名与全部参数完全一致的命令可以被记住，不再逐条弹窗。

## 行为变更

### 1. 回车不再等于取消，执行只认 Ctrl+Enter

- 对话框不再设默认按钮，「执行」与「取消」都是普通按钮，回车不触发任何一个；
- 弹窗出现后的 400 ms 内到达的回车 / 小键盘回车 / Esc 一律丢弃——这是「上一处输入的
  回车穿透到新弹窗」这条最主要的误动作路径；
- 守卫窗口过后：回车仍不产生动作，Esc 取消（沿用 `QDialog` 语义），执行只认 Ctrl+Enter；
- 按钮文案直接标出快捷键：「执行 (Ctrl+Enter)」/「取消 (Esc)」，提示里写明
  「回车不会执行命令」。

守卫窗口和「无默认按钮」都通过事件过滤器覆盖到只读文本框上：焦点通常落在命令文本框里，
只重写 `QDialog::keyPressEvent` 拦不住回车。

### 2. 拒绝可重试

`resolveCommand(false)` 回给模型的工具结果新增 `denied: true`、`retryable: true` 与一段
说明，并同步调整系统提示和 `run_command` 描述：一次拒绝不再等同于「用户否决了方案」，
模型可以再请求一次同一条命令，连续两次被拒才改为询问用户。误触的代价从「AI 改方案」
降到「AI 再问一次」。

### 3. 命令白名单（会话级 / 永久）

确认对话框新增两个互斥勾选项：

- **本次运行中，同一目录下的相同命令自动放行**（内存，切换/关闭工程即失效）；
- **永久放行**（写入 `QStandardPaths::AppDataLocation/command_allowlist.json`，
  可在 AI 菜单「命令白名单...」中移除，30 天未使用自动失效）。

匹配键是 **程序名 + 逐项参数（原序）+ 工作目录绝对路径** 三者完全相等：用户在弹窗里
逐字确认的就是这三部分，因此不做前缀匹配、不做参数子集匹配——放宽匹配等于把用户没看清的
参数一起授权。命中时仍会完整跑一遍原有校验（程序白名单、workdir 必须在工程内、超时钳制），
白名单只跳过「人来点确认」这一步；AI 面板同时留下
一条「命令白名单自动放行」提示，避免出现「AI 悄悄跑了一堆命令」的失控感。

会执行工程内脚本或构建文件的程序（`make`/`cmake`/`ninja`/`gradle[w]`/`python[3]`/`node`/`npm`/
`cargo`/`go`/`java`）只允许会话级放行：同一行命令在 `git pull` 换分支后语义可能完全不同，
永久放行等于长期免检。

白名单**不写进工程目录**。工程内配置会随仓库一起被提交，打开别人提交过
`.handhammer/command_allowlist.json` 的仓库就等于自己给自己发权限（会话历史可以放工程内，
权限清单不行）。

## 测试补充

- `verification/command_dialog` 新增场景 5–7：按键守卫（守卫内回车/Esc 无效、守卫后回车
  仍不动作、Esc 正常取消）、Ctrl+Enter 执行、放行范围勾选项（默认不勾选、两项互斥、
  构建类程序禁用永久放行）；原「默认按钮是取消」断言改为「没有默认按钮」。
- 新增 `verification/command_allowlist`：匹配键归一化（`{"a b"}` 与 `{"a","b"}` 不同键）、
  参数不同 / 目录不同 / 子目录 / 程序不同均不命中、`clearSession` 立即失效、永久条目跨实例
  载入、跨工程读改写不互相覆盖、`removeAt` 同步落盘、过期条目淘汰、白名单不落在工程目录。
  探针通过 `QStandardPaths::setTestModeEnabled(true)` 写入测试目录，不污染真实配置。

## 影响与兼容性

- 行为变化：回车在确认对话框里不再有任何后果；执行需要 Ctrl+Enter（属于用户可感知变更）。
- 行为变化：被拒绝的命令，模型可以再请求一次。
- 无索引文件、会话文件格式变更；新增可选配置文件 `command_allowlist.json`，缺失时行为与
  之前完全一致（每条命令都要确认），不需要数据迁移。

---

# 变更说明：目录切换健壮性与回归测试加固

日期：2026-11-06

## 概要

本轮自主测试与优化聚焦「切换目录 / 关闭目录」链路上的后台任务生命周期与取消语义，
修复了用户取消切换时副作用不可回退、关闭目录后旧任务仍在跑、同一目录被误判为切换等问题，
并补齐了对应的离屏 GUI 回归场景。

## 行为修复

### 1. 关闭目录时统一收尾后台任务

`MainWindow::closeDirectory()` 现在会：

- 协作式取消正在运行的索引任务并等待其收尾（每解析完一个文件检查一次），
  索引文件保持未完成状态，下次打开可续做；
- 取消归属旧目录的全部搜索与工程扫描任务，并在完成回调中校验根目录，避免旧结果写入新目录；
- 取消仍在运行的 AI 请求，避免流式输出写入已关闭目录的会话。

此前这些问题只在新目录打开流程中处理，从菜单直接「关闭目录」时索引任务仍会继续跑，
并在后台持续写入旧索引文件。

### 2. 取消切换不再产生不必要的副作用

索引取消 / AI 取消 / 等待收尾的顺序改为：**先询问未保存修改，用户确认关闭后再停止任务**。
此前先停任务再弹提示，用户点「取消」后索引被中断、AI 回答被中止，但目录并未切换。

### 3. 未保存提示改为两阶段关闭

`closeDirectory()` 先遍历所有标签页询问是否保存，任一取消则整体放弃关闭（标签页保持原样、
仍为已修改状态），全部确认后才统一移除标签页。
此前边询问边关闭，用户点「取消」时前面的标签页已经被关掉。

### 4. 同一目录的判定使用规范化路径

`openProjectDirectory()` 改用 `QFileInfo::canonicalFilePath()` 比较当前目录与目标目录，
通过符号链接等不同路径写法打开同一物理目录时不再被误判为切换目录，标签页与会话保持不动；
规范化失败时回退到 `QDir::absolutePath()` 比较。

### 5. 去掉重复的会话保存

真正切换目录时由 `closeDirectory()` 统一保存会话；`openProjectDirectory()` 仅在
「重开同一目录」这条不经过关闭流程的路径上保存，避免重复写盘。

## 测试补充

`verification/dir_switch` 离屏 GUI 探针新增以下场景（现共 49 项检查）：

- **场景 8**：两个文件同时有未保存修改，点「取消」后两个标签页都保留且仍是脏的；
  随后逐次回答「不保存」完成切换，磁盘内容保持不变。
- **场景 9**：目录扫描进行中立即切换到新目录，新目录中搜索不到旧目录独有的关键字，
  且新目录自身文件可被正常搜索（排除“搜索根本没跑”的假阳性）。
- **场景 10**：通过符号链接重新打开同一目录，标签页不会被关闭。

配套改动：保存提示的自动应答支持连续多次弹出（`times` 参数），新增「标签页是否仍是脏的」断言辅助函数。

## 测试基础设施修复

`verification/stream_stability/run.sh` 此前已无法运行：

- moc 探测改为逐个候选执行 `--version` 实测，兼容 `/usr/lib/qt5/bin/moc` 与发行版的 qtchooser 壳；
- 补齐 `AgentLoop`、`IndexBuilder`、`ClangIndex` 的编译与 libclang 链接
  （索引工具接入后，原脚本缺少这些依赖会导致链接失败）。

## 验证结果

| 回归套件 | 结果 |
| --- | --- |
| `verification/dir_switch`（切换/关闭目录） | 49 项检查全部通过，多次运行稳定 |
| `verification/index_tools`（索引工具） | 48 项检查，0 项失败 |
| `verification/index_robustness`（索引健壮性） | 全部场景通过（含索引中切换目录） |
| `verification/stream_stability`（流式稳定性） | 故障场景与多轮流式全部通过 |

## 影响与兼容性

- 行为变化：在保存提示中取消切换时，正在运行的索引与 AI 请求不再被中断。
- 行为变化：从菜单关闭目录时会等待索引任务收尾（协作式取消，逐文件检查，通常很快），
  期间界面保持事件循环响应。
- 无索引文件格式、会话文件格式或配置项变更，不需要数据迁移。
