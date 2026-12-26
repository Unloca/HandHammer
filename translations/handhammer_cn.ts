<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="zh_CN">
<context>
    <name>AgentLoop</name>
    <message>
        <source>

(Answer truncated because the model&apos;s length limit was reached)</source>
        <translation>

（回答因达到模型的长度上限而被截断）</translation>
    </message>
    <message>
        <source>

(Answer interrupted by the content safety policy)</source>
        <translation>

（回答被内容安全策略中断）</translation>
    </message>
    <message>
        <source>Continue the unfinished task: verify current progress and existing evidence first, then keep going; do not redo completed work.</source>
        <translation>继续未完成的任务：先核对当前进度和已有证据，再接着执行；不要重复已完成的工作。</translation>
    </message>
    <message>
        <source>Canceled: the certificate fingerprint of the first connection was not trusted, so the request was not sent.</source>
        <translation>已取消：未信任首次连接的证书指纹，请求未发送。</translation>
    </message>
    <message>
        <source>Aborted: the certificate fingerprint was not updated, so this request was not sent.</source>
        <translation>已中止：未更新证书指纹，本次请求未发送。</translation>
    </message>
    <message>
        <source>This answer has been running for %1 hours (including time spent waiting for confirmation); wrapping up with the results so far</source>
        <translation>本次回答已持续 %1 小时（含等待确认），改为基于已有结果收尾</translation>
    </message>
    <message>
        <source>The daily active-time limit has been reached (%1 minutes)</source>
        <translation>任务当日活跃时长已达上限（%1 分钟）</translation>
    </message>
    <message>
        <source>The daily tool-call round limit has been reached (%1 rounds)</source>
        <translation>任务当日工具调用轮数已达上限（%1 轮）</translation>
    </message>
    <message>
        <source>Insufficient daily input-token budget (used %1 / %2; estimated %3 this round)</source>
        <translation>任务当日输入 token 预算不足（已用 %1 / %2，本轮预计 %3）</translation>
    </message>
    <message>
        <source>Over 90% of the daily input-token budget is used; asking the model to converge</source>
        <translation>任务当日输入 token 已用 90% 以上，正在要求模型收敛</translation>
    </message>
    <message>
        <source>The tool call round limit has been reached (%1 rounds)</source>
        <translation>工具调用轮数已达上限（%1 轮）</translation>
    </message>
    <message>
        <source>This answer has used up its input token budget (%1)</source>
        <translation>本次回答的输入 token 已达预算（%1）</translation>
    </message>
    <message>
        <source>Tool call rounds are close to the limit; asking the model to converge and conclude</source>
        <translation>工具调用轮数接近上限，正在让模型收敛并给出结论</translation>
    </message>
    <message>
        <source>Used %1 tool-call rounds; prompting the model to assess whether it can answer now</source>
        <translation>已用 %1 轮工具调用，提示模型评估是否已可作答</translation>
    </message>
    <message>
        <source>This answer has used %1% of the input budget; prompting the model to converge</source>
        <translation>本次回答已用 %1% 输入预算，提示模型收敛</translation>
    </message>
    <message>
        <source>The call budget has been reached; waiting for confirmation to continue</source>
        <translation>已达到调用预算，等待确认是否继续</translation>
    </message>
    <message>
        <source>Budget extended (+%1 rounds); continuing</source>
        <translation>已追加预算（+%1 轮），继续执行</translation>
    </message>
    <message>
        <source>The budget limit (%1) was reached and no closing summary could be generated.</source>
        <translation>已达到预算上限（%1），未能生成收尾说明。</translation>
    </message>
    <message>
        <source>

&gt; Run budget reached (%1). The following is the automatic wrap-up note.

</source>
        <translation>

&gt; 已达到运行预算（%1），以下是自动收尾说明。

</translation>
    </message>
    <message>
        <source>Run budget reached; generating a wrap-up answer…</source>
        <translation>已到运行预算，正在生成收尾回答…</translation>
    </message>
    <message>
        <source>The context exceeded the model window; trimmed the earliest content and retried</source>
        <translation>上下文超出模型窗口，已裁剪早期内容并重试</translation>
    </message>
    <message>
        <source>%1 (retried %2 times)</source>
        <translation>%1（已重试 %2 次）</translation>
    </message>
    <message>
        <source>Request failed (%1), retrying in %2 s (%3/%4)</source>
        <translation>请求失败（%1），%2 秒后重试（%3/%4）</translation>
    </message>
    <message>
        <source>The context still exceeds the model window: attach fewer files or less selected text, or set &quot;Context window&quot; in the model settings to the real window size</source>
        <translation>上下文仍超出模型窗口：请减少附加的文件或选中内容，或在模型设置里按实际窗口调整「上下文窗口」</translation>
    </message>
    <message>
        <source>The API returned an unknown error</source>
        <translation>接口返回未知错误</translation>
    </message>
    <message>
        <source>The model output fell into a repetition loop and this round was aborted (retry or switch to another model)</source>
        <translation>模型输出陷入重复循环，已中止本轮（可重试或换用其他模型）</translation>
    </message>
    <message>
        <source>Tool call arguments are too large (%1, over %2 KB); aborted</source>
        <translation>工具调用参数过大（%1，超过 %2 KB），已中止</translation>
    </message>
    <message>
        <source>Unknown tool</source>
        <translation>未知工具</translation>
    </message>
    <message>
        <source>The connection was interrupted before the answer was complete</source>
        <translation>连接在回答完成前中断</translation>
    </message>
    <message>
        <source>The response contains no usable content</source>
        <translation>响应中没有可用的内容</translation>
    </message>
    <message>
        <source>Tool calls still arrived during the wrap-up phase; ignored</source>
        <translation>收尾阶段仍收到工具调用，已忽略</translation>
    </message>
    <message>
        <source>Model output was truncated; tool arguments may be incomplete</source>
        <translation>模型输出被截断，工具参数可能不完整</translation>
    </message>
    <message>
        <source>The output was truncated at the length limit; the incomplete file rewrite was discarded and the model is being asked to retry with patches</source>
        <translation>输出被长度限制截断，已丢弃不完整的文件改写，正在让模型改用补丁重试</translation>
    </message>
    <message>
        <source>The model output was truncated at the length limit and the incomplete file rewrite was discarded. Split the changes into smaller ones, or switch to a model with a higher output limit.</source>
        <translation>模型输出因长度上限被截断，文件改写不完整，已丢弃。请把修改拆小，或换用输出上限更高的模型。</translation>
    </message>
    <message>
        <source>Blocked the whole-file rewrite of %1; asking the model to use apply_patch instead</source>
        <translation>已拦截对 %1 的整文件重写，正在让模型改用 apply_patch</translation>
    </message>
    <message>
        <source>The model insisted on rewriting the large file %1 in full, so it was discarded. Ask it to edit in chunks with apply_patch.</source>
        <translation>模型坚持整篇重写大文件（%1），已丢弃。请提示它用 apply_patch 分块修改。</translation>
    </message>
    <message>
        <source>The model wrote a tool call as plain text; tool_calls is missing</source>
        <translation>模型把工具调用写成了正文，tool_calls 缺失</translation>
    </message>
    <message>
        <source>The tool call budget is used up and the model could not produce a closing summary. Check the tool execution log above.</source>
        <translation>已到工具调用预算，模型未能给出收尾说明。请查看上方的工具执行记录。</translation>
    </message>
    <message>
        <source>Generation stalled for more than %1 s</source>
        <translation>生成中断超过 %1 秒</translation>
    </message>
    <message>
        <source>The response data is too large (over %1 MB)</source>
        <translation>响应数据过大（超过 %1 MB）</translation>
    </message>
    <message>
        <source>Failed to parse the response</source>
        <translation>响应解析失败</translation>
    </message>
    <message>
        <source>Arguments are not a JSON object</source>
        <translation>参数不是 JSON 对象</translation>
    </message>
    <message>
        <source>Running tool: %1</source>
        <translation>正在执行工具：%1</translation>
    </message>
    <message>
        <source>Running %1 asynchronous tools in parallel…</source>
        <translation>正在并行执行 %1 个异步工具…</translation>
    </message>
    <message>
        <source>Running %1 read-only tools in parallel…</source>
        <translation>正在并行执行 %1 个只读工具…</translation>
    </message>
    <message>
        <source>Several rounds of tool calls made no progress; asking the model to answer from the results so far</source>
        <translation>连续多轮工具调用没有新进展，正在让模型基于已有结果作答</translation>
    </message>
    <message>
        <source>Repeated reads or repeated failures detected; asking the model to answer from the results so far</source>
        <translation>检测到重复读取或重复失败，正在让模型基于已有结果作答</translation>
    </message>
    <message>
        <source>Waiting for the model…</source>
        <translation>正在等待模型回复…</translation>
    </message>
    <message>
        <source>The wrap-up answer timed out (over %1 seconds); the current result was kept.</source>
        <translation>收尾回答超时（超过 %1 秒），已保留当前结果。</translation>
    </message>
    <message>
        <source>Tool call timed out (no reply within %1 seconds)</source>
        <translation>工具调用超时（超过 %1 秒没有收到回复）</translation>
    </message>
    <message>
        <source>Tools were still running when the active-time limit was reached; wrapped up and kept the current result.</source>
        <translation>活跃时间到点后工具仍未结束，已收尾并保留当前结果。</translation>
    </message>
    <message>
        <source>The cumulative active-time limit has been reached (%1 minutes)</source>
        <translation>累计活跃时间已达上限（%1 分钟）</translation>
    </message>
    <message>
        <source>The active-time limit was reached and no wrap-up note could be generated; the current result was kept.</source>
        <translation>已达到活跃时间上限，未能生成收尾说明，已保留当前结果。</translation>
    </message>
</context>
<context>
    <name>AiCommandDialog</name>
    <message>
        <source>The AI asks to run a command</source>
        <translation>AI 请求执行命令</translation>
    </message>
    <message>
        <source>The AI assistant asks to run a command on this machine:</source>
        <translation>AI 助手请求在本机执行一条命令：</translation>
    </message>
    <message>
        <source>Program: %1
Working directory: %2</source>
        <translation>程序：%1
工作目录：%2</translation>
    </message>
    <message>
        <source>Low</source>
        <translation>低</translation>
    </message>
    <message>
        <source>Medium</source>
        <translation>中</translation>
    </message>
    <message>
        <source>High</source>
        <translation>高</translation>
    </message>
    <message>
        <source>Risk: %1</source>
        <translation>风险：%1</translation>
    </message>
    <message>
        <source>Risk: %1 — %2</source>
        <translation>风险：%1 —— %2</translation>
    </message>
    <message>
        <source>Model note: %1</source>
        <translation>模型说明：%1</translation>
    </message>
    <message>
        <source>Command:</source>
        <translation>命令：</translation>
    </message>
    <message>
        <source>The command does not go through a shell and runs with the current user&apos;s privileges. Check what it does before running it; press Ctrl+Enter to run (Enter does not run it).</source>
        <translation>命令不会经过 shell，将以当前用户权限运行。请确认内容与用途后再执行；执行请按 Ctrl+Enter，回车不会执行命令。</translation>
    </message>
    <message>
        <source>For this run, the same command in the same directory is allowed automatically</source>
        <translation>本次运行中，同一目录下的相同命令自动放行</translation>
    </message>
    <message>
        <source>Allowed automatically only when the program name, all arguments and the working directory match exactly; git read-only subcommands (status, log, diff, show, etc.) are allowed by &quot;subcommand + same project directory&quot;, so different arguments still match, but options such as --exec-path, --git-dir or --output, or write subcommands such as commit, merge or push, still require the exact command. Python scripts inside the project are remembered by &quot;script path + file contents&quot;, so other arguments still match, and the script must be confirmed again after it changes; python -m pytest / -m unittest are remembered per module, so other test arguments still match. The entries expire when you switch or close the project.</source>
        <translation>程序名、全部参数与工作目录完全一致时才自动放行；git 的只读子命令（status、log、diff、show 等）按「子命令 + 同一工程目录」放行，参数不同也算命中，但命令里出现 --exec-path、--git-dir、--output 等选项，或使用 commit、merge、push 等写操作子命令时，仍要求整条命令一致。工程内的 python 脚本按「脚本路径 + 文件内容」记住，换参数也放行，脚本改动后需要重新确认；python -m pytest / -m unittest 按模块记住，换测试参数也放行。切换或关闭工程后失效。</translation>
    </message>
    <message>
        <source>Allow permanently (removable from &quot;Command allow list...&quot; in the AI menu)</source>
        <translation>永久放行（可在 AI 菜单「命令白名单...」移除）</translation>
    </message>
    <message>
        <source>This program runs scripts or build files from the project, so the same command line may behave differently after the repository changes; it can only be allowed automatically within this session.</source>
        <translation>该程序会执行工程内的脚本或构建文件，仓库内容变化后同一行命令的行为可能改变，因此只能在本会话内自动放行。</translation>
    </message>
    <message>
        <source>Saved to the local configuration and valid long-term; it expires automatically after 30 days without use. git read-only subcommand entries are allowed per subcommand; the actual granularity is visible in &quot;Command allow list...&quot;.</source>
        <translation>写入本机配置后长期有效；30 天未使用会自动失效。git 只读子命令的条目按子命令放行，可在「命令白名单...」里看到实际粒度。</translation>
    </message>
    <message>
        <source>Run (Ctrl+Enter)</source>
        <translation>执行 (Ctrl+Enter)</translation>
    </message>
    <message>
        <source>Cancel (Esc)</source>
        <translation>取消 (Esc)</translation>
    </message>
</context>
<context>
    <name>AiController</name>
    <message>
        <source>AI request</source>
        <translation>AI 请求</translation>
    </message>
    <message>
        <source>Before AI request: %1</source>
        <translation>AI 请求前：%1</translation>
    </message>
    <message>
        <source>Preparing the workspace checkpoint…</source>
        <translation>正在准备工作区检查点…</translation>
    </message>
    <message>
        <source>Failed to create the workspace checkpoint: %1</source>
        <translation>工作区检查点创建失败：%1</translation>
    </message>
    <message>
        <source>Workspace checkpoint created: %1</source>
        <translation>已创建工作区检查点 %1</translation>
    </message>
    <message>
        <source>The change suggested by the AI has no file path</source>
        <translation>AI 建议的修改缺少文件路径</translation>
    </message>
    <message>
        <source>The change suggested by the AI has an invalid path: %1</source>
        <translation>AI 建议的修改路径无效：%1</translation>
    </message>
    <message>
        <source>%1 has unsaved changes in the editor and was skipped. Save or discard the changes and retry</source>
        <translation>%1 在编辑器中有未保存修改，已跳过。请先保存或放弃修改后重试</translation>
    </message>
    <message>
        <source>Ignored the whole-file rewrite of %1 (%2 lines → %3 lines): for large files, edit in chunks with apply_patch</source>
        <translation>已忽略对 %1 的整文件重写（%2 行 → %3 行）：大文件请改用 apply_patch 分块修改</translation>
    </message>
    <message>
        <source>The change suggested by the AI matches the current content; nothing to apply: %1</source>
        <translation>AI 建议的修改与当前内容一致，无需应用：%1</translation>
    </message>
    <message>
        <source>Discarded the change suggested by the AI: %1</source>
        <translation>已放弃 AI 建议的修改：%1</translation>
    </message>
    <message>
        <source>Applied the change suggested by the AI: %1</source>
        <translation>已应用 AI 建议的修改：%1</translation>
    </message>
    <message>
        <source>Applied the AI change: %1 (undo with Ctrl+Z, or roll it back from &quot;Edit history&quot;)</source>
        <translation>已应用 AI 修改：%1（可用 Ctrl+Z 撤销，或从「修改历史」回退）</translation>
    </message>
    <message>
        <source>The deletion suggested by the AI has no file path</source>
        <translation>AI 建议的删除缺少文件路径</translation>
    </message>
    <message>
        <source>The deletion suggested by the AI has an invalid path: %1</source>
        <translation>AI 建议的删除路径无效：%1</translation>
    </message>
    <message>
        <source>Cannot delete %1: the file does not exist or is not a regular file</source>
        <translation>无法删除 %1：文件不存在或不是普通文件</translation>
    </message>
    <message>
        <source>%1 has unsaved changes in the editor, so the deletion was skipped. Save or discard the changes first</source>
        <translation>%1 在编辑器中有未保存修改，已跳过删除。请先保存或放弃修改</translation>
    </message>
    <message>
        <source>This interface does not support deleting files</source>
        <translation>当前界面不支持删除文件</translation>
    </message>
    <message>
        <source>Delete %1?

The file contents are recorded in &quot;Edit history&quot;, so they can be restored later.</source>
        <translation>确认删除 %1？

文件内容会记入「修改历史」，之后可以回退恢复。</translation>
    </message>
    <message>
        <source>Delete file</source>
        <translation>删除文件</translation>
    </message>
    <message>
        <source>Discarded the deletion: %1</source>
        <translation>已放弃删除：%1</translation>
    </message>
    <message>
        <source>Failed to delete: %1</source>
        <translation>删除失败：%1</translation>
    </message>
    <message>
        <source>Deleted %1 (can be rolled back from &quot;Edit history&quot;)</source>
        <translation>已删除 %1（可在「修改历史」中回退）</translation>
    </message>
    <message>
        <source>There are no changes to apply</source>
        <translation>没有待应用的修改</translation>
    </message>
    <message>
        <source>Missing file path</source>
        <translation>缺少文件路径</translation>
    </message>
    <message>
        <source>Invalid path: %1</source>
        <translation>路径无效：%1</translation>
    </message>
    <message>
        <source>The same file was changed more than once: %1</source>
        <translation>同一个文件被修改了多次：%1</translation>
    </message>
    <message>
        <source>%1 does not exist and cannot be deleted</source>
        <translation>%1 不存在，无法删除</translation>
    </message>
    <message>
        <source>%1 has unsaved changes in the editor; the deletion was skipped</source>
        <translation>%1 在编辑器中有未保存修改，已跳过删除</translation>
    </message>
    <message>
        <source>%1 is over %2 lines; edit it in chunks with apply_patch</source>
        <translation>%1 超过 %2 行，请改用 apply_patch 分块修改</translation>
    </message>
    <message>
        <source>%1 is not a text file; the rewrite was refused</source>
        <translation>%1 不是文本文件，已拒绝改写</translation>
    </message>
    <message>
        <source>%1 has unsaved changes in the editor; save them first</source>
        <translation>%1 在编辑器中有未保存修改，请先保存</translation>
    </message>
    <message>
        <source>Canceled this multi-file change (no file was written):
%1</source>
        <translation>已取消本次多文件修改（未写入任何文件）：
%1</translation>
    </message>
    <message>
        <source>The change suggested by the AI matches the current content; nothing to apply</source>
        <translation>AI 建议的修改与当前内容一致，无需应用</translation>
    </message>
    <message>
        <source>The change matches the current content; nothing to apply</source>
        <translation>修改与当前内容一致，无需应用</translation>
    </message>
    <message>
        <source>  %1    +%2 -%3%4</source>
        <translation>  %1    +%2 -%3%4</translation>
    </message>
    <message>
        <source>(deleted)</source>
        <translation>（删除）</translation>
    </message>
    <message>
        <source>(new)</source>
        <translation>（新建）</translation>
    </message>
    <message>
        <source>The AI suggests changing %1 files at once:

%2

Once confirmed, all of them are written at the same time.</source>
        <translation>AI 建议一次修改 %1 个文件：

%2

确认后将同时写入这些文件。</translation>
    </message>
    <message>
        <source>Apply AI changes</source>
        <translation>应用 AI 修改</translation>
    </message>
    <message>
        <source>Discarded the multi-file change suggested by the AI (%1 files)</source>
        <translation>已放弃 AI 建议的多文件修改（%1 个文件）</translation>
    </message>
    <message>
        <source>The user canceled the apply</source>
        <translation>用户取消了应用</translation>
    </message>
    <message>
        <source>The file still exists</source>
        <translation>文件仍然存在</translation>
    </message>
    <message>
        <source>Failed to write %1; rolled back every change from this operation: %2</source>
        <translation>写入 %1 失败，已回滚本次全部修改：%2</translation>
    </message>
    <message>
        <source>Write failed</source>
        <translation>写入失败</translation>
    </message>
    <message>
        <source>Applied the AI changes to %1 files (roll the whole set back from the edit history)</source>
        <translation>已应用 AI 建议的 %1 个文件的修改（可在修改历史中整体回退）</translation>
    </message>
    <message>
        <source>Applied AI changes: %1 files</source>
        <translation>已应用 AI 修改：%1 个文件</translation>
    </message>
    <message>
        <source>The snapshot for this change record is unavailable</source>
        <translation>该修改记录的快照不可用</translation>
    </message>
    <message>
        <source>Rollback failed; every rollback from this operation was undone:
%1</source>
        <translation>回退失败，已撤销本次全部回退：
%1</translation>
    </message>
    <message>
        <source>The file contents already match the target version</source>
        <translation>文件内容已经与目标版本一致</translation>
    </message>
    <message>
        <source>Rolled back the AI change: %1</source>
        <translation>已回退 AI 修改：%1</translation>
    </message>
    <message>
        <source>Rolled back to the version before the change: %1 files</source>
        <translation>已回退到修改前的版本：%1 个文件</translation>
    </message>
</context>
<context>
    <name>AiEditDialog</name>
    <message>
        <source>Change suggested by the AI</source>
        <translation>AI 建议的修改</translation>
    </message>
    <message>
        <source>File: %1    %2 line(s) added, %3 line(s) removed</source>
        <translation>文件：%1    新增 %2 行，删除 %3 行</translation>
    </message>
    <message>
        <source>Apply changes</source>
        <translation>应用修改</translation>
    </message>
    <message>
        <source>Discard</source>
        <translation>放弃</translation>
    </message>
</context>
<context>
    <name>AiHistoryDialog</name>
    <message>
        <source>Edit history</source>
        <translation>修改历史</translation>
    </message>
    <message>
        <source>Roll back to this version</source>
        <translation>回退到此版本</translation>
    </message>
    <message>
        <source>Clear</source>
        <translation>清除</translation>
    </message>
    <message>
        <source>Clear all</source>
        <translation>全部清除</translation>
    </message>
    <message>
        <source>Delete file</source>
        <translation>删除文件</translation>
    </message>
    <message>
        <source>Close</source>
        <translation>关闭</translation>
    </message>
    <message>
        <source>%1    %2    +%3 -%4    %5</source>
        <translation>%1    %2    +%3 -%4    %5</translation>
    </message>
    <message>
        <source>AI edit</source>
        <translation>AI 修改</translation>
    </message>
    <message>
        <source>Rollback</source>
        <translation>回退</translation>
    </message>
    <message>
        <source>Manual save</source>
        <translation>手动保存</translation>
    </message>
    <message>
        <source>No edit history yet</source>
        <translation>暂无修改记录</translation>
    </message>
    <message>
        <source>Snapshot for this record is unavailable: %1 (content too large or already pruned)</source>
        <translation>该记录的快照不可用：%1（内容过大或已被清理）</translation>
    </message>
    <message>
        <source>Time: %1    File: %2    Change: %3 line(s) added, %4 line(s) removed</source>
        <translation>时间：%1    文件：%2    本次改动：新增 %3 行，删除 %4 行</translation>
    </message>
    <message>
        <source>The snapshot of &quot;%1&quot; in this commit is unavailable, so the whole set cannot be rolled back.</source>
        <translation>这次提交中「%1」的快照不可用，无法整体回退。</translation>
    </message>
    <message>
        <source>This commit changed %1 files at once:
%2

Roll all of them back to the state before the change?
The rollback itself is recorded in the history, so you can roll back again.</source>
        <translation>这次提交同时改动了 %1 个文件：
%2

确定把它们一起回退到改动之前吗？
回退本身也会记入历史，可以再次回退。</translation>
    </message>
    <message>
        <source>Roll back %1 to the state before the change made at %2?
The rollback itself is recorded in the history, so you can roll back again.</source>
        <translation>确定把 %1 回退到 %2 的这次改动之前吗？
回退本身也会记入历史，可以再次回退。</translation>
    </message>
    <message>
        <source>Clear edit record</source>
        <translation>清除修改记录</translation>
    </message>
    <message>
        <source>Delete the edit record of &quot;%1&quot; at %2?
The record can no longer be used for rollback after deletion.</source>
        <translation>确定删除「%1」在 %2 的修改记录吗？
删除后该记录无法再用于回退。</translation>
    </message>
    <message>
        <source>Delete all %1 edit records?
All snapshots will be removed and cannot be recovered.</source>
        <translation>确定删除全部 %1 条修改记录吗？
所有快照都会被移除，且无法恢复。</translation>
    </message>
    <message>
        <source>Delete the file &quot;%1&quot; created by AI?
The file will be removed from disk, all of its edit records will be cleared, unsaved changes will be lost, and this cannot be undone.</source>
        <translation>确定删除由 AI 创建的文件「%1」吗？
文件会从磁盘移除，它的全部修改记录也会被清除，尚未保存的修改会一并丢失，操作无法撤销。</translation>
    </message>
</context>
<context>
    <name>AiHttpSettingsDialog</name>
    <message>
        <source>AI Model Settings</source>
        <translation>AI 模型设置</translation>
    </message>
    <message>
        <source>Add</source>
        <translation>新增</translation>
    </message>
    <message>
        <source>Delete</source>
        <translation>删除</translation>
    </message>
    <message>
        <source>Confirm before switching</source>
        <translation>切换前确认</translation>
    </message>
    <message>
        <source>When the current session has already sent requests, ask before switching the AI backend or model; uncheck to stop asking.</source>
        <translation>当前会话已经发送过请求时，切换 AI 后端或模型前先询问是否继续；取消勾选后不再提示。</translation>
    </message>
    <message>
        <source>Shown in the model drop-down of the AI panel</source>
        <translation>显示在 AI 助手面板的模型下拉里</translation>
    </message>
    <message>
        <source>You can enter a base URL (for example https://…/v1) and /chat/completions is appended automatically, or a full /chat/completions URL.</source>
        <translation>可填基础地址（如 https://…/v1），程序会自动补 /chat/completions；也可直接填完整的 /chat/completions 地址。</translation>
    </message>
    <message>
        <source>Name</source>
        <translation>名称</translation>
    </message>
    <message>
        <source>Preset</source>
        <translation>预设</translation>
    </message>
    <message>
        <source>Request URL</source>
        <translation>访问 URL</translation>
    </message>
    <message>
        <source>Reset</source>
        <translation>重置</translation>
    </message>
    <message>
        <source>Clear the saved public key fingerprint; the next connection asks for confirmation again</source>
        <translation>清除已保存的公钥指纹，下次连接重新确认</translation>
    </message>
    <message>
        <source>Copy fingerprint</source>
        <translation>复制指纹</translation>
    </message>
    <message>
        <source>Copy the full public key fingerprint so it can be compared with the value from your administrator</source>
        <translation>复制完整的公钥指纹，便于与管理员提供的值核对</translation>
    </message>
    <message>
        <source>Handle certificate change…</source>
        <translation>处理证书变更…</translation>
    </message>
    <message>
        <source>Show the differences between this certificate and the saved one, and decide by risk level whether to update the fingerprint</source>
        <translation>查看本次与已保存证书的差异，按风险分级决定是否更新指纹</translation>
    </message>
    <message>
        <source>Copied</source>
        <translation>已复制</translation>
    </message>
    <message>
        <source>API key</source>
        <translation>API 密钥</translation>
    </message>
    <message>
        <source>Model</source>
        <translation>模型</translation>
    </message>
    <message>
        <source>Available models</source>
        <translation>可用模型</translation>
    </message>
    <message>
        <source> tokens</source>
        <translation> tokens</translation>
    </message>
    <message>
        <source>Context window of the current model. Before each request it is used to estimate the total size of system + history + tool results; when over budget, old tool results are stubbed first, then the oldest round is dropped.</source>
        <translation>当前模型的上下文窗口。每轮请求前按它估算 system + 历史 + 工具结果的总量，超预算时先给旧工具结果打桩，再丢弃最旧的一轮。</translation>
    </message>
    <message>
        <source>Context window</source>
        <translation>上下文窗口</translation>
    </message>
    <message>
        <source> rounds</source>
        <translation> 轮</translation>
    </message>
    <message>
        <source>Hard limit on model round trips per answer. At about 5/8 the model is first asked to converge and conclude; at the hard limit tools are disabled and the answer is force-closed instead of failing outright.</source>
        <translation>单次回答允许的模型往返轮数硬上限。达到约 5/8 时先要求模型收敛并给出结论，到硬上限后禁用工具强制收尾，不再直接报错。</translation>
    </message>
    <message>
        <source>Tool round limit</source>
        <translation>工具轮数上限</translation>
    </message>
    <message>
        <source>Unlimited</source>
        <translation>不限</translation>
    </message>
    <message>
        <source>Upper limit on cumulative input tokens per answer. When reached, a dialog asks whether to extend the budget; 0 means unlimited. With roughly 65k tokens per round, 400k covers about 6 rounds.</source>
        <translation>单次回答允许累计的输入 token 上限。达到后弹窗询问是否追加预算；0 表示不限制。上下文约 65k/轮时，400k 约够 6 轮。</translation>
    </message>
    <message>
        <source>Input token budget</source>
        <translation>输入 token 预算</translation>
    </message>
    <message>
        <source> CNY per million tokens</source>
        <translation> 元/百万 tokens</translation>
    </message>
    <message>
        <source>Price per input (prompt) token. Leave 0 to skip cost estimation, in which case the usage hint only shows token counts.</source>
        <translation>输入（提示）token 的单价。留 0 表示不估算费用，用量提示只显示 token 数。</translation>
    </message>
    <message>
        <source>Input price</source>
        <translation>输入价格</translation>
    </message>
    <message>
        <source>Price per output (completion) token. Leave 0 to skip cost estimation.</source>
        <translation>输出（补全）token 的单价。留 0 表示不估算费用。</translation>
    </message>
    <message>
        <source>Output price</source>
        <translation>输出价格</translation>
    </message>
    <message>
        <source> s</source>
        <translation> 秒</translation>
    </message>
    <message>
        <source>Automatic retries on network failures, HTTP 429 or 5xx (0 = no retry)</source>
        <translation>网络故障、429 限流或 5xx 时自动重试的次数（0 表示不重试）</translation>
    </message>
    <message>
        <source>Optional: role description attached to every conversation</source>
        <translation>可选：每次对话都会附加的角色说明</translation>
    </message>
    <message>
        <source>Absolute cap for a single request; it is stopped unconditionally when reached</source>
        <translation>单次请求的绝对时长上限，到点无条件结束</translation>
    </message>
    <message>
        <source>Timeout</source>
        <translation>超时</translation>
    </message>
    <message>
        <source>Max retries</source>
        <translation>最大重试次数</translation>
    </message>
    <message>
        <source>System prompt</source>
        <translation>系统提示词</translation>
    </message>
    <message>
        <source>Stream output (show as it is generated)</source>
        <translation>流式输出（边生成边显示）</translation>
    </message>
    <message>
        <source>Allow AI to edit files (must provide an edit code block in the reply)</source>
        <translation>允许 AI 修改文件（需在回复中给出 edit 代码块）</translation>
    </message>
    <message>
        <source>Automatic syntax check after edits (C/C++; diagnostics fed back in the same round on failure)</source>
        <translation>修改后自动语法校验（C/C++，失败当轮回填诊断）</translation>
    </message>
    <message>
        <source>After apply_patch / create_file stages a C/C++ file, run a compiler syntax check immediately; on failure, return file:line and diagnostics directly to the model instead of running a full build.</source>
        <translation>apply_patch / create_file 暂存 C/C++ 文件后立即用编译器做一次语法检查；失败时把 file:line 与诊断直接回给模型，无需再跑全量构建。</translation>
    </message>
    <message>
        <source>Allow the AI to use project tools (files and code index)</source>
        <translation>允许 AI 使用工程工具（文件与代码索引）</translation>
    </message>
    <message>
        <source>The model can look up symbols, definitions, references, and call relationships, and can read files or list directories. Tools run locally and their results are sent back to the model, so an answer may involve several round trips. The model must support Function Calling.</source>
        <translation>模型可查询符号、定义、引用与调用关系，也可读取文件或列出目录；程序在本地执行后把结果回传给模型，回答期间可能经历多轮往返。需要模型支持 Function Calling。</translation>
    </message>
    <message>
        <source>Allow the AI to run local commands (allow list, confirm in a dialog first)</source>
        <translation>允许 AI 执行本机命令（白名单，执行前弹窗确认）</translation>
    </message>
    <message>
        <source>The model may request commands from the allow list such as adb, gradle or git. Commands do not go through a shell, and before each run the full command and working directory are shown so you decide whether to run it. The project tools above must also be enabled.</source>
        <translation>模型可请求运行 adb、gradle、git 等白名单内的命令；命令不经过 shell，每次执行前会显示完整命令与工作目录，由你决定是否执行。需要同时开启上面的工程工具。</translation>
    </message>
    <message>
        <source>TLS public key fingerprint</source>
        <translation>TLS 公钥指纹</translation>
    </message>
    <message>
        <source>Note: each model stores its own endpoint, key and model name, and you can switch between them from the &quot;Model&quot; drop-down in the AI assistant panel. Keys are stored in plain text in the local configuration file, so do not enter them on a shared machine. On the first connection a dialog shows the certificate issuer and the full public key fingerprint; the request is sent and the fingerprint recorded only after you confirm. The fingerprint is used to detect later changes, so ordinary users do not need to judge whether the string itself is &quot;safe&quot;. When the fingerprint changes the request is aborted; you can review the old and new values on this page and update it only after accepting the risk. Tencent Cloud keys starting with sk-tp- belong to Token Plan: the endpoint must end with /plan/v3, and only models in the plan (such as hy3) are accessible.</source>
        <translation>说明：每个模型独立保存接口地址、密钥与模型名，可在 AI 助手面板的「模型」下拉中切换。密钥以明文保存在本机配置文件中，请勿在共享机器上填写。首次连接会先弹窗显示证书颁发者和完整公钥指纹，确认后才发送请求并记录指纹；指纹用于后续变更检测，普通用户无需自行判断这串指纹是否“安全”。指纹变化时请求会中止，可在本页查看新旧差异，确认风险后才更新。腾讯云 sk-tp- 开头的密钥属于 Token Plan，接口地址须以 /plan/v3 结尾，且只能访问套餐内的模型（如 hy3）。</translation>
    </message>
    <message>
        <source>Test</source>
        <translation>测试</translation>
    </message>
    <message>
        <source>Clicking &quot;Test&quot; sends a ping request with the current model and shows the raw output here</source>
        <translation>点击「测试」会按当前模型发出一条 ping 请求，并在此显示原样输出</translation>
    </message>
    <message>
        <source>OK</source>
        <translation>确定</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <source>Choose a preset…</source>
        <translation>选择预设…</translation>
    </message>
    <message>
        <source>Tencent Cloud TokenHub</source>
        <translation>腾讯云 TokenHub</translation>
    </message>
    <message>
        <source>Tencent Cloud Token Plan (Hunyuan)</source>
        <translation>腾讯云 Token Plan（混元）</translation>
    </message>
    <message>
        <source>Tencent Cloud LKEAP</source>
        <translation>腾讯云知识引擎（LKEAP）</translation>
    </message>
    <message>
        <source>DeepSeek (official)</source>
        <translation>DeepSeek 官方</translation>
    </message>
    <message>
        <source>OpenAI (official)</source>
        <translation>OpenAI 官方</translation>
    </message>
    <message>
        <source>Local Ollama</source>
        <translation>本地 Ollama</translation>
    </message>
    <message>
        <source>New model</source>
        <translation>新模型</translation>
    </message>
    <message>
        <source>Cannot delete</source>
        <translation>无法删除</translation>
    </message>
    <message>
        <source>Keep at least one model.</source>
        <translation>至少需要保留一个模型。</translation>
    </message>
    <message>
        <source>Unnamed model</source>
        <translation>未命名模型</translation>
    </message>
    <message>
        <source>Context window (%1)</source>
        <translation>上下文窗口（%1）</translation>
    </message>
    <message>
        <source>Incomplete model configuration</source>
        <translation>模型配置不完整</translation>
    </message>
    <message>
        <source>Fill in at least the endpoint and the model name.</source>
        <translation>请至少填写接口地址和模型名称。</translation>
    </message>
    <message>
        <source>Insecure endpoint</source>
        <translation>接口地址不安全</translation>
    </message>
    <message>
        <source>Not pinned: on the first connection a dialog shows the certificate issuer and the full fingerprint; the request is recorded and sent only after you confirm.</source>
        <translation>未固定：首次连接会先弹窗显示证书颁发者和完整指纹，确认后才记录并发送请求。</translation>
    </message>
    <message>
        <source>Pinned %1
%2 (SHA-256, full fingerprint)</source>
        <translation>已固定 %1
%2（SHA-256，完整指纹）</translation>
    </message>
    <message>
        <source>
Plus %1 backup fingerprints (the connection still works when the server renews its certificate or a CDN node switches)</source>
        <translation>
另有 %1 条备用指纹（服务端换证或 CDN 节点切换时仍可连接）</translation>
    </message>
    <message>
        <source>
Issuer: %1</source>
        <translation>
颁发者：%1</translation>
    </message>
    <message>
        <source>
Valid: %1</source>
        <translation>
有效期：%1</translation>
    </message>
    <message>
        <source>
A certificate change was detected on this connection; click &quot;Handle certificate change…&quot; to review the differences.</source>
        <translation>
本次连接检测到证书变化，可点击「处理证书变更…」查看差异。</translation>
    </message>
    <message>
        <source>A certificate fingerprint change was detected: click &quot;Handle certificate change…&quot; above to compare the old and new values.</source>
        <translation>检测到证书指纹变化：可点击上方「处理证书变更…」查看新旧差异。</translation>
    </message>
    <message>
        <source>The certificate fingerprint was updated; retrying the aborted connection.</source>
        <translation>证书指纹已更新，正在重试被中止的连接。</translation>
    </message>
    <message>
        <source>Reset certificate fingerprint</source>
        <translation>重置证书指纹</translation>
    </message>
    <message>
        <source>Resetting forgets the saved fingerprint and the next connection asks for confirmation again.

Until then the application cannot detect a replaced certificate. Reset anyway?</source>
        <translation>重置后将忘记当前已保存的指纹，下次连接会重新弹窗确认。

在重新确认之前，程序无法发现证书被替换。确定重置吗？</translation>
    </message>
    <message>
        <source>Certificate pinning cleared: the next connection asks for confirmation of the certificate fingerprint again.</source>
        <translation>已清除证书固定：下次连接会重新弹窗确认证书指纹。</translation>
    </message>
    <message>
        <source>(not probed yet)</source>
        <translation>（尚未探测）</translation>
    </message>
    <message>
        <source>Probing available models on %1…</source>
        <translation>正在探测 %1 的可用模型…</translation>
    </message>
    <message>
        <source>Probe failed: %1</source>
        <translation>探测失败：%1</translation>
    </message>
    <message>
        <source>TLS certificate fingerprint changed</source>
        <translation>TLS 证书指纹变化</translation>
    </message>
    <message>
        <source>The server certificate does not match the saved public key fingerprint, so the connection was aborted before the request body was sent.

This may be a normal renewal, a certificate change or a CDN node switch, but it may also mean an intermediate gateway is replacing the certificate. Once you trust the current network, click &quot;Test&quot; again and choose &quot;Review differences and decide…&quot; in the prompt to update the fingerprint.</source>
        <translation>服务器证书与已保存的公钥指纹不一致，连接已在发送请求体前中止。

这可能是服务端正常续期、换证或 CDN 节点切换，也可能意味着存在中间网关替换证书。确认当前网络可信后，可重新点击「测试」，在提示时选择「查看差异与处理…」更新指纹。</translation>
    </message>
    <message>
        <source>No certificate recorded</source>
        <translation>未记录证书</translation>
    </message>
    <message>
        <source>The first certificate confirmation was canceled and the probe request was not sent.

If you are not sure the current network is safe, switch to a trusted network and retry.</source>
        <translation>已取消首次证书确认，探测请求没有发送。

如果你不确定当前网络是否安全，建议改用可信网络后重试。</translation>
    </message>
    <message>
        <source>API key unavailable</source>
        <translation>API Key 不可用</translation>
    </message>
    <message>
        <source>Available models (%1): %2</source>
        <translation>可用模型（%1 个）：%2</translation>
    </message>
    <message>
        <source>This endpoint does not expose a model list; verified that the current model &quot;%1&quot; works.</source>
        <translation>该接口未提供模型列表，已验证当前模型「%1」可用。</translation>
    </message>
    <message>
        <source>— Finished —</source>
        <translation>— 结束 —</translation>
    </message>
    <message>
        <source>Failed: </source>
        <translation>执行失败：</translation>
    </message>
    <message>
        <source>Test request sent to %1…</source>
        <translation>已向 %1 发送测试请求…</translation>
    </message>
</context>
<context>
    <name>AiModelProbe</name>
    <message>
        <source>Canceled: the certificate fingerprint of the first connection was not trusted, so the probe request was not sent.</source>
        <translation>已取消：未信任首次连接的证书指纹，探测请求未发送。</translation>
    </message>
    <message>
        <source>The probe cannot be resumed after the certificate confirmation; please retry.</source>
        <translation>证书确认后无法恢复探测，请重试。</translation>
    </message>
    <message>
        <source>Aborted: the certificate fingerprint was not updated, so the probe request was not sent.</source>
        <translation>已中止：未更新证书指纹，探测请求未发送。</translation>
    </message>
</context>
<context>
    <name>AiPanel</name>
    <message>
        <source>Command timed out</source>
        <translation>命令超时</translation>
    </message>
    <message>
        <source>Command exited with code %1</source>
        <translation>命令以退出码 %1 结束</translation>
    </message>
    <message>
        <source>Unknown error</source>
        <translation>未知错误</translation>
    </message>
    <message>
        <source>Cache</source>
        <translation>缓存</translation>
    </message>
    <message>
        <source>%1 ms</source>
        <translation>%1 ms</translation>
    </message>
    <message>
        <source>%1 KB</source>
        <translation>%1 KB</translation>
    </message>
    <message>
        <source>%1 B</source>
        <translation>%1 B</translation>
    </message>
    <message>
        <source> · No tests found (0 suites)</source>
        <translation> · 未发现测试（0 套）</translation>
    </message>
    <message>
        <source> · Failed: %1</source>
        <translation> · 失败：%1</translation>
    </message>
    <message>
        <source>%1: %2</source>
        <translation>%1：%2</translation>
    </message>
    <message>
        <source>Tool</source>
        <translation>工具</translation>
    </message>
    <message>
        <source>Path</source>
        <translation>路径</translation>
    </message>
    <message>
        <source>Arguments</source>
        <translation>参数</translation>
    </message>
    <message>
        <source>Lines</source>
        <translation>行数</translation>
    </message>
    <message>
        <source>Yes</source>
        <translation>是</translation>
    </message>
    <message>
        <source>No</source>
        <translation>否</translation>
    </message>
    <message>
        <source>Elapsed</source>
        <translation>耗时</translation>
    </message>
    <message>
        <source>Result</source>
        <translation>结果</translation>
    </message>
    <message>
        <source>Exit code</source>
        <translation>退出码</translation>
    </message>
    <message>
        <source>Build directory</source>
        <translation>构建目录</translation>
    </message>
    <message>
        <source>Test</source>
        <translation>测试</translation>
    </message>
    <message>
        <source>No tests found (0 suites)</source>
        <translation>未发现测试（0 套）</translation>
    </message>
    <message>
        <source>Timeout</source>
        <translation>超时</translation>
    </message>
    <message>
        <source>Error</source>
        <translation>错误</translation>
    </message>
    <message>
        <source>Output</source>
        <translation>输出</translation>
    </message>
    <message>
        <source>Tool %1: %2</source>
        <translation>工具 %1：%2</translation>
    </message>
    <message>
        <source>Roll back to before this request</source>
        <translation>回滚到此请求前</translation>
    </message>
    <message>
        <source>%1 s</source>
        <translation>%1 秒</translation>
    </message>
    <message>
        <source>%1 min %2 s</source>
        <translation>%1 分 %2 秒</translation>
    </message>
    <message>
        <source>%1 h %2 min</source>
        <translation>%1 小时 %2 分</translation>
    </message>
    <message>
        <source>Search sessions (title or content)</source>
        <translation>搜索会话（标题或内容）</translation>
    </message>
    <message>
        <source>Cumulative AI active time in this session</source>
        <translation>当前会话累计的 AI 活跃时长</translation>
    </message>
    <message>
        <source>New session</source>
        <translation>新建会话</translation>
    </message>
    <message>
        <source>Rename</source>
        <translation>重命名</translation>
    </message>
    <message>
        <source>Delete</source>
        <translation>删除</translation>
    </message>
    <message>
        <source>Thinking…</source>
        <translation>正在思考…</translation>
    </message>
    <message>
        <source>AI backend</source>
        <translation>AI 后端</translation>
    </message>
    <message>
        <source>Model</source>
        <translation>模型</translation>
    </message>
    <message>
        <source>Choose a model for the current AI backend; you can also type a model name and press Enter to apply.</source>
        <translation>选择当前 AI 后端配置下的模型；也可手动输入模型名，按回车生效。</translation>
    </message>
    <message>
        <source>TRAE CLI model</source>
        <translation>TRAE CLI 模型</translation>
    </message>
    <message>
        <source>Default model</source>
        <translation>默认模型</translation>
    </message>
    <message>
        <source>Choose a built-in TRAE CLI model; leave empty to use the CLI default model.</source>
        <translation>选择 TRAE CLI 内置模型；留空使用 CLI 默认模型。</translation>
    </message>
    <message>
        <source>Type your question; press Ctrl+Enter to send</source>
        <translation>输入问题，Ctrl+Enter 发送</translation>
    </message>
    <message>
        <source>Include selected code</source>
        <translation>附带选中代码</translation>
    </message>
    <message>
        <source>Include current file</source>
        <translation>附带当前文件</translation>
    </message>
    <message>
        <source>Show execution trace</source>
        <translation>显示执行轨迹</translation>
    </message>
    <message>
        <source>Show the name, arguments, duration and result size of each AI tool call in the conversation</source>
        <translation>在对话里显示 AI 每次工具调用的名称、参数、耗时与结果大小</translation>
    </message>
    <message>
        <source>Read-only</source>
        <translation>只读</translation>
    </message>
    <message>
        <source>Workspace writable</source>
        <translation>工作区可写</translation>
    </message>
    <message>
        <source>Full access</source>
        <translation>完全访问</translation>
    </message>
    <message>
        <source>Read-only: the AI cannot modify files. Workspace writable: it can read and modify the current project. Full access: it can also reach paths outside the project; use with caution.</source>
        <translation>只读：AI 不能改文件；工作区可写：可读写当前工程；完全访问：还能访问工程外路径，请谨慎使用。</translation>
    </message>
    <message>
        <source>Switch traecli permissions</source>
        <translation>切换 traecli 权限</translation>
    </message>
    <message>
        <source>Full access lets the AI read and modify files outside the project. Continue?</source>
        <translation>完全访问允许 AI 读取和修改工程外的文件，确定继续吗？</translation>
    </message>
    <message>
        <source>Confirm</source>
        <translation>确认</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <source>Send</source>
        <translation>发送</translation>
    </message>
    <message>
        <source>Stop</source>
        <translation>停止</translation>
    </message>
    <message>
        <source>Clear</source>
        <translation>清空</translation>
    </message>
    <message>
        <source>Export</source>
        <translation>导出</translation>
    </message>
    <message>
        <source>Export the current session as Markdown or plain text</source>
        <translation>把当前会话导出为 Markdown 或纯文本</translation>
    </message>
    <message>
        <source>Edit history</source>
        <translation>修改历史</translation>
    </message>
    <message>
        <source>Command allow list</source>
        <translation>命令白名单</translation>
    </message>
    <message>
        <source>Review and revoke allowed commands, and toggle &quot;Allow all commands&quot;</source>
        <translation>查看和收回已放行的命令，并切换「放行所有命令」</translation>
    </message>
    <message>
        <source>Clear session</source>
        <translation>清空会话</translation>
    </message>
    <message>
        <source>Clear the content of the current session?</source>
        <translation>确定要清空当前会话的内容吗？</translation>
    </message>
    <message>
        <source>Delete session</source>
        <translation>删除会话</translation>
    </message>
    <message>
        <source>Delete the current session?</source>
        <translation>确定要删除当前会话吗？</translation>
    </message>
    <message>
        <source>AI Model Settings</source>
        <translation>AI 模型设置</translation>
    </message>
    <message>
        <source>TRAE CLI Settings</source>
        <translation>TRAE CLI 设置</translation>
    </message>
    <message>
        <source>Manage API models, endpoint, and API key</source>
        <translation>管理 API 模型、接口地址与密钥</translation>
    </message>
    <message>
        <source>Configure the TRAE CLI command, timeout, login method, and built-in models</source>
        <translation>配置 TRAE CLI 命令、超时、登录方式与内置模型</translation>
    </message>
    <message>
        <source>TRAE CLI</source>
        <translation>TRAE CLI</translation>
    </message>
    <message>
        <source>Modify %1</source>
        <translation>修改 %1</translation>
    </message>
    <message>
        <source>Create %1</source>
        <translation>新建 %1</translation>
    </message>
    <message>
        <source>Delete %1</source>
        <translation>删除 %1</translation>
    </message>
    <message>
        <source>Committed %1 files: %2</source>
        <translation>提交 %1 个文件：%2</translation>
    </message>
    <message>
        <source>Discard staged changes</source>
        <translation>丢弃暂存修改</translation>
    </message>
    <message>
        <source>Discarded %1 staged files: %2</source>
        <translation>丢弃 %1 个暂存文件：%2</translation>
    </message>
    <message>
        <source>Running command: %1</source>
        <translation>执行命令：%1</translation>
    </message>
    <message>
        <source>Build passed</source>
        <translation>构建通过</translation>
    </message>
    <message>
        <source>No tests found (0 suites, %1)</source>
        <translation>未发现测试（0 套，%1）</translation>
    </message>
    <message>
        <source>Tests passed</source>
        <translation>测试通过</translation>
    </message>
    <message>
        <source>[Show %1 earlier messages (%2 earlier messages in total)](session:older)</source>
        <translation>[显示更早的 %1 条消息（共 %2 条更早消息）](session:older)</translation>
    </message>
    <message>
        <source>Rename session</source>
        <translation>重命名会话</translation>
    </message>
    <message>
        <source>Session name (leave empty to derive it from the first question)</source>
        <translation>会话名称（留空则按首条提问自动生成）</translation>
    </message>
    <message>
        <source>Markdown (*.md)</source>
        <translation>Markdown (*.md)</translation>
    </message>
    <message>
        <source>Export session</source>
        <translation>导出会话</translation>
    </message>
    <message>
        <source>Markdown (*.md);;Plain text (*.txt);;Trace JSON (*.json)</source>
        <translation>Markdown (*.md);;纯文本 (*.txt);;轨迹 JSON (*.json)</translation>
    </message>
    <message>
        <source>Export failed</source>
        <translation>导出失败</translation>
    </message>
    <message>
        <source>Cannot write file: %1</source>
        <translation>无法写入文件：%1</translation>
    </message>
    <message>
        <source>Exported session trace: %1</source>
        <translation>已导出会话轨迹：%1</translation>
    </message>
    <message>
        <source>%1
Exported at: %2

</source>
        <translation>%1
导出时间：%2

</translation>
    </message>
    <message>
        <source>Exported at: %1</source>
        <translation>导出时间：%1</translation>
    </message>
    <message>
        <source>[Tool] %1: %2

</source>
        <translation>[工具] %1：%2

</translation>
    </message>
    <message>
        <source>[Note] %1

</source>
        <translation>[提示] %1

</translation>
    </message>
    <message>
        <source>User</source>
        <translation>用户</translation>
    </message>
    <message>
        <source>AI</source>
        <translation>AI</translation>
    </message>
    <message>
        <source>Actions performed:
%1

</source>
        <translation>已执行的操作：
%1

</translation>
    </message>
    <message>
        <source>**Actions performed**

%1

</source>
        <translation>**已执行的操作**

%1

</translation>
    </message>
    <message>
        <source>Exported the current session: %1</source>
        <translation>已导出当前会话：%1</translation>
    </message>
    <message>
        <source>Running for %1 · %2</source>
        <translation>已运行 %1 · %2</translation>
    </message>
    <message>
        <source>Running for %1
%2</source>
        <translation>已运行 %1
%2</translation>
    </message>
    <message>
        <source>Total session time %1</source>
        <translation>会话总时长 %1</translation>
    </message>
    <message>
        <source>Session total: tokens %1 (input %2 / output %3)</source>
        <translation>本会话累计：tokens %1（输入 %2 / 输出 %3）</translation>
    </message>
    <message>
        <source> · Estimated cost ¥%1</source>
        <translation> · 估算费用 ¥%1</translation>
    </message>
    <message>
        <source> · Estimated cost ¥%1 (no price configured for some requests)</source>
        <translation> · 估算费用 ¥%1（部分请求未配置价格）</translation>
    </message>
    <message>
        <source> · No price configured; cost not estimated</source>
        <translation> · 未配置价格，未估算费用</translation>
    </message>
    <message>
        <source> · Cache hits %1 (%2%)</source>
        <translation> · 缓存命中 %1（%2%）</translation>
    </message>
    <message>
        <source>Running in background</source>
        <translation>后台运行中</translation>
    </message>
    <message>
        <source>Status</source>
        <translation>状态</translation>
    </message>
    <message>
        <source>Background task</source>
        <translation>后台任务</translation>
    </message>
    <message>
        <source>tokens %1</source>
        <translation>tokens %1</translation>
    </message>
</context>
<context>
    <name>AiSettingsDialog</name>
    <message>
        <source>TRAE CLI Settings</source>
        <translation>TRAE CLI 设置</translation>
    </message>
    <message>
        <source>TRAE CLI</source>
        <translation>TRAE CLI</translation>
    </message>
    <message>
        <source>Custom external command</source>
        <translation>自定义外部命令</translation>
    </message>
    <message>
        <source>Loopback self-test (offline)</source>
        <translation>回环自检（无需联网）</translation>
    </message>
    <message>
        <source>Leave empty to use the TRAE CLI default model</source>
        <translation>留空使用 TRAE CLI 默认模型</translation>
    </message>
    <message>
        <source>Suggestions come from `traecli models`; you can also type a model name directly.</source>
        <translation>候选来自 `traecli models`；也可直接输入模型名。</translation>
    </message>
    <message>
        <source>Preset</source>
        <translation>预设</translation>
    </message>
    <message>
        <source>Model</source>
        <translation>模型</translation>
    </message>
    <message>
        <source>Status</source>
        <translation>状态</translation>
    </message>
    <message>
        <source>Advanced settings</source>
        <translation>高级设置</translation>
    </message>
    <message>
        <source>e.g. traecli exec --color never -</source>
        <translation>例如：traecli exec --color never -</translation>
    </message>
    <message>
        <source>Leave empty to use the current project root</source>
        <translation>留空表示使用当前工程根目录</translation>
    </message>
    <message>
        <source> s</source>
        <translation> 秒</translation>
    </message>
    <message>
        <source>Cumulative time limit excluding tool execution; the timer pauses while tools run, so long scripts can be followed to completion</source>
        <translation>工具执行以外的累计时长上限；工具运行期间暂停计时，长脚本可一直跟踪到结束</translation>
    </message>
    <message>
        <source>If no output arrives within this period, the request is treated as stuck and stopped</source>
        <translation>超过该时长没有任何输出就判定为卡死并结束</translation>
    </message>
    <message>
        <source>Local encoding</source>
        <translation>本地编码</translation>
    </message>
    <message>
        <source>JSONL protocol</source>
        <translation>JSONL 协议</translation>
    </message>
    <message>
        <source>Plain-text prompt</source>
        <translation>纯文本提示词</translation>
    </message>
    <message>
        <source>traecli event stream</source>
        <translation>traecli 事件流</translation>
    </message>
    <message>
        <source>One per line, e.g. KEY=VALUE</source>
        <translation>每行一个，形如 KEY=VALUE</translation>
    </message>
    <message>
        <source>Browse…</source>
        <translation>浏览…</translation>
    </message>
    <message>
        <source>Command</source>
        <translation>命令</translation>
    </message>
    <message>
        <source>Working directory</source>
        <translation>工作目录</translation>
    </message>
    <message>
        <source>Request mode</source>
        <translation>请求方式</translation>
    </message>
    <message>
        <source>Timeout</source>
        <translation>超时</translation>
    </message>
    <message>
        <source>Idle timeout</source>
        <translation>空闲超时</translation>
    </message>
    <message>
        <source>Output encoding</source>
        <translation>输出编码</translation>
    </message>
    <message>
        <source>Environment variables</source>
        <translation>环境变量</translation>
    </message>
    <message>
        <source>Test</source>
        <translation>测试</translation>
    </message>
    <message>
        <source>Sign in</source>
        <translation>登录</translation>
    </message>
    <message>
        <source>Sign out</source>
        <translation>登出</translation>
    </message>
    <message>
        <source>Click Test to send a ping request; the raw output is shown here</source>
        <translation>点击「测试」会发出一条 ping 请求，并在此显示原样输出</translation>
    </message>
    <message>
        <source>OK</source>
        <translation>确定</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <source>A sign-in terminal has been opened; this window re-checks automatically when you come back.</source>
        <translation>已打开登录终端，完成登录后回到本窗口会自动重新检测。</translation>
    </message>
    <message>
        <source>The current command is not traecli; sign-in status is not checked.</source>
        <translation>当前命令不是 traecli，不检查登录状态。</translation>
    </message>
    <message>
        <source>traecli was not found. Install it first, or expand &quot;Advanced settings&quot; to specify the executable path.</source>
        <translation>未检测到 traecli：请先安装，或展开「高级设置」手动指定可执行文件路径。</translation>
    </message>
    <message>
        <source>traecli detected: %1</source>
        <translation>已检测到 traecli：%1</translation>
    </message>
    <message>
        <source>Current account: %1 (%2)</source>
        <translation>当前账号：%1（%2）</translation>
    </message>
    <message>
        <source>Current account: %1</source>
        <translation>当前账号：%1</translation>
    </message>
    <message>
        <source>Current account: not signed in</source>
        <translation>当前账号：未登录</translation>
    </message>
    <message>
        <source>Sign out of the current TRAE CLI account?</source>
        <translation>确定要退出当前 TRAE CLI 账号吗？</translation>
    </message>
    <message>
        <source>Confirm</source>
        <translation>确认</translation>
    </message>
    <message>
        <source>Sign-in status: signing out…</source>
        <translation>登录状态：正在登出…</translation>
    </message>
    <message>
        <source>Sign-in status: checking…</source>
        <translation>登录状态：检测中…</translation>
    </message>
    <message>
        <source>Sign-in status: unknown (the command did not respond)</source>
        <translation>登录状态：无法检测（命令无响应）</translation>
    </message>
    <message>
        <source>Sign-in status: signed in</source>
        <translation>登录状态：已登录</translation>
    </message>
    <message>
        <source>Sign-in status: not signed in; click &quot;Sign in&quot;</source>
        <translation>登录状态：未登录，请点击「登录」</translation>
    </message>
    <message>
        <source>Sign-in status: unknown</source>
        <translation>登录状态：无法检测</translation>
    </message>
    <message>
        <source>Select the traecli executable</source>
        <translation>选择 traecli 可执行文件</translation>
    </message>
    <message>
        <source>Note: run traecli login first. The command uses --json to emit an event stream, and only the final answer is shown; reasoning and tool calls are hidden. At the bottom of the AI panel you can switch traecli permissions: read-only / workspace writable (default; the AI can read and modify the current project) / full access (it can also reach paths outside the project). If you only want the AI to see the current file, tick &quot;Include current file&quot; to put the content into the prompt.</source>
        <translation>说明：请先执行 traecli login 完成登录；命令带 --json 输出事件流，界面只显示最终回答，思考过程与工具调用不展示。AI 助手面板底部可切换 traecli 权限：只读 / 工作区可写（默认，AI 可直接读写当前工程）/ 完全访问（还可访问工程外路径）。若只想让 AI 看到当前文件，可勾选「附带当前文件」把内容放进提示词。</translation>
    </message>
    <message>
        <source>Note: the loopback self-test is offline and only echoes one protocol message, just to confirm the channel works.</source>
        <translation>说明：回环自检不联网，只回显一段协议消息，用于确认通路是否正常。</translation>
    </message>
    <message>
        <source>Note: the JSONL protocol writes the request to the command&apos;s stdin as one line of JSON (then closes it) and reads stdout line by line, showing non-JSON lines as plain text; plain-text mode writes only the question itself.</source>
        <translation>说明：JSONL 协议会把请求写成一行 JSON 写入命令的标准输入（写完后关闭），再从标准输出按行读取，非 JSON 的行按纯文本显示；纯文本提示词则只写入问题本身。</translation>
    </message>
    <message>
        <source>— Finished —</source>
        <translation>— 结束 —</translation>
    </message>
    <message>
        <source>Failed: </source>
        <translation>执行失败：</translation>
    </message>
    <message>
        <source>Test request sent…</source>
        <translation>已发送测试请求…</translation>
    </message>
</context>
<context>
    <name>ClangIndex</name>
    <message>
        <source>libclang major version %1 is lower than the required %2; the symbol index may be incomplete</source>
        <translation>libclang 主版本 %1 低于要求的 %2，符号索引可能不完整</translation>
    </message>
    <message>
        <source>libclang index is not initialized</source>
        <translation>libclang 索引未初始化</translation>
    </message>
    <message>
        <source>Parse failed: </source>
        <translation>解析失败：</translation>
    </message>
</context>
<context>
    <name>CodeEditor</name>
    <message>
        <source>Cannot open file: </source>
        <translation>无法打开文件：</translation>
    </message>
    <message>
        <source>File has no associated path</source>
        <translation>文件尚未关联路径</translation>
    </message>
    <message>
        <source>The file was modified by another program; saving was blocked: </source>
        <translation>文件已被其他程序修改，已阻止保存：</translation>
    </message>
    <message>
        <source>Cannot write file: </source>
        <translation>无法写入文件：</translation>
    </message>
    <message>
        <source>Error</source>
        <translation>错误</translation>
    </message>
    <message>
        <source>Warning</source>
        <translation>警告</translation>
    </message>
    <message>
        <source>Information</source>
        <translation>提示</translation>
    </message>
    <message>
        <source>Go to Definition</source>
        <translation>跳转到定义</translation>
    </message>
    <message>
        <source>Go to Prototype</source>
        <translation>跳转到原型</translation>
    </message>
    <message>
        <source>Find Callers</source>
        <translation>搜索调用者</translation>
    </message>
    <message>
        <source>Rename symbol…</source>
        <translation>重命名符号…</translation>
    </message>
    <message>
        <source>Ask AI</source>
        <translation>向 AI 提问</translation>
    </message>
</context>
<context>
    <name>CommandAllowList</name>
    <message>
        <source>git subcommand is missing</source>
        <translation>git 缺少子命令</translation>
    </message>
    <message>
        <source>Read-only version/help query</source>
        <translation>只读的版本/帮助查询</translation>
    </message>
    <message>
        <source>Switches the repository or injects configuration; needs manual confirmation</source>
        <translation>切换仓库或注入配置，需要人工确认</translation>
    </message>
    <message>
        <source>Contains an unrecognized git global option</source>
        <translation>包含未识别的 git 全局选项</translation>
    </message>
    <message>
        <source>No git subcommand specified</source>
        <translation>未指定 git 子命令</translation>
    </message>
    <message>
        <source>Contains options that may run external programs or read/write files outside the project</source>
        <translation>包含可能执行外部程序或读写工程外文件的选项</translation>
    </message>
    <message>
        <source>Read-only query; writes no files and uses no network</source>
        <translation>只读查询，不写文件、不联网</translation>
    </message>
    <message>
        <source>Deletes or rewrites branches</source>
        <translation>会删除或改写分支</translation>
    </message>
    <message>
        <source>Read-only branch query</source>
        <translation>只读查询分支</translation>
    </message>
    <message>
        <source>Creates a branch</source>
        <translation>会创建分支</translation>
    </message>
    <message>
        <source>Deletes tags</source>
        <translation>会删除标签</translation>
    </message>
    <message>
        <source>Read-only tag query</source>
        <translation>只读查询标签</translation>
    </message>
    <message>
        <source>Creates a tag</source>
        <translation>会创建标签</translation>
    </message>
    <message>
        <source>Read-only remote configuration query</source>
        <translation>只读查询远端配置</translation>
    </message>
    <message>
        <source>Contacts the remote repository</source>
        <translation>会访问远端仓库</translation>
    </message>
    <message>
        <source>Modifies the remote configuration</source>
        <translation>会修改远端配置</translation>
    </message>
    <message>
        <source>Modifies the local or global git configuration</source>
        <translation>会修改本机或全局 git 配置</translation>
    </message>
    <message>
        <source>Read-only git configuration query</source>
        <translation>只读查询 git 配置</translation>
    </message>
    <message>
        <source>Writes the repository configuration</source>
        <translation>会写入仓库配置</translation>
    </message>
    <message>
        <source>Read-only stash query</source>
        <translation>只读查询 stash</translation>
    </message>
    <message>
        <source>Discards stash contents</source>
        <translation>会丢弃 stash 内容</translation>
    </message>
    <message>
        <source>Modifies the stash</source>
        <translation>会修改 stash</translation>
    </message>
    <message>
        <source>Read-only reflog query</source>
        <translation>只读查询 reflog</translation>
    </message>
    <message>
        <source>Deletes reflog entries</source>
        <translation>会删除 reflog 记录</translation>
    </message>
    <message>
        <source>Modifies the reflog</source>
        <translation>会修改 reflog</translation>
    </message>
    <message>
        <source>Read-only worktree query</source>
        <translation>只读查询 worktree</translation>
    </message>
    <message>
        <source>Creates a worktree</source>
        <translation>会创建 worktree</translation>
    </message>
    <message>
        <source>Deletes or rewrites worktrees</source>
        <translation>会删除或改写 worktree</translation>
    </message>
    <message>
        <source>Read-only submodule query</source>
        <translation>只读查询子模块</translation>
    </message>
    <message>
        <source>Runs commands or contacts remote submodules</source>
        <translation>会执行命令或访问远端子模块</translation>
    </message>
    <message>
        <source>Removes the submodule working tree</source>
        <translation>会移除子模块工作区</translation>
    </message>
    <message>
        <source>Modifies the submodule configuration</source>
        <translation>会修改子模块配置</translation>
    </message>
    <message>
        <source>Read-only git notes query</source>
        <translation>只读查询 git notes</translation>
    </message>
    <message>
        <source>Modifies git notes</source>
        <translation>会修改 git notes</translation>
    </message>
    <message>
        <source>Uses the network, rewrites history or handles credentials</source>
        <translation>会联网、改写历史或处理凭据</translation>
    </message>
    <message>
        <source>Only previews what clean would remove; deletes nothing</source>
        <translation>只预览清理结果，不删除文件</translation>
    </message>
    <message>
        <source>Deletes untracked files</source>
        <translation>会删除未跟踪文件</translation>
    </message>
    <message>
        <source>Discards workspace changes</source>
        <translation>会丢弃工作区改动</translation>
    </message>
    <message>
        <source>Moves branches or the index</source>
        <translation>会移动分支或索引</translation>
    </message>
    <message>
        <source>May overwrite or discard workspace changes</source>
        <translation>可能覆盖或丢弃工作区改动</translation>
    </message>
    <message>
        <source>Switches branches or restores files</source>
        <translation>会切换分支或恢复文件</translation>
    </message>
    <message>
        <source>Overwrites workspace files</source>
        <translation>会覆盖工作区文件</translation>
    </message>
    <message>
        <source>Switches branches</source>
        <translation>会切换分支</translation>
    </message>
    <message>
        <source>Modifies the index</source>
        <translation>会修改索引</translation>
    </message>
    <message>
        <source>Deletes workspace files</source>
        <translation>会删除工作区文件</translation>
    </message>
    <message>
        <source>Modifies the repository or workspace</source>
        <translation>会修改仓库或工作区</translation>
    </message>
    <message>
        <source>Contacts the remote and updates local refs</source>
        <translation>会访问远端并更新本地引用</translation>
    </message>
    <message>
        <source>Unrecognized git subcommand, treated as high risk</source>
        <translation>未识别的 git 子命令，按高风险处理</translation>
    </message>
    <message>
        <source>An interactive interpreter may stay open for a long time</source>
        <translation>交互式解释器可能长时间不退出</translation>
    </message>
    <message>
        <source>Runs arbitrary Python code</source>
        <translation>会执行任意 Python 代码</translation>
    </message>
    <message>
        <source>Runs test code from the project</source>
        <translation>会执行工程内测试代码</translation>
    </message>
    <message>
        <source>Loads and runs an arbitrary Python module</source>
        <translation>会加载并执行任意 Python 模块</translation>
    </message>
    <message>
        <source>Runs code from standard input</source>
        <translation>从标准输入执行代码</translation>
    </message>
    <message>
        <source>Runs a script from the project</source>
        <translation>会执行工程内脚本</translation>
    </message>
    <message>
        <source>Cannot tell what Python will run</source>
        <translation>无法确认 Python 将执行什么</translation>
    </message>
    <message>
        <source>No adb subcommand specified</source>
        <translation>未指定 adb 子命令</translation>
    </message>
    <message>
        <source>Read-only device status query</source>
        <translation>只读查询设备状态</translation>
    </message>
    <message>
        <source>Reads the log once</source>
        <translation>一次性读取日志</translation>
    </message>
    <message>
        <source>Streams the log continuously and may not exit</source>
        <translation>会持续读取日志，可能不退出</translation>
    </message>
    <message>
        <source>Modifies the device or runs commands on it</source>
        <translation>会修改设备或执行设备端命令</translation>
    </message>
    <message>
        <source>Operates on the device</source>
        <translation>会操作设备</translation>
    </message>
    <message>
        <source>Runs scripts or installs files</source>
        <translation>会执行脚本或安装文件</translation>
    </message>
    <message>
        <source>Configures or builds the project</source>
        <translation>会配置或构建工程</translation>
    </message>
    <message>
        <source>Deletes build artifacts</source>
        <translation>会删除构建产物</translation>
    </message>
    <message>
        <source>Read-only build graph query</source>
        <translation>只读查询构建图</translation>
    </message>
    <message>
        <source>Builds the project</source>
        <translation>会构建工程</translation>
    </message>
    <message>
        <source>Writes to system directories</source>
        <translation>会写入系统目录</translation>
    </message>
    <message>
        <source>Only lists test cases</source>
        <translation>只列出测试用例</translation>
    </message>
    <message>
        <source>Runs tests</source>
        <translation>会执行测试</translation>
    </message>
    <message>
        <source>Runs build tasks</source>
        <translation>会执行构建任务</translation>
    </message>
    <message>
        <source>Uses the network or modifies dependencies</source>
        <translation>会联网或修改依赖</translation>
    </message>
    <message>
        <source>Builds or tests the project</source>
        <translation>会构建或测试工程</translation>
    </message>
    <message>
        <source>Read-only version query</source>
        <translation>只读的版本查询</translation>
    </message>
    <message>
        <source>Runs code or accesses the network</source>
        <translation>会执行代码或访问网络</translation>
    </message>
    <message>
        <source>Uses the network or runs install scripts</source>
        <translation>会联网或执行安装脚本</translation>
    </message>
    <message>
        <source>Runs project scripts</source>
        <translation>会运行工程脚本</translation>
    </message>
    <message>
        <source>Runs project code</source>
        <translation>会执行工程代码</translation>
    </message>
    <message>
        <source>Compiles and writes output files</source>
        <translation>会编译并写输出文件</translation>
    </message>
    <message>
        <source>Unrecognized program, treated as high risk</source>
        <translation>未识别的程序，按高风险处理</translation>
    </message>
    <message>
        <source>Deletes or overwrites files, destroys devices or changes system state</source>
        <translation>会删除或覆写文件、销毁设备或改变系统状态</translation>
    </message>
    <message>
        <source>Recursively changes permissions or ownership, possibly affecting files outside the project</source>
        <translation>递归修改权限或属主，可能波及工程外文件</translation>
    </message>
    <message>
        <source>find deletes files or runs external programs</source>
        <translation>find 会删除文件或执行外部程序</translation>
    </message>
    <message>
        <source>rsync --delete removes extra files at the destination</source>
        <translation>rsync --delete 会删除目标端多余文件</translation>
    </message>
    <message>
        <source>git rm deletes workspace files</source>
        <translation>git rm 会删除工作区文件</translation>
    </message>
    <message>
        <source>git reset --hard discards workspace changes</source>
        <translation>git reset --hard 会丢弃工作区改动</translation>
    </message>
    <message>
        <source>git clean deletes untracked files</source>
        <translation>git clean 会删除未跟踪文件</translation>
    </message>
    <message>
        <source>Force push rewrites the remote history</source>
        <translation>强制推送会改写远端历史</translation>
    </message>
    <message>
        <source>Deletes a branch</source>
        <translation>会删除分支</translation>
    </message>
    <message>
        <source>git checkout overwrites workspace files</source>
        <translation>git checkout 会覆盖工作区文件</translation>
    </message>
    <message>
        <source>git restore overwrites workspace files</source>
        <translation>git restore 会覆盖工作区文件</translation>
    </message>
    <message>
        <source>Discards stash entries</source>
        <translation>会丢弃暂存记录</translation>
    </message>
</context>
<context>
    <name>CommandAllowListDialog</name>
    <message>
        <source>Command allow list</source>
        <translation>命令白名单</translation>
    </message>
    <message>
        <source>Commands that hit the allow list no longer show a dialog; the AI panel leaves a note instead. Most entries require the program name, all arguments and the working directory to match exactly; git read-only subcommands (status, log, diff, show, etc.) are allowed by &quot;subcommand + same project directory&quot;, so different arguments still match, but options such as --exec-path, --git-dir or --output still require confirmation command by command, as do write subcommands (commit, merge, push, etc.). Permanent entries expire after 30 days without use; programs that run scripts or build files from the project (make, gradlew, npm, etc.) are only allowed for the current run.</source>
        <translation>命中白名单的命令不再弹窗，AI 面板会留下一条提示。多数条目要求程序名、全部参数与工作目录完全一致；git 的只读子命令（status、log、diff、show 等）按「子命令 + 同一工程目录」放行，参数不同也算命中，但命令里出现 --exec-path、--git-dir、--output 等选项时仍逐条确认，写操作子命令（commit、merge、push 等）也仍要求整条命令一致。永久条目 30 天未使用自动失效；会执行工程内脚本或构建文件的程序（make、gradlew、npm 等）只允许本次运行内放行。</translation>
    </message>
    <message>
        <source>Allow all commands (only destructive ones such as rm, dd or git reset --hard still need confirmation)</source>
        <translation>放行所有命令（仅 rm、dd、git reset --hard 等破坏性命令仍需确认）</translation>
    </message>
    <message>
        <source>Applies globally and stays on when you switch projects. While enabled, the program allow list no longer applies and commands for building, testing or querying run directly; commands that delete or overwrite data, such as rm, dd, mkfs, truncate or git reset --hard, still show a dialog every time.</source>
        <translation>全局生效，换工程后保持。开启后不再受程序白名单限制，编译、测试、查询等命令直接执行；rm、dd、mkfs、truncate、git reset --hard 等会删除或覆写数据的命令仍逐条弹窗。</translation>
    </message>
    <message>
        <source>Program</source>
        <translation>程序</translation>
    </message>
    <message>
        <source>Arguments</source>
        <translation>参数</translation>
    </message>
    <message>
        <source>Working directory</source>
        <translation>工作目录</translation>
    </message>
    <message>
        <source>Scope / Usage</source>
        <translation>范围 / 使用</translation>
    </message>
    <message>
        <source>Close</source>
        <translation>关闭</translation>
    </message>
    <message>
        <source>Remove selected</source>
        <translation>移除所选</translation>
    </message>
    <message>
        <source>Clear all</source>
        <translation>全部清空</translation>
    </message>
    <message>
        <source>%1 · %2 · used %3 times · %4</source>
        <translation>%1 · %2 · 用过 %3 次 · %4</translation>
    </message>
    <message>
        <source>(no allow records for the current project)</source>
        <translation>（当前工程没有放行记录）</translation>
    </message>
</context>
<context>
    <name>CommandRunner</name>
    <message>
        <source>There are staged changes that have not been applied yet (%1). Call commit_edits first so the user can confirm applying them, then start the build again; otherwise the build or test still uses the old code on disk.</source>
        <translation>有尚未应用的暂存修改（%1）。请先调用 commit_edits 让用户确认应用这些修改，再重新发起构建；否则构建/测试仍在使用磁盘上的旧代码。</translation>
    </message>
    <message>
        <source>All commands allowed (except destructive ones): %1</source>
        <translation>已放行所有命令（破坏性命令除外）：%1</translation>
    </message>
    <message>
        <source>Allowed automatically by the command allow list: %1</source>
        <translation>已按命令白名单自动放行：%1</translation>
    </message>
    <message>
        <source>The model rated this a higher risk than the local assessment: %1</source>
        <translation>模型自评为更高风险；本地评估：%1</translation>
    </message>
    <message>
        <source>Low-risk command allowed automatically (%1): %2</source>
        <translation>已自动放行低风险命令（%1）：%2</translation>
    </message>
    <message>
        <source>Allowed a python call already confirmed in this session: %1</source>
        <translation>已放行本会话确认过的 python 调用：%1</translation>
    </message>
</context>
<context>
    <name>ExternalCommandProvider</name>
    <message>
        <source>…(truncated)</source>
        <translation>…(截断)</translation>
    </message>
    <message>
        <source>The previous request is still running</source>
        <translation>上一个请求尚未结束</translation>
    </message>
    <message>
        <source>No external command configured; set one in AI Settings</source>
        <translation>尚未配置外部命令，请在 AI 设置中填写</translation>
    </message>
    <message>
        <source>The external command is empty</source>
        <translation>外部命令为空</translation>
    </message>
    <message>
        <source>The previous traecli session expired; resending the conversation context this round</source>
        <translation>上一轮 traecli 会话已失效，本轮重发历史上下文</translation>
    </message>
    <message>
        <source>Cannot start command: %1</source>
        <translation>无法启动命令：%1</translation>
    </message>
    <message>
        <source>The external command reported an error</source>
        <translation>外部命令报告错误</translation>
    </message>
    <message>
        <source>Still working…</source>
        <translation>正在继续处理…</translation>
    </message>
    <message>
        <source>Running command: %1</source>
        <translation>正在执行命令：%1</translation>
    </message>
    <message>
        <source>Running command…</source>
        <translation>正在执行命令…</translation>
    </message>
    <message>
        <source>Thinking…</source>
        <translation>正在思考…</translation>
    </message>
    <message>
        <source>Background task finished</source>
        <translation>后台任务已结束</translation>
    </message>
    <message>
        <source>Background task status: %1</source>
        <translation>后台任务状态：%1</translation>
    </message>
    <message>
        <source>Failed to resume the traecli session; the expired session was cleared and the context will be resent next round</source>
        <translation>续接 traecli 会话失败，已清除失效会话；下一轮将重发历史上下文</translation>
    </message>
    <message>
        <source>The command terminated abnormally (exit code %1)</source>
        <translation>命令异常结束（退出码 %1）</translation>
    </message>
    <message>
        <source>The traecli session ended unexpectedly</source>
        <translation>traecli 会话意外结束</translation>
    </message>
    <message>
        <source>traecli did not finish this turn; it may have failed during a tool call</source>
        <translation>traecli 本轮未完成，可能在工具调用阶段失败</translation>
    </message>
    <message>
        <source>traecli returned no final answer (it may be unable to read files because the local sandbox is unavailable). Tick &quot;Attach current file&quot; and retry.</source>
        <translation>traecli 没有返回最终回答（可能因本机沙箱不可用而无法读取文件），请勾选「附带当前文件」后重试。</translation>
    </message>
    <message>
        <source>Request hit a transient network/sign-in error; retrying once automatically in %1 seconds: %2</source>
        <translation>请求遇到临时网络/登录错误，%1 秒后自动重试一次：%2</translation>
    </message>
    <message>
        <source>This round was interrupted by a timeout; resuming the traecli session automatically in %1 seconds (%2)</source>
        <translation>本轮因超时中断，%1 秒后自动续接 traecli 会话继续（%2）</translation>
    </message>
    <message>
        <source>Execution timed out (over %1 seconds accumulated outside tool execution; last event: %2)</source>
        <translation>执行超时（工具执行以外累计超过 %1 秒；最后事件：%2）</translation>
    </message>
    <message>
        <source>None</source>
        <translation>无</translation>
    </message>
    <message>
        <source>; already auto-resumed once, not resuming again</source>
        <translation>；已自动续跑过一次，不再续跑</translation>
    </message>
    <message>
        <source>Execution timed out (no output for over %1 seconds; last event: %2; unfinished tools: %3; %4 seconds elapsed this round)</source>
        <translation>执行超时（超过 %1 秒没有任何输出；最后事件：%2；未完成工具：%3；本轮已运行 %4 秒）</translation>
    </message>
    <message>
        <source>Session established</source>
        <translation>会话已建立</translation>
    </message>
    <message>
        <source>Usage record received</source>
        <translation>收到用量记录</translation>
    </message>
    <message>
        <source>This turn completed</source>
        <translation>本轮已结束</translation>
    </message>
    <message>
        <source>This turn failed</source>
        <translation>本轮失败</translation>
    </message>
    <message>
        <source>Started running a command</source>
        <translation>开始执行命令</translation>
    </message>
    <message>
        <source>Command completed</source>
        <translation>命令执行完成</translation>
    </message>
    <message>
        <source>Started modifying files</source>
        <translation>开始修改文件</translation>
    </message>
    <message>
        <source>File changes completed</source>
        <translation>文件修改完成</translation>
    </message>
    <message>
        <source>Reply received</source>
        <translation>收到回复</translation>
    </message>
    <message>
        <source>Model is thinking</source>
        <translation>模型正在思考</translation>
    </message>
    <message>
        <source>Background task notification</source>
        <translation>后台任务通知</translation>
    </message>
    <message>
        <source>Consumed tokens %1 (input %2 / output %3) · %4 model calls · %5 tools · %6 seconds elapsed</source>
        <translation>已消耗 tokens %1（输入 %2 / 输出 %3）· 模型调用 %4 次 · 工具 %5 次 · 已运行 %6 秒</translation>
    </message>
    <message>
        <source>%1 consecutive tool calls without any file change; if this turn times out, it will not auto-resume</source>
        <translation>已连续执行 %1 次工具调用却没有改动任何文件；若本轮超时，将不再自动续跑</translation>
    </message>
    <message>
        <source>%1 consecutive tool calls with no file changes; treating this as spinning in place and not auto-resuming (to avoid burning more tokens)</source>
        <translation>已连续 %1 次工具调用没有任何文件改动，判定为原地排查，不再自动续跑（以免继续消耗 token）</translation>
    </message>
    <message>
        <source>Execution timed out (over %1 seconds accumulated outside tool execution; last event: %2; %3)</source>
        <translation>执行超时（工具执行以外累计超过 %1 秒；最后事件：%2；%3）</translation>
    </message>
    <message>
        <source>. Send &quot;Continue&quot; to keep going</source>
        <translation>。如需继续请发送“继续”</translation>
    </message>
    <message>
        <source>Execution timed out (no output for over %1 seconds; last event: %2; unfinished tools: %3; %4 seconds elapsed this round; %5)</source>
        <translation>执行超时（超过 %1 秒没有任何输出；最后事件：%2；未完成工具：%3；本轮已运行 %4 秒；%5）</translation>
    </message>
    <message>
        <source>Tool execution timed out (no completion event after over %1 seconds; last event: %2; %3)</source>
        <translation>工具执行超时（超过 %1 秒仍未收到工具完成事件；最后事件：%2；%3）</translation>
    </message>
</context>
<context>
    <name>HexEditor</name>
    <message>
        <source>Cannot open file: </source>
        <translation>无法打开文件：</translation>
    </message>
    <message>
        <source>File has no associated path</source>
        <translation>文件尚未关联路径</translation>
    </message>
    <message>
        <source>Cannot write file: </source>
        <translation>无法写入文件：</translation>
    </message>
</context>
<context>
    <name>HttpStreamTransport</name>
    <message>
        <source>Canceled: the certificate fingerprint of the first connection was not trusted, so the request was not sent.</source>
        <translation>已取消：未信任首次连接的证书指纹，请求未发送。</translation>
    </message>
    <message>
        <source>Aborted: the certificate fingerprint was not updated, so this request was not sent.</source>
        <translation>已中止：未更新证书指纹，本次请求未发送。</translation>
    </message>
    <message>
        <source>Request failed (%1); retrying in %2 s (attempt %3/%4)</source>
        <translation>请求失败（%1），%2 秒后重试（第 %3/%4 次）</translation>
    </message>
    <message>
        <source>Connection idle timeout (no data for over %1 s)</source>
        <translation>连接空闲超时（超过 %1 秒没有收到数据）</translation>
    </message>
    <message>
        <source>Failed to parse the response</source>
        <translation>响应解析失败</translation>
    </message>
    <message>
        <source>The response contains no usable content</source>
        <translation>响应中没有可用的内容</translation>
    </message>
    <message>
        <source>Response too large (over %1 MB), aborted</source>
        <translation>响应数据过大（超过 %1 MB），已中止</translation>
    </message>
    <message>
        <source>The API returned an unknown error</source>
        <translation>接口返回未知错误</translation>
    </message>
</context>
<context>
    <name>IndexBuilder</name>
    <message>
        <source>Cannot read index file: </source>
        <translation>无法读取索引文件：</translation>
    </message>
    <message>
        <source>Cannot write index file: </source>
        <translation>无法写入索引文件：</translation>
    </message>
    <message>
        <source>Failed to write index file: </source>
        <translation>写入索引文件失败：</translation>
    </message>
</context>
<context>
    <name>LspClient</name>
    <message>
        <source>No LSP server program configured</source>
        <translation>未配置 LSP 服务程序</translation>
    </message>
    <message>
        <source>Failed to start the LSP server: %1</source>
        <translation>LSP 服务启动失败：%1</translation>
    </message>
    <message>
        <source>The LSP server exited</source>
        <translation>LSP 服务已退出</translation>
    </message>
    <message>
        <source>The LSP server exited unexpectedly (code=%1)</source>
        <translation>LSP 服务异常退出（code=%1）</translation>
    </message>
    <message>
        <source>LSP initialization timed out</source>
        <translation>LSP 初始化超时</translation>
    </message>
    <message>
        <source>The LSP server stopped</source>
        <translation>LSP 服务已停止</translation>
    </message>
    <message>
        <source>LSP initialization failed: %1</source>
        <translation>LSP 初始化失败：%1</translation>
    </message>
</context>
<context>
    <name>LspManager</name>
    <message>
        <source>clangd not found; C/C++ diagnostics are disabled</source>
        <translation>未找到 clangd，C/C++ 诊断已关闭</translation>
    </message>
    <message>
        <source>clangd ready (diagnostics/hover/completion/rename)</source>
        <translation>clangd 已就绪（诊断/悬停/补全/重命名）</translation>
    </message>
    <message>
        <source>Failed to start clangd: %1</source>
        <translation>clangd 启动失败：%1</translation>
    </message>
</context>
<context>
    <name>MainWindow</name>
    <message>
        <source>Directory</source>
        <translation>目录</translation>
    </message>
    <message>
        <source>Close File</source>
        <translation>关闭文件</translation>
    </message>
    <message>
        <source>Filter symbols (by name)</source>
        <translation>过滤符号（按名称）</translation>
    </message>
    <message>
        <source>Filter file names (e.g. *.java)</source>
        <translation>过滤文件名（支持 *.java）</translation>
    </message>
    <message>
        <source>Name</source>
        <translation>名称</translation>
    </message>
    <message>
        <source>Type</source>
        <translation>类型</translation>
    </message>
    <message>
        <source>Line</source>
        <translation>行</translation>
    </message>
    <message>
        <source>Files</source>
        <translation>文件</translation>
    </message>
    <message>
        <source>Content</source>
        <translation>内容</translation>
    </message>
    <message>
        <source>Symbols</source>
        <translation>符号</translation>
    </message>
    <message>
        <source>Files</source>
        <comment>file list tab</comment>
        <translation>文件</translation>
    </message>
    <message>
        <source>Current File Symbols</source>
        <translation>当前文件符号</translation>
    </message>
    <message>
        <source>Search Results</source>
        <translation>搜索结果</translation>
    </message>
    <message>
        <source>TLS certificate fingerprint changed</source>
        <translation>TLS 证书指纹变化</translation>
    </message>
    <message>
        <source>The public key fingerprint of the certificate presented in the TLS handshake with %1 does not match the saved value; the request was aborted before the API key and source code were sent.

This may be a server-certificate renewal or a CDN node switch, but it may also mean the connection is being replaced by an intermediate gateway. Assess the risk before deciding whether to update the fingerprint.</source>
        <translation>与 %1 的 TLS 握手证书公钥指纹与已保存值不一致，请求已在发送API 密钥和源码前中止。

这可能是服务端更换证书或 CDN 节点切换，也可能意味着连接被中间网关替换。请先确认风险，再决定是否更新指纹。</translation>
    </message>
    <message>
        <source>Review differences and decide…</source>
        <translation>查看差异与处理…</translation>
    </message>
    <message>
        <source>Abort (recommended)</source>
        <translation>中止（推荐）</translation>
    </message>
    <message>
        <source>Certificate fingerprint updated</source>
        <translation>已更新证书指纹</translation>
    </message>
    <message>
        <source>Saved the fingerprint of this certificate; retrying the request.</source>
        <translation>已保存本次证书指纹，正在重试本次请求。</translation>
    </message>
    <message>
        <source>The AI asks to apply the changes staged in this turn:

%1</source>
        <translation>AI 请求应用本轮暂存的修改：

%1</translation>
    </message>
    <message>
        <source>

Model note: %1</source>
        <translation>

模型说明：%1</translation>
    </message>
    <message>
        <source>

Once confirmed, the changes are written to disk immediately and the AI can keep building or testing within the same answer.</source>
        <translation>

确认后将立即写入磁盘，AI 可以在同一回答内继续编译或运行测试。</translation>
    </message>
    <message>
        <source>Apply AI changes</source>
        <translation>应用 AI 修改</translation>
    </message>
    <message>
        <source>This answer has reached its call budget: %1.

</source>
        <translation>本次回答已达到调用预算：%1。

</translation>
    </message>
    <message>
        <source>%1 rounds of tool calls have been made, with %2 input tokens in total.

</source>
        <translation>已发起 %1 轮工具调用，累计输入 %2 token。

</translation>
    </message>
    <message>
        <source>Budget extensions: %1/%2 used, %3 remaining.

</source>
        <translation>预算追加：已用 %1/%2 次，剩余 %3 次。

</translation>
    </message>
    <message>
        <source>The recommended number of budget extensions (%1) has been exceeded. Continuing will still extend the budget, but the cost will rise noticeably; the decision is yours.

</source>
        <translation>已超过推荐的追加次数（%1 次）。继续仍会追加预算，但成本会明显上升，是否继续由你决定。

</translation>
    </message>
    <message>
        <source>&quot;Continue&quot; adds budget and keeps going; &quot;Stop and summarize&quot; makes the model wrap up with the results it already has.</source>
        <translation>「继续执行」将追加预算后接着做；「停止并总结」会让模型基于已有结果结束本次回答。</translation>
    </message>
    <message>
        <source>The AI call budget has been reached</source>
        <translation>AI 调用预算已到</translation>
    </message>
    <message>
        <source>Continue</source>
        <translation>继续执行</translation>
    </message>
    <message>
        <source>Continue (beyond recommended extensions)</source>
        <translation>继续执行（超出推荐次数）</translation>
    </message>
    <message>
        <source>Stop and summarize</source>
        <translation>停止并总结</translation>
    </message>
    <message>
        <source>AI Assistant</source>
        <translation>AI 助手</translation>
    </message>
    <message>
        <source>Panels</source>
        <translation>面板</translation>
    </message>
    <message>
        <source>&amp;File</source>
        <translation>文件(&amp;F)</translation>
    </message>
    <message>
        <source>Open Directory...</source>
        <translation>打开目录...</translation>
    </message>
    <message>
        <source>Recent Directories</source>
        <translation>最近打开的目录</translation>
    </message>
    <message>
        <source>Open File...</source>
        <translation>打开文件...</translation>
    </message>
    <message>
        <source>Close Directory</source>
        <translation>关闭目录</translation>
    </message>
    <message>
        <source>Save File</source>
        <translation>保存文件</translation>
    </message>
    <message>
        <source>Exit</source>
        <translation>退出</translation>
    </message>
    <message>
        <source>&amp;Index</source>
        <translation>索引(&amp;I)</translation>
    </message>
    <message>
        <source>Reindex Current File</source>
        <translation>重新索引当前文件</translation>
    </message>
    <message>
        <source>Rebuild Index</source>
        <translation>重建索引</translation>
    </message>
    <message>
        <source>&amp;Language</source>
        <translation>语言(&amp;L)</translation>
    </message>
    <message>
        <source>Simplified Chinese</source>
        <translation>简体中文</translation>
    </message>
    <message>
        <source>English</source>
        <translation>English</translation>
    </message>
    <message>
        <source>Español</source>
        <translation>Español</translation>
    </message>
    <message>
        <source>Português</source>
        <translation>Português</translation>
    </message>
    <message>
        <source>AI(&amp;A)</source>
        <translation>AI(&amp;A)</translation>
    </message>
    <message>
        <source>Explain selected code</source>
        <translation>解释选中代码</translation>
    </message>
    <message>
        <source>Edit history...</source>
        <translation>修改历史...</translation>
    </message>
    <message>
        <source>Custom commands</source>
        <translation>自定义命令</translation>
    </message>
    <message>
        <source>Roll back to checkpoint...</source>
        <translation>检查点回滚...</translation>
    </message>
    <message>
        <source>Resume unfinished run...</source>
        <translation>继续未完成的运行...</translation>
    </message>
    <message>
        <source>AI Settings...</source>
        <translation>AI 设置...</translation>
    </message>
    <message>
        <source>AI Model Settings...</source>
        <translation>AI 模型设置...</translation>
    </message>
    <message>
        <source>Command allow list...</source>
        <translation>命令白名单...</translation>
    </message>
    <message>
        <source>Verify changes (build / test)</source>
        <translation>验证改动（编译 / 测试）</translation>
    </message>
    <message>
        <source>AI backend</source>
        <translation>AI 后端</translation>
    </message>
    <message>
        <source>External command</source>
        <translation>外部命令</translation>
    </message>
    <message>
        <source>OpenAI-compatible API</source>
        <translation>OpenAI 兼容接口</translation>
    </message>
    <message>
        <source>tokens %1 (input %2 / output %3)</source>
        <translation>tokens %1（输入 %2 / 输出 %3）</translation>
    </message>
    <message>
        <source>tokens not reported</source>
        <translation>tokens 未上报</translation>
    </message>
    <message>
        <source>This turn: %1 · %2 tool calls</source>
        <translation>本轮用量：%1 · 工具 %2 次</translation>
    </message>
    <message>
        <source> · %1 rounds</source>
        <translation> · %1 轮</translation>
    </message>
    <message>
        <source>(average input per round %1)</source>
        <translation>（平均每轮输入 %1）</translation>
    </message>
    <message>
        <source> · %1 s active</source>
        <translation> · 活跃耗时 %1 秒</translation>
    </message>
    <message>
        <source> · including %1 s waiting for confirmations</source>
        <translation> · 含等待确认 %1 秒</translation>
    </message>
    <message>
        <source> · Cache hits %1 (%2%)</source>
        <translation> · 缓存命中 %1（%2%）</translation>
    </message>
    <message>
        <source> · Estimated cost ¥%1</source>
        <translation> · 估算费用 ¥%1</translation>
    </message>
    <message>
        <source>%1 s</source>
        <translation>%1 秒</translation>
    </message>
    <message>
        <source>%1 min</source>
        <translation>%1 分</translation>
    </message>
    <message>
        <source>%1 h %2 min</source>
        <translation>%1 小时 %2 分</translation>
    </message>
    <message>
        <source>Today: input %1</source>
        <translation>任务当日：输入 %1</translation>
    </message>
    <message>
        <source> / %1</source>
        <translation> / %1</translation>
    </message>
    <message>
        <source> · Active %1</source>
        <translation> · 活跃 %1</translation>
    </message>
    <message>
        <source>Request completed · this round took %1</source>
        <translation>请求已完成 · 本轮用时 %1</translation>
    </message>
    <message>
        <source>Re-read %1 KB</source>
        <translation>重读 %1 KB</translation>
    </message>
    <message>
        <source>Repeated calls %1 times (%2 KB)</source>
        <translation>重复调用 %1 次（%2 KB）</translation>
    </message>
    <message>
        <source>Command output %1 KB</source>
        <translation>命令输出 %1 KB</translation>
    </message>
    <message>
        <source>%1 files changed on disk externally</source>
        <translation>外部改盘 %1 个文件</translation>
    </message>
    <message>
        <source>Syntax checks %1 (failed %2, fixed in round %3)</source>
        <translation>语法校验 %1 次（失败 %2，当轮修正 %3）</translation>
    </message>
    <message>
        <source>Needs confirmation %1 times</source>
        <translation>需确认 %1 次</translation>
    </message>
    <message>
        <source>Cost summary for this round: %1</source>
        <translation>本轮成本摘要：%1</translation>
    </message>
    <message>
        <source>Input per round: %1 (peak %2 tokens)</source>
        <translation>逐轮输入：%1（峰值 %2 tokens）</translation>
    </message>
    <message>
        <source>Cache hit per round: %1%</source>
        <translation>逐轮缓存命中：%1%</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points; history compaction likely broke the prefix cache)</source>
        <translation>（第%1轮回落 %2 个百分点，疑为历史压缩吃掉了前缀缓存）</translation>
    </message>
    <message>
        <source>Run suspended</source>
        <translation>运行已挂起</translation>
    </message>
    <message>
        <source>This answer reached the run limit and progress has been saved.
Continue the unfinished part now?</source>
        <translation>本次回答达到运行上限，进度已保存。
是否现在继续未完成的部分？</translation>
    </message>
    <message>
        <source>Failed: </source>
        <translation>执行失败：</translation>
    </message>
    <message>
        <source>&amp;View</source>
        <translation>视图(&amp;V)</translation>
    </message>
    <message>
        <source>Word Wrap</source>
        <translation>自动换行</translation>
    </message>
    <message>
        <source>Toolbar</source>
        <translation>工具栏</translation>
    </message>
    <message>
        <source>Back (Alt+←)</source>
        <translation>后退(Alt+←)</translation>
    </message>
    <message>
        <source>Forward (Alt+→)</source>
        <translation>前进(Alt+→)</translation>
    </message>
    <message>
        <source>Search text</source>
        <translation>搜索内容</translation>
    </message>
    <message>
        <source>Current File</source>
        <translation>当前文件</translation>
    </message>
    <message>
        <source>Current Subdirectory</source>
        <translation>当前子目录</translation>
    </message>
    <message>
        <source>All Files</source>
        <translation>所有文件</translation>
    </message>
    <message>
        <source>Case Sensitive</source>
        <translation>大小写敏感</translation>
    </message>
    <message>
        <source>Whole Word</source>
        <translation>全词匹配</translation>
    </message>
    <message>
        <source>Auto-save Workspace</source>
        <translation>自动保存工作区</translation>
    </message>
    <message>
        <source>When enabled, the last used directory is reopened automatically on next launch, along with its open files and cursor positions.</source>
        <translation>勾选后，下次启动会自动打开上次使用的目录，并恢复该目录下打开的文件与光标位置。</translation>
    </message>
    <message>
        <source>Search (F3)</source>
        <translation>搜索(F3)</translation>
    </message>
    <message>
        <source>Previous (F4)</source>
        <translation>上一个(F4)</translation>
    </message>
    <message>
        <source>Find (Ctrl+F)</source>
        <translation>查找(Ctrl+F)</translation>
    </message>
    <message>
        <source>Replace</source>
        <translation>替换</translation>
    </message>
    <message>
        <source>Find and replace (Ctrl+H)</source>
        <translation>查找并替换（Ctrl+H）</translation>
    </message>
    <message>
        <source>Go To (F5)</source>
        <translation>跳转(F5)</translation>
    </message>
    <message>
        <source>Wrap long lines to the window width in the text editor (Alt+Z)</source>
        <translation>文本编辑器按窗口宽度折行显示（Alt+Z）</translation>
    </message>
    <message>
        <source>HEX(F10)</source>
        <translation>HEX(F10)</translation>
    </message>
    <message>
        <source>Actual Pixels(F9)</source>
        <translation>原图(F9)</translation>
    </message>
    <message>
        <source>Browser (F11)</source>
        <translation>浏览器(F11)</translation>
    </message>
    <message>
        <source>Open the current HTML file in an external browser (F11)</source>
        <translation>用外部浏览器打开当前 HTML 文件（F11）</translation>
    </message>
    <message>
        <source>Format Code (F6)</source>
        <translation>代码整理(F6)</translation>
    </message>
    <message>
        <source>astyle not found; click to see installation instructions</source>
        <translation>未检测到 astyle，点击查看安装方式</translation>
    </message>
    <message>
        <source>Format the current code with astyle: %1</source>
        <translation>使用 astyle 整理当前代码：%1</translation>
    </message>
    <message>
        <source>Indexing %v / %m files</source>
        <translation>索引中 %v / %m 个文件</translation>
    </message>
    <message>
        <source>The last used directory no longer exists: %1</source>
        <translation>上次打开的目录已不存在：%1</translation>
    </message>
    <message>
        <source>clangd is not ready; cannot rename the symbol</source>
        <translation>clangd 未就绪，无法重命名符号</translation>
    </message>
    <message>
        <source>Rename symbol</source>
        <translation>重命名符号</translation>
    </message>
    <message>
        <source>Rename &quot;%1&quot; to:</source>
        <translation>将「%1」重命名为：</translation>
    </message>
    <message>
        <source>clangd returned no applicable rename result</source>
        <translation>clangd 没有返回可应用的重命名结果</translation>
    </message>
    <message>
        <source>Confirm rename</source>
        <translation>确认重命名</translation>
    </message>
    <message>
        <source>Rename symbol &quot;%1&quot; to &quot;%2&quot;; this affects %3 files and %4 edits.
Confirm to write to disk immediately; Ctrl+Z can undo per file.</source>
        <translation>将符号「%1」重命名为「%2」，涉及 %3 个文件、%4 处修改。
确认后立即写入磁盘，可用 Ctrl+Z 撤销单个文件。</translation>
    </message>
    <message>
        <source>Renamed &quot;%1&quot; -&gt; &quot;%2&quot;; updated %3 files</source>
        <translation>已重命名「%1」→「%2」，更新 %3 个文件</translation>
    </message>
    <message>
        <source>Failed to rename some files</source>
        <translation>部分文件重命名失败</translation>
    </message>
    <message>
        <source>Select some code in the editor first</source>
        <translation>请先在编辑器中选中代码</translation>
    </message>
    <message>
        <source>Please explain what this code does.</source>
        <translation>请解释这段代码的作用。</translation>
    </message>
    <message>
        <source>&quot;%1&quot; login; echo; echo &quot;Press Enter to close this window once you are logged in&quot;; read</source>
        <translation>&quot;%1&quot; login; echo; echo &quot;登录完成后按回车关闭本窗口&quot;; read</translation>
    </message>
    <message>
        <source>AI Sign-in</source>
        <translation>AI 登录</translation>
    </message>
    <message>
        <source>Command %1 was not found. Check the command in AI Settings or switch to another backend.</source>
        <translation>未找到 %1 命令，请检查「AI 设置」中的命令，或改用其他后端。</translation>
    </message>
    <message>
        <source>Checking AI sign-in status…</source>
        <translation>正在检查 AI 登录状态…</translation>
    </message>
    <message>
        <source>traecli is not signed in, so the AI request cannot be sent.</source>
        <translation>检测到 traecli 尚未登录，无法请求 AI。</translation>
    </message>
    <message>
        <source>Click &quot;Sign in&quot; to open a terminal running traecli login; resend your question after signing in.</source>
        <translation>点击「登录」会打开终端并执行 traecli login；登录完成后请重新发送问题。</translation>
    </message>
    <message>
        <source>Sign in</source>
        <translation>登录</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <source>Could not open a terminal automatically. Run manually: %1 login</source>
        <translation>无法自动打开终端，请手动执行：%1 login</translation>
    </message>
    <message>
        <source>Sign-in terminal opened. Complete the sign-in, then resend your question.</source>
        <translation>已打开登录终端，请完成登录后重新发送问题。</translation>
    </message>
    <message>
        <source>(Put .md files in .handhammer/commands/)</source>
        <translation>（把 .md 放进 .handhammer/commands/）</translation>
    </message>
    <message>
        <source>The previous request is still running</source>
        <translation>上一个请求尚未结束</translation>
    </message>
    <message>
        <source>Please enter a question</source>
        <translation>请输入问题</translation>
    </message>
    <message>
        <source>Expanded custom command /%1</source>
        <translation>已展开自定义命令 /%1</translation>
    </message>
    <message>
        <source>Preparing the request…</source>
        <translation>正在准备请求…</translation>
    </message>
    <message>
        <source>Canceled</source>
        <translation>已取消</translation>
    </message>
    <message>
        <source>%1 unfinished AI run(s) can be resumed from &quot;AI → Resume unfinished run&quot;</source>
        <translation>有 %1 个未完成的 AI 运行，可在「AI → 继续未完成的运行」中恢复</translation>
    </message>
    <message>
        <source>Open a project directory first</source>
        <translation>请先打开一个工程目录</translation>
    </message>
    <message>
        <source>Resume unfinished run</source>
        <translation>继续未完成的运行</translation>
    </message>
    <message>
        <source>Failed to read the run record: %1</source>
        <translation>无法读取运行记录：%1</translation>
    </message>
    <message>
        <source>There is no resumable AI run in this project.</source>
        <translation>当前工程没有可继续的 AI 运行。</translation>
    </message>
    <message>
        <source>Updated</source>
        <translation>更新时间</translation>
    </message>
    <message>
        <source>Status</source>
        <translation>状态</translation>
    </message>
    <message>
        <source>Rounds</source>
        <translation>轮次</translation>
    </message>
    <message>
        <source>Suspend reason</source>
        <translation>挂起原因</translation>
    </message>
    <message>
        <source>Run</source>
        <translation>运行</translation>
    </message>
    <message>
        <source>Interrupted</source>
        <translation>中断</translation>
    </message>
    <message>
        <source>Suspended</source>
        <translation>已挂起</translation>
    </message>
    <message>
        <source>Resume run</source>
        <translation>继续运行</translation>
    </message>
    <message>
        <source>This run has already finished; there is nothing to resume.</source>
        <translation>该运行已结束，无需继续。</translation>
    </message>
    <message>
        <source>This run was produced by the &quot;%1&quot; backend and cannot be resumed from the snapshot. Switch back to that backend and run it again.</source>
        <translation>该运行由「%1」后端产生，当前无法从快照继续。请回到原后端重新执行。</translation>
    </message>
    <message>
        <source>This run was produced by an API model. Continuing will switch the AI backend to &quot;OpenAI-compatible API&quot; and resume with the saved model configuration.

Continue?</source>
        <translation>该运行由 API 模型产生。继续将把 AI 后端切换到「OpenAI 兼容接口」，并使用已保存的模型配置继续执行。

是否继续？</translation>
    </message>
    <message>
        <source>Resume run %1 (%2)</source>
        <translation>继续运行 %1（%2）</translation>
    </message>
    <message>
        <source>Resume failed: %1</source>
        <translation>恢复失败：%1</translation>
    </message>
    <message>
        <source>AI settings saved</source>
        <translation>AI 设置已保存</translation>
    </message>
    <message>
        <source>AI model settings saved</source>
        <translation>AI 模型设置已保存</translation>
    </message>
    <message>
        <source>The context window may be set too large</source>
        <translation>上下文窗口可能配大了</translation>
    </message>
    <message>
        <source>The server reported that the context exceeds the window, but the configured window is %1 tokens and this request is locally estimated at about %2 tokens.

Change the context window of &quot;%3&quot; to %4 tokens?

This only affects that model; you can still adjust it later in &quot;AI Model Settings&quot;.</source>
        <translation>服务端报告上下文超出窗口，但当前配置的窗口是 %1 tokens，本次请求本地估算约 %2 tokens。

是否把「%3」的上下文窗口改为 %4 tokens？

只影响该模型；之后仍可在「AI 模型设置」里手动调整。</translation>
    </message>
    <message>
        <source>Adjust window</source>
        <translation>调整窗口</translation>
    </message>
    <message>
        <source>Keep as is</source>
        <translation>保持原样</translation>
    </message>
    <message>
        <source>Set the context window of &quot;%1&quot; to %2 tokens</source>
        <translation>已将「%1」的上下文窗口调整为 %2 tokens</translation>
    </message>
    <message>
        <source>Unnamed model</source>
        <translation>未命名模型</translation>
    </message>
    <message>
        <source>API model</source>
        <translation>API 模型</translation>
    </message>
    <message>
        <source>API model · %1</source>
        <translation>API 模型 · %1</translation>
    </message>
    <message>
        <source>API model · %1 · %2</source>
        <translation>API 模型 · %1 · %2</translation>
    </message>
    <message>
        <source>External command (not configured)</source>
        <translation>外部命令（未配置）</translation>
    </message>
    <message>
        <source>TRAE CLI</source>
        <translation>TRAE CLI</translation>
    </message>
    <message>
        <source>External command · %1</source>
        <translation>外部命令 · %1</translation>
    </message>
    <message>
        <source>Switch AI backend</source>
        <translation>切换 AI 后端</translation>
    </message>
    <message>
        <source>This session has already sent requests. After switching, subsequent requests in this session will use the new AI backend or model; accumulated tool state and cost statistics may no longer match.</source>
        <translation>当前会话已经发送过请求。切换后，本会话后续请求将使用新的 AI 后端或模型；已累积的工具状态与费用统计可能与之前不一致。</translation>
    </message>
    <message>
        <source>From: %1; to: %2</source>
        <translation>从：%1；到：%2</translation>
    </message>
    <message>
        <source>Switch</source>
        <translation>切换</translation>
    </message>
    <message>
        <source>New session and switch</source>
        <translation>新建会话并切换</translation>
    </message>
    <message>
        <source>Don&apos;t ask again</source>
        <translation>以后不再提示</translation>
    </message>
    <message>
        <source>AI backend: %1</source>
        <translation>AI 后端：%1</translation>
    </message>
    <message>
        <source>AI backend switched: %1 → %2</source>
        <translation>已切换 AI 后端：%1 → %2</translation>
    </message>
    <message>
        <source>Switched AI backend: %1</source>
        <translation>已切换 AI 后端：%1</translation>
    </message>
    <message>
        <source>Switched model: %1</source>
        <translation>已切换模型：%1</translation>
    </message>
    <message>
        <source>AI backend switched to: API model</source>
        <translation>已切换 AI 后端：API 模型</translation>
    </message>
    <message>
        <source>AI backend switched to: TRAE CLI</source>
        <translation>已切换 AI 后端：TRAE CLI</translation>
    </message>
    <message>
        <source>TRAE CLI model: default</source>
        <translation>TRAE CLI 模型：默认</translation>
    </message>
    <message>
        <source>TRAE CLI model: %1</source>
        <translation>TRAE CLI 模型：%1</translation>
    </message>
    <message>
        <source>traecli permission: read-only</source>
        <translation>traecli 权限：只读</translation>
    </message>
    <message>
        <source>traecli permission: full access (can read and modify files outside the project)</source>
        <translation>traecli 权限：完全访问（可读写工程外文件）</translation>
    </message>
    <message>
        <source>traecli permission: workspace writable</source>
        <translation>traecli 权限：工作区可写</translation>
    </message>
    <message>
        <source>Cannot create directory: %1</source>
        <translation>无法创建目录：%1</translation>
    </message>
    <message>
        <source>Cannot read file: %1 (%2)</source>
        <translation>无法读取文件：%1（%2）</translation>
    </message>
    <message>
        <source>Command allow list</source>
        <translation>命令白名单</translation>
    </message>
    <message>
        <source>Open a project directory first: the allow list is stored per project, and no command is allowed automatically while no project is open.</source>
        <translation>请先打开一个工程目录：白名单按工程分别保存，未打开工程时不会自动放行任何命令。</translation>
    </message>
    <message>
        <source>Verify changes</source>
        <translation>验证改动</translation>
    </message>
    <message>
        <source>Open a project directory first.</source>
        <translation>请先打开一个工程目录。</translation>
    </message>
    <message>
        <source>No CMake build directory was found. Configure it once first, for example:
cmake -B build</source>
        <translation>没有找到 CMake 构建目录。请先配置一次，例如：
cmake -B build</translation>
    </message>
    <message>
        <source>The current project is not a CMake project, so it cannot be built or tested yet.</source>
        <translation>当前工程不是 CMake 工程，暂时无法编译或运行测试。</translation>
    </message>
    <message>
        <source>
== Verification failed ==</source>
        <translation>
== 验证未通过 ==</translation>
    </message>
    <message>
        <source>
== Verification passed ==</source>
        <translation>
== 验证通过 ==</translation>
    </message>
    <message>
        <source>Verification failed</source>
        <translation>验证未通过</translation>
    </message>
    <message>
        <source>Verification passed</source>
        <translation>验证通过</translation>
    </message>
    <message>
        <source>
$ %1    (working directory: %2)</source>
        <translation>
$ %1    (工作目录：%2)</translation>
    </message>
    <message>
        <source>== Exit code 0 ==</source>
        <translation>== 退出码 0 ==</translation>
    </message>
    <message>
        <source>== Failed (exit code %1) ==</source>
        <translation>== 失败（退出码 %1）==</translation>
    </message>
    <message>
        <source>== Cannot start: %1 ==</source>
        <translation>== 无法启动：%1 ==</translation>
    </message>
    <message>
        <source>Roll back to checkpoint</source>
        <translation>检查点回滚</translation>
    </message>
    <message>
        <source>The current project directory is unavailable; workspace checkpoints cannot be used.</source>
        <translation>当前工程目录不可用，无法使用工作区检查点。</translation>
    </message>
    <message>
        <source>No workspace checkpoints yet.
One is created automatically before each AI request.</source>
        <translation>还没有工作区检查点。
每次向 AI 发起请求前会自动创建一个。</translation>
    </message>
    <message>
        <source>Failed to read checkpoints:
%1</source>
        <translation>读取检查点失败：
%1</translation>
    </message>
    <message>
        <source>%1  %2  %3</source>
        <translation>%1  %2  %3</translation>
    </message>
    <message>
        <source>Choose a checkpoint to roll back to:
A safety snapshot of the current workspace is created first.</source>
        <translation>选择要回滚到的检查点：
回滚前会为当前工作区再建一个安全快照。</translation>
    </message>
    <message>
        <source>Checkpoint %1 no longer exists; cannot roll back.</source>
        <translation>检查点 %1 已不存在，无法回滚。</translation>
    </message>
    <message>
        <source>Restore the workspace to checkpoint %1 (%2) and truncate the chat history to this request (keep the question and remove the answers after it).

Unsaved editor changes are not saved automatically; clean tabs will be reloaded after the rollback.
Continue?</source>
        <translation>将把工作区恢复到检查点 %1（%2），并把聊天记录截断到该请求（保留这条提问，删除其后的回答）。

未保存的编辑器修改不会被自动保存；回滚后已打开的干净标签页会重新载入。
确定继续吗？</translation>
    </message>
    <message>
        <source>The workspace will be restored to checkpoint %1 (%2).

Unsaved editor changes are not saved automatically; clean tabs that are open will be reloaded after the rollback.
Continue?</source>
        <translation>将把工作区恢复到检查点 %1（%2）。

未保存的编辑器修改不会被自动保存；回滚后已打开的干净标签页会重新载入。
确定继续吗？</translation>
    </message>
    <message>
        <source>

For non-git projects, rolling back deletes files created after the snapshot (excluded directories such as .handhammer, build directories and node_modules are unaffected).</source>
        <translation>

非 git 工程回滚会删除快照之后新建的文件（.handhammer、构建目录、node_modules 等排除目录不受影响）。</translation>
    </message>
    <message>
        <source>Confirm rollback</source>
        <translation>确认回滚</translation>
    </message>
    <message>
        <source>Pre-rollback safety snapshot</source>
        <translation>回滚前安全快照</translation>
    </message>
    <message>
        <source>Failed to create the pre-rollback safety snapshot; rollback canceled:
%1</source>
        <translation>创建回滚前安全快照失败，已取消回滚：
%1</translation>
    </message>
    <message>
        <source>Rollback failed (pre-rollback safety snapshot %1 was kept):
%2</source>
        <translation>回滚失败（回滚前安全快照 %1 已保留）：
%2</translation>
    </message>
    <message>
        <source>Rolled back to checkpoint %1 (pre-rollback safety snapshot: %2; reloaded %3 files)</source>
        <translation>已回滚到检查点 %1（回滚前安全快照：%2，重新载入 %3 个文件）</translation>
    </message>
    <message>
        <source>, and the chat history was truncated to this request</source>
        <translation>，聊天记录已截断到该请求</translation>
    </message>
    <message>
        <source>The file was modified by another program</source>
        <translation>文件已被其他程序修改</translation>
    </message>
    <message>
        <source>The file &quot;%1&quot; was modified by another program after it was opened.

Reloading discards the unsaved changes in the current tab; Force overwrite writes the current tab&apos;s contents back to disk.</source>
        <translation>文件「%1」在打开后已被其他程序修改。

重新载入会丢弃当前标签页里尚未保存的修改；强制覆盖会用当前标签页内容写回磁盘。</translation>
    </message>
    <message>
        <source>Reload</source>
        <translation>重新载入</translation>
    </message>
    <message>
        <source>Force overwrite</source>
        <translation>强制覆盖</translation>
    </message>
    <message>
        <source>Reloaded: %1</source>
        <translation>已重新载入：%1</translation>
    </message>
    <message>
        <source>Saved: %1</source>
        <translation>已保存：%1</translation>
    </message>
    <message>
        <source>Index Current File</source>
        <translation>创建当前文件索引</translation>
    </message>
    <message>
        <source>Not allowed to delete a file outside the current project: %1</source>
        <translation>不允许删除当前工程目录之外的文件：%1</translation>
    </message>
    <message>
        <source>Target is not a regular file; deletion cancelled: %1</source>
        <translation>目标不是普通文件，已取消删除：%1</translation>
    </message>
    <message>
        <source>The file was modified externally after the last record: %1</source>
        <translation>文件已在记录之后被外部修改：%1</translation>
    </message>
    <message>
        <source>Delete file</source>
        <translation>删除文件</translation>
    </message>
    <message>
        <source>The content of &quot;%1&quot; has been modified externally since the last record.
Deleting it will lose those changes. Delete anyway?</source>
        <translation>文件「%1」的内容在最后一次记录之后已被外部修改。
继续删除会丢失这些修改，仍要删除吗？</translation>
    </message>
    <message>
        <source>Cannot delete file: %1</source>
        <translation>无法删除文件：%1</translation>
    </message>
    <message>
        <source>Deleted the file created by AI: %1</source>
        <translation>已删除 AI 创建的文件：%1</translation>
    </message>
    <message>
        <source>Deleted file: %1</source>
        <translation>已删除文件：%1</translation>
    </message>
    <message>
        <source>Open with System Program</source>
        <translation>用系统程序打开</translation>
    </message>
    <message>
        <source>Open this file with the system default application</source>
        <translation>交给系统默认关联程序打开该文件</translation>
    </message>
    <message>
        <source>Update Index</source>
        <translation>更新索引</translation>
    </message>
    <message>
        <source>Add to Index</source>
        <translation>添加索引</translation>
    </message>
    <message>
        <source>Clear project index…</source>
        <translation>清空工程索引…</translation>
    </message>
    <message>
        <source>Delete the index file and clear symbol records; you can rebuild at any time</source>
        <translation>删除索引文件并清空符号记录，之后可随时重建</translation>
    </message>
    <message>
        <source>Remove This Directory&apos;s Index</source>
        <translation>删除该目录索引</translation>
    </message>
    <message>
        <source>Please open a directory first</source>
        <translation>请先打开一个目录</translation>
    </message>
    <message>
        <source>There are no indexable source files in this directory.</source>
        <translation>该目录下没有可索引的源码文件。</translation>
    </message>
    <message>
        <source>This directory has %1 source files, exceeding the per-operation limit of %2. Cannot add.
Please choose a smaller subdirectory.</source>
        <translation>该目录下共有 %1 个源码文件，超过单次上限 %2 个，无法添加。
请选择范围更小的子目录。</translation>
    </message>
    <message>
        <source>Indexing canceled. Finished work has been saved; you can continue next time.</source>
        <translation>索引已取消，已完成部分已保存，下次打开可继续</translation>
    </message>
    <message>
        <source>Added to index: %1 files / %2 keywords</source>
        <translation>已添加索引：%1 个文件 / %2 条关键词</translation>
    </message>
    <message>
        <source>Merged the directory index left over from last time</source>
        <translation>已并入上次未合并的目录索引</translation>
    </message>
    <message>
        <source>Index incomplete</source>
        <translation>索引未完成</translation>
    </message>
    <message>
        <source>Creating the index was not finished last time. Continue?</source>
        <translation>上次创建索引未完成，是否继续？</translation>
    </message>
    <message>
        <source>Yes</source>
        <translation>是</translation>
    </message>
    <message>
        <source>No</source>
        <translation>否</translation>
    </message>
    <message>
        <source>Discarded the incomplete index. You can rebuild it later.</source>
        <translation>已放弃未完成的索引，可稍后重新建立</translation>
    </message>
    <message>
        <source>Continuing indexing: %1 files already done</source>
        <translation>继续建立索引：上次已完成 %1 个文件</translation>
    </message>
    <message>
        <source>The project root index cannot be removed</source>
        <translation>工程根目录的索引不可删除</translation>
    </message>
    <message>
        <source>Removed index of directory: %1 (%2 files)</source>
        <translation>已删除该目录索引：%1（%2 个文件）</translation>
    </message>
    <message>
        <source>This project has no index to clear</source>
        <translation>当前工程没有可清空的索引</translation>
    </message>
    <message>
        <source>Clear project index</source>
        <translation>清空工程索引</translation>
    </message>
    <message>
        <source>Clear the index for the current project?

This deletes the index file and %1 symbol records (across %2 files). You can rebuild it later with &quot;Rebuild index&quot;.</source>
        <translation>确定清空当前工程的索引吗？

将删除索引文件与 %1 条符号记录（涉及 %2 个文件），之后可用「重建索引」重新建立。</translation>
    </message>
    <message>
        <source>Failed to delete the index file: %1</source>
        <translation>无法删除索引文件：%1</translation>
    </message>
    <message>
        <source>Project index cleared (previously %1 symbols); use &quot;Rebuild index&quot; to restore it</source>
        <translation>已清空工程索引（原 %1 条符号），可用「重建索引」恢复</translation>
    </message>
    <message>
        <source>  [Indexed]</source>
        <translation>  [已索引]</translation>
    </message>
    <message>
        <source>This directory is indexed; right-click to remove its index</source>
        <translation>该目录已加入索引，右键可删除其索引</translation>
    </message>
    <message>
        <source>  [Partial index]</source>
        <translation>  [部分索引]</translation>
    </message>
    <message>
        <source>Only some of the subdirectories of this directory are indexed</source>
        <translation>该目录下只有部分子目录已加入索引</translation>
    </message>
    <message>
        <source>Creating index</source>
        <translation>正在创建索引</translation>
    </message>
    <message>
        <source>Creating index: %1</source>
        <translation>正在创建索引：%1</translation>
    </message>
    <message>
        <source>Index created: %1</source>
        <translation>已创建索引：%1</translation>
    </message>
    <message>
        <source>Reindexed: %1</source>
        <translation>已重新索引：%1</translation>
    </message>
    <message>
        <source>Select Directory</source>
        <translation>选择目录</translation>
    </message>
    <message>
        <source>HandHammer — %1</source>
        <translation>HandHammer — %1</translation>
    </message>
    <message>
        <source>Opening directory, please wait...</source>
        <translation>正在打开目录，请稍候...</translation>
    </message>
    <message>
        <source>Opening</source>
        <translation>打开中</translation>
    </message>
    <message>
        <source>Opened directory: </source>
        <translation>已打开目录：</translation>
    </message>
    <message>
        <source>The index may be out of date</source>
        <translation>索引可能已过时</translation>
    </message>
    <message>
        <source>%1 files modified</source>
        <translation>修改 %1 个文件</translation>
    </message>
    <message>
        <source>%1 files deleted</source>
        <translation>删除 %1 个文件</translation>
    </message>
    <message>
        <source>%1 files added</source>
        <translation>新增 %1 个文件</translation>
    </message>
    <message>
        <source> etc.</source>
        <translation> 等</translation>
    </message>
    <message>
        <source>The disk contents do not match the index</source>
        <translation>磁盘内容与索引不一致</translation>
    </message>
    <message>
        <source>The index is out of sync with the disk (%1).
Update the index?</source>
        <translation>检测到索引与磁盘不一致（%1）。
是否更新索引？</translation>
    </message>
    <message>
        <source>Loaded index: %1 files / %2 keywords</source>
        <translation>已载入索引：%1 个文件 / %2 条关键词</translation>
    </message>
    <message>
        <source>No directory is currently open</source>
        <translation>当前没有打开目录</translation>
    </message>
    <message>
        <source>Directory closed</source>
        <translation>已关闭目录</translation>
    </message>
    <message>
        <source>Index complete: %1 files / %2 keywords in %3 s → %4</source>
        <translation>索引完成：%1 个文件 / %2 条关键词，耗时 %3 秒 → %4</translation>
    </message>
    <message>
        <source>Scanning directories...</source>
        <translation>正在扫描目录...</translation>
    </message>
    <message>
        <source>Scanning files %1 / %2</source>
        <translation>正在扫描文件 %1 / %2</translation>
    </message>
    <message>
        <source>Updating the index automatically…</source>
        <translation>正在自动更新索引…</translation>
    </message>
    <message>
        <source>%1 files are out of sync with the index; re-parsing them in the background.</source>
        <translation>检测到 %1 个文件和索引不一致，正在后台重解析。</translation>
    </message>
    <message>
        <source>Index updated automatically: %1 added, %2 modified, %3 deleted</source>
        <translation>索引已自动更新：新增 %1、修改 %2、删除 %3 个文件</translation>
    </message>
    <message>
        <source>No previous location to go back to</source>
        <translation>没有可后退的浏览位置</translation>
    </message>
    <message>
        <source>Back: %1 : %2</source>
        <translation>后退：%1 : %2</translation>
    </message>
    <message>
        <source>Forward: %1 : %2</source>
        <translation>前进：%1 : %2</translation>
    </message>
    <message>
        <source>%1 : %2 — %3</source>
        <translation>%1 : %2 — %3</translation>
    </message>
    <message>
        <source>Opened: %1</source>
        <translation>已打开：%1</translation>
    </message>
    <message>
        <source>&quot;%1&quot; not found in the index</source>
        <translation>索引中未找到 &quot;%1&quot;</translation>
    </message>
    <message>
        <source>Prototype</source>
        <translation>原型</translation>
    </message>
    <message>
        <source>Definition</source>
        <translation>定义</translation>
    </message>
    <message>
        <source>Go to %1: %2 — %3 : %4</source>
        <translation>跳转到%1：%2 — %3 : %4</translation>
    </message>
    <message>
        <source>%2 for &quot;%1&quot; (%3 matches)</source>
        <translation>&quot;%1&quot; 的%2（%3 处）</translation>
    </message>
    <message>
        <source>Found %2 %3 for &quot;%1&quot;. Choose one from the list above.</source>
        <translation>&quot;%1&quot; 匹配到 %2 处%3，请在上面列表中选择</translation>
    </message>
    <message>
        <source>Go to member definition: %1.%2 — %3 : %4</source>
        <translation>跳转到成员定义：%1.%2 — %3 : %4</translation>
    </message>
    <message>
        <source>The index is not ready yet. Please try again later.</source>
        <translation>索引尚未就绪，请稍候再试</translation>
    </message>
    <message>
        <source>Searching for callers of &quot;%1&quot;...</source>
        <translation>正在搜索 &quot;%1&quot; 的调用者...</translation>
    </message>
    <message>
        <source>Callers of &quot;%1&quot; (%2)</source>
        <translation>调用 &quot;%1&quot;（%2 处）</translation>
    </message>
    <message>
        <source>&quot;%1&quot; has %2 caller(s)</source>
        <translation>&quot;%1&quot; 命中 %2 处调用</translation>
    </message>
    <message>
        <source>The project index is not ready yet. Please try again later.</source>
        <translation>工程索引尚未就绪，请稍候再试</translation>
    </message>
    <message>
        <source>Please open a file first</source>
        <translation>请先打开一个文件</translation>
    </message>
    <message>
        <source>No match for &quot;%1&quot; in the current file</source>
        <translation>当前文件中没有找到 &quot;%1&quot;</translation>
    </message>
    <message>
        <source>Please enter search text</source>
        <translation>请输入搜索内容</translation>
    </message>
    <message>
        <source>Search is not supported in hex mode</source>
        <translation>十六进制模式不支持查找</translation>
    </message>
    <message>
        <source>No files to search</source>
        <translation>没有可搜索的文件</translation>
    </message>
    <message>
        <source>Searching for &quot;%2&quot; in [%1]...</source>
        <translation>正在「%1」中搜索 &quot;%2&quot;...</translation>
    </message>
    <message>
        <source>Search &quot;%1&quot; (%2, %3 matches)</source>
        <translation>搜索 &quot;%1&quot;（%2，%3 处）</translation>
    </message>
    <message>
        <source>&quot;%1&quot; matched %2 time(s)</source>
        <translation>&quot;%1&quot; 命中 %2 处</translation>
    </message>
    <message>
        <source>Find</source>
        <translation>查找内容</translation>
    </message>
    <message>
        <source>Replace with</source>
        <translation>替换为</translation>
    </message>
    <message>
        <source>Scope</source>
        <translation>范围</translation>
    </message>
    <message>
        <source>Replace Next</source>
        <translation>替换下一个</translation>
    </message>
    <message>
        <source>Replace All</source>
        <translation>全部替换</translation>
    </message>
    <message>
        <source>Close</source>
        <translation>关闭</translation>
    </message>
    <message>
        <source>Open a file in the text editor first</source>
        <translation>请先在文本编辑器中打开一个文件</translation>
    </message>
    <message>
        <source>Please enter text to find</source>
        <translation>请输入查找内容</translation>
    </message>
    <message>
        <source>&quot;%1&quot; not found</source>
        <translation>未找到 &quot;%1&quot;</translation>
    </message>
    <message>
        <source>Replaced 1 occurrence</source>
        <translation>已替换 1 处</translation>
    </message>
    <message>
        <source>No files to replace in</source>
        <translation>没有可替换的文件</translation>
    </message>
    <message>
        <source>Failed to write file: %1</source>
        <translation>写入文件失败：%1</translation>
    </message>
    <message>
        <source>No replaceable content found</source>
        <translation>未找到可替换的内容</translation>
    </message>
    <message>
        <source>Replace all complete: %1 occurrence(s) in %2 file(s)</source>
        <translation>全部替换完成：%1 处，涉及 %2 个文件</translation>
    </message>
    <message>
        <source> (%1 open file(s) can be undone with Ctrl+Z)</source>
        <translation>（其中 %1 个已打开文件可直接 Ctrl+Z 撤销）</translation>
    </message>
    <message>
        <source>Go to Line</source>
        <translation>跳转到行</translation>
    </message>
    <message>
        <source>Line number: </source>
        <translation>行号：</translation>
    </message>
    <message>
        <source>Jumped to line %1</source>
        <translation>跳转到第 %1 行</translation>
    </message>
    <message>
        <source>Switch Editor</source>
        <translation>切换编辑器</translation>
    </message>
    <message>
        <source>“%1” has unsaved changes that will be lost. Save first?</source>
        <translation>「%1」有未保存的修改，切换后将丢失。是否先保存？</translation>
    </message>
    <message>
        <source>Image Preview</source>
        <translation>图片预览</translation>
    </message>
    <message>
        <source>Hex Editor</source>
        <translation>十六进制编辑器</translation>
    </message>
    <message>
        <source>Text Editor</source>
        <translation>文本编辑器</translation>
    </message>
    <message>
        <source>Switched to %1: %2</source>
        <translation>已切换到%1：%2</translation>
    </message>
    <message>
        <source>The current file is not an HTML page</source>
        <translation>当前文件不是 HTML 网页</translation>
    </message>
    <message>
        <source>Open in Browser</source>
        <translation>在浏览器中打开</translation>
    </message>
    <message>
        <source>“%1” has unsaved changes; the browser will load the version on disk. Save first?</source>
        <translation>「%1」有未保存的修改，浏览器将读取磁盘上的版本。是否先保存？</translation>
    </message>
    <message>
        <source>No usable browser found; cannot open: %1</source>
        <translation>未找到可用的浏览器，无法打开：%1</translation>
    </message>
    <message>
        <source>the system default browser</source>
        <translation>系统默认浏览器</translation>
    </message>
    <message>
        <source>Opened %2 with %1</source>
        <translation>已用%1打开：%2</translation>
    </message>
    <message>
        <source>Fit to Window(F9)</source>
        <translation>预览(F9)</translation>
    </message>
    <message>
        <source>Image(F10)</source>
        <translation>图片(F10)</translation>
    </message>
    <message>
        <source>TXT(F10)</source>
        <translation>TXT(F10)</translation>
    </message>
    <message>
        <source>Format Code</source>
        <translation>代码整理</translation>
    </message>
    <message>
        <source>astyle (Artistic Style) was not found.

Please install it and try again, for example:
    sudo apt install astyle

Or download it from https://astyle.sourceforge.net.</source>
        <translation>未检测到 astyle（Artistic Style）代码整理工具。

请先安装后重试，例如：
    sudo apt install astyle

或从 https://astyle.sourceforge.net 下载安装。</translation>
    </message>
    <message>
        <source>The current file type is not supported by astyle: %1</source>
        <translation>当前文件类型不受 astyle 支持：%1</translation>
    </message>
    <message>
        <source>“%1” has unsaved changes and must be saved before formatting. Save now?</source>
        <translation>「%1」有未保存的修改，需要先保存再整理。是否保存？</translation>
    </message>
    <message>
        <source>Cannot detect the current code style automatically. Enter astyle options manually:</source>
        <translation>无法自动解析当前代码风格，请手动输入 astyle 参数：</translation>
    </message>
    <message>
        <source>Cannot start astyle: %1</source>
        <translation>无法启动 astyle：%1</translation>
    </message>
    <message>
        <source>astyle timed out</source>
        <translation>astyle 执行超时</translation>
    </message>
    <message>
        <source>astyle failed (exit code %1).

%2</source>
        <translation>astyle 执行失败（退出码 %1）。

%2</translation>
    </message>
    <message>
        <source>astyle rejected the auto-detected options:
%1

Edit them and retry:</source>
        <translation>astyle 不接受自动解析出的参数：
%1

请手动修改后重试：</translation>
    </message>
    <message>
        <source>Code formatting cancelled</source>
        <translation>已取消代码整理</translation>
    </message>
    <message>
        <source>Cannot read the formatting result: %1</source>
        <translation>无法读取整理结果：%1</translation>
    </message>
    <message>
        <source>Formatted: %1 (%2)</source>
        <translation>已整理：%1（%2）</translation>
    </message>
    <message>
        <source>(No records)</source>
        <translation>（暂无记录）</translation>
    </message>
    <message>
        <source>More...</source>
        <translation>更多...</translation>
    </message>
    <message>
        <source>Directory does not exist: </source>
        <translation>目录不存在：</translation>
    </message>
    <message>
        <source>No recent directories</source>
        <translation>暂无最近打开的目录</translation>
    </message>
    <message>
        <source>First Opened</source>
        <translation>第一次打开</translation>
    </message>
    <message>
        <source>Last Opened</source>
        <translation>最后一次打开</translation>
    </message>
    <message>
        <source>Save</source>
        <translation>保存</translation>
    </message>
    <message>
        <source>Don&apos;t Save</source>
        <translation>不保存</translation>
    </message>
    <message>
        <source>File not found: %1</source>
        <translation>文件不存在：%1</translation>
    </message>
    <message>
        <source>Opened with the system default application: %1</source>
        <translation>已用系统默认程序打开：%1</translation>
    </message>
    <message>
        <source>No application is associated with this file type: %1</source>
        <translation>未找到可打开该文件的关联程序：%1</translation>
    </message>
    <message>
        <source>Open File</source>
        <translation>打开文件</translation>
    </message>
    <message>
        <source>Cannot Preview Image</source>
        <translation>无法预览图片</translation>
    </message>
    <message>
        <source>Cannot preview image &quot;%1&quot;.</source>
        <translation>无法预览图片「%1」。</translation>
    </message>
    <message>
        <source>The file may be corrupted, or this format is not supported in this version.</source>
        <translation>该文件可能已损坏，或当前版本不支持此格式。</translation>
    </message>
    <message>
        <source>Reason: %1</source>
        <translation>原因：%1</translation>
    </message>
    <message>
        <source>View as Hex</source>
        <translation>十六进制查看</translation>
    </message>
    <message>
        <source> ●</source>
        <translation> ●</translation>
    </message>
    <message>
        <source>Unsaved Changes</source>
        <translation>未保存的修改</translation>
    </message>
    <message>
        <source>“%1” has unsaved changes. Save now?</source>
        <translation>「%1」有未保存的修改，是否保存？</translation>
    </message>
    <message>
        <source>Close Others</source>
        <translation>关闭其它</translation>
    </message>
    <message>
        <source>Close All to the Right</source>
        <translation>关闭右侧所有</translation>
    </message>
    <message>
        <source>Close All</source>
        <translation>关闭所有</translation>
    </message>
    <message>
        <source>Stopping indexing...</source>
        <translation>正在停止索引...</translation>
    </message>
    <message>
        <source>An AI session is running</source>
        <translation>AI 会话正在进行</translation>
    </message>
    <message>
        <source>The AI is still handling the current request; quitting now interrupts this session.

Quit anyway?</source>
        <translation>AI 正在处理当前请求，现在退出会中断这次会话。

确定要退出吗？</translation>
    </message>
    <message>
        <source>Keep waiting</source>
        <translation>继续等待</translation>
    </message>
    <message>
        <source>Repeated targets %1 times (%2 KB)</source>
        <translation>语义重复 %1 次（%2 KB）</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points)</source>
        <translation>（第%1轮回落 %2 个百分点）</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points, matching the history compaction recorded for that round)</source>
        <translation>（第%1轮回落 %2 个百分点，与同轮历史压缩记录吻合）</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points: that round has a history compaction record, but the prefix cache was mostly preserved, so the drop comes mainly from new content)</source>
        <translation>（第%1轮回落 %2 个百分点：同轮有历史压缩记录，但缓存前缀基本保留，回落主要来自新增内容）</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points: input grew from %3 to %4 tokens; new content diluted the hit rate, with no history compaction)</source>
        <translation>（第%1轮回落 %2 个百分点：输入由 %3 增至 %4 tokens，新增内容摊薄了命中率，未发生历史压缩）</translation>
    </message>
    <message>
        <source> (round %1 dropped %2 percentage points: the cached prefix shrank without a history compaction record for that round; aged tool results or other prefix rewrites may be responsible)</source>
        <translation>（第%1轮回落 %2 个百分点：缓存前缀变短，但无同轮历史压缩记录，可能是旧工具结果老化或其他前缀改写）</translation>
    </message>
</context>
<context>
    <name>OpenAiCompatProvider</name>
    <message>
        <source>The reply was truncated at the length limit and may be incomplete</source>
        <translation>回答因达到长度上限被截断，内容可能不完整</translation>
    </message>
    <message>
        <source>Response too large (over %1 MB), aborted</source>
        <translation>响应数据过大（超过 %1 MB），已中止</translation>
    </message>
    <message>
        <source>The cumulative active-time limit was reached; this answer was wrapped up and staged edits were not committed.</source>
        <translation>累计活跃时间到点，本次回答已收尾；暂存修改未提交。</translation>
    </message>
    <message>
        <source>The previous request is still running</source>
        <translation>上一个请求尚未结束</translation>
    </message>
    <message>
        <source>No endpoint URL configured; set one in AI Settings</source>
        <translation>尚未填写接口地址，请在 AI 设置中配置</translation>
    </message>
    <message>
        <source>No project to resume</source>
        <translation>没有可恢复的工程</translation>
    </message>
    <message>
        <source>This run already finished normally; no resume is needed</source>
        <translation>该运行已正常结束，无需恢复</translation>
    </message>
    <message>
        <source>This run has no resumable history</source>
        <translation>该运行没有可恢复的历史</translation>
    </message>
    <message>
        <source>The staging base changed while suspended for these files, so their staged edits were discarded: %1</source>
        <translation>以下文件的暂存基准在挂起期间已变化，已放弃这些暂存：%1</translation>
    </message>
    <message>
        <source>Failed to resume the run</source>
        <translation>恢复运行失败</translation>
    </message>
    <message>
        <source>Preparing the workspace checkpoint…</source>
        <translation>正在准备工作区检查点…</translation>
    </message>
    <message>
        <source>Resume run</source>
        <translation>继续运行</translation>
    </message>
    <message>
        <source>AI request</source>
        <translation>AI 请求</translation>
    </message>
    <message>
        <source>Before AI request: %1</source>
        <translation>AI 请求前：%1</translation>
    </message>
    <message>
        <source>Failed to create the workspace checkpoint: %1</source>
        <translation>工作区检查点创建失败：%1</translation>
    </message>
    <message>
        <source>Request too large (%1 MB, limit %2 MB); please attach fewer files or less selected text</source>
        <translation>请求内容过大（%1 MB，上限 %2 MB），请减少附加的文件或选中内容</translation>
    </message>
    <message>
        <source>Request content is too large (limit %1 MB); reduce attached files or the selection</source>
        <translation>请求内容过大（上限 %1 MB），请减少附加的文件或选中内容</translation>
    </message>
    <message>
        <source>The model wrote a tool call as plain text, so no tools were run this turn. To let the AI read files or query the index, enable &quot;Allow AI to use project tools&quot; in AI settings and retry; if this keeps happening, switch to another model.</source>
        <translation>模型把工具调用写成了普通文本，本轮没有实际执行任何工具。如需让 AI 读取文件或查询索引，请在 AI 设置中勾选「允许 AI 使用工程工具」后重试；反复出现时请更换模型。</translation>
    </message>
    <message>
        <source>The answer was truncated at the length limit and its whole-file rewrite suggestions were discarded; retry, or ask the model to edit in chunks with apply_patch</source>
        <translation>回答因长度上限被截断，其中的整文件改写建议已丢弃；请重试，或让模型用 apply_patch 分块修改</translation>
    </message>
</context>
<context>
    <name>PatchApplier</name>
    <message>
        <source>Restore staged patch: the entry is not an object</source>
        <translation>恢复暂存补丁：条目不是对象</translation>
    </message>
    <message>
        <source>Restore staged patch: invalid path %1</source>
        <translation>恢复暂存补丁：非法路径 %1</translation>
    </message>
    <message>
        <source>The model output was truncated at the length limit; the unconfirmed changes staged in this turn were discarded</source>
        <translation>模型输出被长度限制截断，已丢弃本轮未确认的暂存修改</translation>
    </message>
    <message>
        <source>The following files have unsaved changes in the editor and were not committed: %1. Save or discard the changes and retry.</source>
        <translation>以下文件在编辑器中有未保存修改，暂不提交：%1。请先保存或放弃修改后重试。</translation>
    </message>
    <message>
        <source>%1 (%2 → %3 lines)</source>
        <translation>%1（%2 → %3 行）</translation>
    </message>
    <message>
        <source>%1 (new, %2 lines)</source>
        <translation>%1（新建，%2 行）</translation>
    </message>
    <message>
        <source>%1 (deleted, %2 lines)</source>
        <translation>%1（删除，%2 行）</translation>
    </message>
</context>
<context>
    <name>QObject</name>
    <message>
        <source>Permanent</source>
        <translation>永久</translation>
    </message>
    <message>
        <source>This run</source>
        <translation>本次运行</translation>
    </message>
    <message>
        <source>Allowed per subcommand</source>
        <translation>按子命令放行</translation>
    </message>
    <message>
        <source>Exact command</source>
        <translation>整条命令</translation>
    </message>
    <message>
        <source>Cannot write file: %1 (%2)</source>
        <translation>无法写入文件：%1（%2）</translation>
    </message>
    <message>
        <source>Failed to write file: %1</source>
        <translation>写入文件失败：%1</translation>
    </message>
    <message>
        <source>Cannot set the permissions of the configuration file: %1</source>
        <translation>无法设置配置文件权限：%1</translation>
    </message>
    <message>
        <source>Unknown</source>
        <translation>未知</translation>
    </message>
    <message>
        <source>%1 to %2</source>
        <translation>%1 至 %2</translation>
    </message>
</context>
<context>
    <name>RunStore</name>
    <message>
        <source>run store: another process is writing the run record</source>
        <translation>run store: 另一个进程正在写入运行记录</translation>
    </message>
    <message>
        <source>run store: cannot create %1</source>
        <translation>run store: 无法创建 %1</translation>
    </message>
    <message>
        <source>run store: missing project root or invalid run_id</source>
        <translation>run store: 缺少工程根或 run_id 非法</translation>
    </message>
    <message>
        <source>run store: cannot write %1</source>
        <translation>run store: 无法写入 %1</translation>
    </message>
    <message>
        <source>run store: commit failed %1</source>
        <translation>run store: 提交失败 %1</translation>
    </message>
    <message>
        <source>run store: the record is empty</source>
        <translation>run store: record 为空</translation>
    </message>
    <message>
        <source>run store: cannot read %1</source>
        <translation>run store: 无法读取 %1</translation>
    </message>
    <message>
        <source>run store: JSON parse failed %1</source>
        <translation>run store: JSON 解析失败 %1</translation>
    </message>
    <message>
        <source>run store: snapshot schema %1 is newer than the supported %2</source>
        <translation>run store: 快照 schema %1 高于当前支持的 %2</translation>
    </message>
    <message>
        <source>run store: the records list is empty</source>
        <translation>run store: records 为空</translation>
    </message>
    <message>
        <source>run store: invalid run_id</source>
        <translation>run store: run_id 非法</translation>
    </message>
    <message>
        <source>run store: cannot remove %1</source>
        <translation>run store: 无法删除 %1</translation>
    </message>
</context>
<context>
    <name>TaskStore</name>
    <message>
        <source>task store: missing project root or invalid task_id</source>
        <translation>task store: 缺少工程根或 task_id 非法</translation>
    </message>
    <message>
        <source>task store: cannot create %1</source>
        <translation>task store: 无法创建 %1</translation>
    </message>
    <message>
        <source>task store: cannot write %1</source>
        <translation>task store: 无法写入 %1</translation>
    </message>
    <message>
        <source>task store: commit failed %1</source>
        <translation>task store: 提交失败 %1</translation>
    </message>
    <message>
        <source>task store: the record is empty</source>
        <translation>task store: record 为空</translation>
    </message>
    <message>
        <source>task store: cannot read %1</source>
        <translation>task store: 无法读取 %1</translation>
    </message>
    <message>
        <source>task store: JSON parse failed %1</source>
        <translation>task store: JSON 解析失败 %1</translation>
    </message>
    <message>
        <source>task store: record schema %1 is newer than the supported %2</source>
        <translation>task store: 记录 schema %1 高于当前支持的 %2</translation>
    </message>
</context>
<context>
    <name>TlsPinChangeDialog</name>
    <message>
        <source>TLS certificate fingerprint changed</source>
        <translation>TLS 证书指纹变化</translation>
    </message>
    <message>
        <source>The certificate presented in the TLS handshake with %1 does not match the saved pin.
The request was aborted before the API key and source code were sent, so the server never received this request body.</source>
        <translation>与 %1 的 TLS 握手证书与已保存的固定值不一致。
请求已在发送 API 密钥和源码前中止，服务端没有收到这次请求体。</translation>
    </message>
    <message>
        <source>Assessment: issuer and subject are unchanged, so this may be a normal server renewal.
A fingerprint change alone does not prove safety, though; update only if you trust the current network.</source>
        <translation>判断：颁发者与主体均未变化，可能是服务端正常续期。
但指纹变化本身不能证明安全，只有在确认当前网络可信时才应更新。</translation>
    </message>
    <message>
        <source>Assessment: issuer or subject changed, which is a higher risk.
A server certificate change or a CDN node switch can cause this, but it may also mean the certificate is being replaced by an intermediate gateway. Confirm that the current network is trustworthy, and verify it through an out-of-band channel if necessary.</source>
        <translation>判断：颁发者或主体发生变化，风险较高。
服务端换证、CDN 节点切换都会造成这种变化，也可能意味着证书被中间网关替换。请先确认当前网络可信，必要时通过带外渠道核实。</translation>
    </message>
    <message>
        <source>Assessment: the old record has no certificate details (the fingerprint was saved before the upgrade), so a normal renewal cannot be ruled in or out.
Treat it as high risk: verify it through an out-of-band channel before deciding whether to update.</source>
        <translation>判断：旧记录缺少证书信息（升级前保存的指纹），无法判断是否正常续期。
按高风险处理；请先通过带外渠道核实，再决定是否更新。</translation>
    </message>
    <message>
        <source>Full SHA-256 fingerprint; select it to copy</source>
        <translation>完整 SHA-256 指纹，可选中复制</translation>
    </message>
    <message>
        <source>(not recorded)</source>
        <translation>（未记录）</translation>
    </message>
    <message>
        <source>Host</source>
        <translation>主机</translation>
    </message>
    <message>
        <source>Saved fingerprint</source>
        <translation>已保存指纹</translation>
    </message>
    <message>
        <source>Backup fingerprints</source>
        <translation>备用指纹</translation>
    </message>
    <message>
        <source>%1 entries:
%2</source>
        <translation>%1 条：
%2</translation>
    </message>
    <message>
        <source>Current fingerprint</source>
        <translation>本次指纹</translation>
    </message>
    <message>
        <source>(could not read the certificate)</source>
        <translation>（未能读取证书）</translation>
    </message>
    <message>
        <source>Saved issuer</source>
        <translation>已保存颁发者</translation>
    </message>
    <message>
        <source>Current issuer</source>
        <translation>本次颁发者</translation>
    </message>
    <message>
        <source>Saved subject</source>
        <translation>已保存主体</translation>
    </message>
    <message>
        <source>Current subject</source>
        <translation>本次主体</translation>
    </message>
    <message>
        <source>Saved validity</source>
        <translation>已保存有效期</translation>
    </message>
    <message>
        <source>Current validity</source>
        <translation>本次有效期</translation>
    </message>
    <message>
        <source>Updating only changes the fingerprint saved on this machine (the old one is kept as a backup); the aborted request is retried automatically.</source>
        <translation>更新只修改本机保存的指纹（旧指纹会保留为备用）；被中止的请求会自动重试。</translation>
    </message>
    <message>
        <source>I confirm this is a normal server renewal and I trust the current network</source>
        <translation>我确认这是服务端正常续期，且当前网络可信</translation>
    </message>
    <message>
        <source>I have verified this certificate change (for example a server certificate change or a CDN switch) and want to update the pin</source>
        <translation>我已核实本次证书变化（如服务端换证或 CDN 切换），确认更新固定值</translation>
    </message>
    <message>
        <source>Abort only, do not update</source>
        <translation>仅中止，不更新</translation>
    </message>
    <message>
        <source>Update fingerprint</source>
        <translation>更新指纹</translation>
    </message>
</context>
<context>
    <name>TlsPolicy</name>
    <message>
        <source>Invalid endpoint URL: it must include a host name, for example https://api.example.com/v1</source>
        <translation>接口地址无效：需要包含主机名，例如 https://api.example.com/v1</translation>
    </message>
    <message>
        <source>The endpoint URL must not contain a user name or password; put the credentials in the API key field.</source>
        <translation>接口地址不能包含用户名或密码，请把凭据填到 API 密钥栏。</translation>
    </message>
    <message>
        <source>Only https is allowed: this address uses plain http, so the API key, your prompts and source code can be read directly by a gateway or onlooker on the same network. Loopback addresses (127.0.0.1/::1/localhost) may still use http.</source>
        <translation>只允许 https：该地址使用明文 http，API 密钥、提问和源码会被同一网络中的网关或旁观者直接读取。本机回环地址（127.0.0.1/::1/localhost）仍可使用 http。</translation>
    </message>
    <message>
        <source>The endpoint URL is missing the https:// prefix.</source>
        <translation>接口地址缺少 https:// 前缀。</translation>
    </message>
    <message>
        <source>Only https is supported; loopback addresses may also use http.</source>
        <translation>只支持 https；本机回环地址也可以使用 http。</translation>
    </message>
    <message>
        <source>Unknown</source>
        <translation>未知</translation>
    </message>
    <message>
        <source>%1 to %2</source>
        <translation>%1 至 %2</translation>
    </message>
    <message>
        <source>The server certificate public key could not be read, so this request was rejected.</source>
        <translation>无法读取服务器证书公钥，已拒绝本次请求。</translation>
    </message>
    <message>
        <source>The server certificate public-key fingerprint does not match the stored one (host %1). The server may have changed its certificate or switched CDN nodes, or an intermediary gateway may have replaced the certificate. The request was not sent; if you confirm that the server really changed its certificate, you can update the fingerprint in the AI model settings.</source>
        <translation>服务器证书公钥指纹与已保存的不一致（主机 %1）。这可能是服务端更换证书或CDN 节点切换，也可能是连接被中间网关替换了证书。已拒绝发送请求；确认服务端确实更换证书后，可在 AI 模型设置里更新证书指纹。</translation>
    </message>
</context>
<context>
    <name>TlsTrustDialog</name>
    <message>
        <source>First connection: confirm and record the certificate</source>
        <translation>首次连接：确认并记录证书</translation>
    </message>
    <message>
        <source>Connecting to %1.

The host name matches and system CA validation passed. This time the public key fingerprint of the server certificate will be recorded, so later connections can be checked for replacement.</source>
        <translation>正在连接 %1。

域名匹配和系统 CA 校验已通过。本次将记录服务器证书的公钥指纹，用于以后检测连接是否被替换。</translation>
    </message>
    <message>
        <source>Host</source>
        <translation>主机</translation>
    </message>
    <message>
        <source>Issuer</source>
        <translation>颁发者</translation>
    </message>
    <message>
        <source>Valid</source>
        <translation>有效期</translation>
    </message>
    <message>
        <source>(no certificate obtained)</source>
        <translation>（未获取到证书）</translation>
    </message>
    <message>
        <source>Copy fingerprint</source>
        <translation>复制指纹</translation>
    </message>
    <message>
        <source>Public key fingerprint (SHA-256)</source>
        <translation>公钥指纹（SHA-256）</translation>
    </message>
    <message>
        <source>On the first connection a fingerprint cannot reveal a man-in-the-middle: it only proves identity when compared with a value obtained through an out-of-band channel.

If you are on a public network, check whether the &quot;Issuer&quot; above is the gateway&apos;s TLS inspection proxy; if you cannot tell, cancel and connect from a trusted network instead. You do not need to judge whether the fingerprint itself is &quot;safe&quot;; it is recorded so that later connections can be checked for changes.</source>
        <translation>首次连接无法通过指纹发现中间人：指纹只有在和带外渠道提供的值比对时才能证明身份。

如果你在公共网络中，请确认上方“颁发者”是否为网关的TLS检查代理；无法确认时建议先取消，改用可信网络连接。指纹本身不需要你判断是否“安全”，它用于记录后检测后续连接是否发生变化。</translation>
    </message>
    <message>
        <source>Continue and record</source>
        <translation>继续并记录</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>取消</translation>
    </message>
    <message>
        <source>Copied</source>
        <translation>已复制</translation>
    </message>
</context>
<context>
    <name>TraceExport</name>
    <message>
        <source>(unknown)</source>
        <translation>(未知)</translation>
    </message>
    <message>
        <source># Session trace

(no messages)
</source>
        <translation># 会话轨迹

（无消息）
</translation>
    </message>
    <message>
        <source>(untitled)</source>
        <translation>(未命名)</translation>
    </message>
    <message>
        <source># Session trace: %1</source>
        <translation># 会话轨迹：%1</translation>
    </message>
    <message>
        <source>- Session ID: %1</source>
        <translation>- 会话 ID：%1</translation>
    </message>
    <message>
        <source>- Created: %1</source>
        <translation>- 创建时间：%1</translation>
    </message>
    <message>
        <source>- Updated: %1</source>
        <translation>- 更新时间：%1</translation>
    </message>
    <message>
        <source>- Messages: %1</source>
        <translation>- 消息数：%1</translation>
    </message>
    <message>
        <source>- Tool calls: %1</source>
        <translation>- 工具调用：%1</translation>
    </message>
    <message>
        <source>- Failed: %1</source>
        <translation>- 失败：%1</translation>
    </message>
    <message>
        <source>- Cache hits: %1</source>
        <translation>- 缓存命中：%1</translation>
    </message>
    <message>
        <source>## Usage</source>
        <translation>## 用量</translation>
    </message>
    <message>
        <source>Unknown</source>
        <translation>未知</translation>
    </message>
    <message>
        <source>- Cost: %1</source>
        <translation>- 费用：%1</translation>
    </message>
    <message>
        <source>## Tool statistics (top 10 by total time)</source>
        <translation>## 工具统计（按总耗时 Top 10）</translation>
    </message>
    <message>
        <source>(no tool calls)</source>
        <translation>（无工具调用）</translation>
    </message>
    <message>
        <source>| Name | Count | Failed | Cache | Total | Max | Median |</source>
        <translation>| 名称 | 次数 | 失败 | 缓存 | 总耗时 | 最大 | 中位 |</translation>
    </message>
    <message>
        <source>## Per round</source>
        <translation>## 逐轮</translation>
    </message>
    <message>
        <source>| Round | Tools | Failed | Elapsed |</source>
        <translation>| 轮次 | 工具数 | 失败 | 耗时 |</translation>
    </message>
    <message>
        <source>| Round %1 | %2 | %3 | %4 ms |</source>
        <translation>| 第%1轮 | %2 | %3 | %4 ms |</translation>
    </message>
    <message>
        <source>## Trace details</source>
        <translation>## 轨迹明细</translation>
    </message>
    <message>
        <source>Failed</source>
        <translation>失败</translation>
    </message>
    <message>
        <source>Cache</source>
        <translation>缓存</translation>
    </message>
    <message>
        <source>OK</source>
        <translation>成功</translation>
    </message>
    <message>
        <source>- [%1] round %2 %3 (%4, %5ms) args: %6 result: %7</source>
        <translation>- [%1] 第%2轮 %3（%4，%5ms） 参数: %6 结果: %7</translation>
    </message>
</context>
<context>
    <name>WorkspaceCheckpoint</name>
    <message>
        <source>%1: cannot start git</source>
        <translation>%1：无法启动 git</translation>
    </message>
    <message>
        <source>%1: git timed out and was terminated</source>
        <translation>%1：git 超时被终止</translation>
    </message>
    <message>
        <source>%1: git exited with code %2</source>
        <translation>%1：git 退出码 %2</translation>
    </message>
    <message>
        <source>git rev-parse --git-dir failed</source>
        <translation>git rev-parse --git-dir 失败</translation>
    </message>
    <message>
        <source>git rev-parse --git-dir returned no output</source>
        <translation>git rev-parse --git-dir 输出为空</translation>
    </message>
    <message>
        <source>git add failed</source>
        <translation>git add 失败</translation>
    </message>
    <message>
        <source>git write-tree failed</source>
        <translation>git write-tree 失败</translation>
    </message>
    <message>
        <source>Cannot generate a unique checkpoint id</source>
        <translation>无法生成唯一的 checkpoint id</translation>
    </message>
    <message>
        <source>git commit-tree failed</source>
        <translation>git commit-tree 失败</translation>
    </message>
    <message>
        <source>git update-ref failed</source>
        <translation>git update-ref 失败</translation>
    </message>
    <message>
        <source>Checkpoint not found: %1</source>
        <translation>checkpoint 不存在：%1</translation>
    </message>
    <message>
        <source>git ls-tree failed</source>
        <translation>git ls-tree 失败</translation>
    </message>
    <message>
        <source>git ls-files failed</source>
        <translation>git ls-files 失败</translation>
    </message>
    <message>
        <source>git checkout failed</source>
        <translation>git checkout 失败</translation>
    </message>
    <message>
        <source>git clean failed</source>
        <translation>git clean 失败</translation>
    </message>
    <message>
        <source>These files could not be deleted: %1</source>
        <translation>以下文件无法删除：%1</translation>
    </message>
    <message>
        <source>git for-each-ref failed</source>
        <translation>git for-each-ref 失败</translation>
    </message>
    <message>
        <source>Cannot create the object directory: %1</source>
        <translation>无法创建对象目录：%1</translation>
    </message>
    <message>
        <source>Cannot write the object: %1</source>
        <translation>无法写入对象：%1</translation>
    </message>
    <message>
        <source>The project has more than %1 files, so no whole-round directory checkpoint was created; AI file changes can still be rolled back file by file in &quot;Edit history&quot;. Consider using a git repository for whole-round rollback</source>
        <translation>工程文件超过 %1 个，未创建整轮目录检查点；AI 对文件的修改仍可在「修改历史」中按文件回退。建议改用 git 仓库获得整轮回滚</translation>
    </message>
    <message>
        <source>The workspace exceeds 2GB, so no whole-round directory checkpoint was created; AI file changes can still be rolled back file by file in &quot;Edit history&quot;. Consider shrinking the workspace or using a git repository</source>
        <translation>工作区超过 2GB，未创建整轮目录检查点；AI 对文件的修改仍可在「修改历史」中按文件回退。建议缩小工作区或改用 git 仓库</translation>
    </message>
    <message>
        <source>Checkpoint manifest is corrupt: %1</source>
        <translation>checkpoint 清单损坏：%1</translation>
    </message>
    <message>
        <source>Cannot create the checkpoint directory: %1</source>
        <translation>无法创建检查点目录：%1</translation>
    </message>
    <message>
        <source>Failed to write the checkpoint manifest: %1</source>
        <translation>写入检查点清单失败：%1</translation>
    </message>
    <message>
        <source>Cannot write to the checkpoint directory: %1</source>
        <translation>无法写入检查点目录：%1</translation>
    </message>
    <message>
        <source>These files could not be restored: %1</source>
        <translation>以下文件无法恢复：%1</translation>
    </message>
    <message>
        <source>The project directory is not available: %1</source>
        <translation>工程目录不可用：%1</translation>
    </message>
    <message>
        <source>Invalid checkpoint id: %1</source>
        <translation>非法的 checkpoint id：%1</translation>
    </message>
</context>
</TS>
