# Copyright 2026 Ji Ang
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.16)
project(handhammer LANGUAGES C CXX)

# 单一测试入口：顶层启用，所有 option 同开一个构建目录时 ctest 可一次跑全 32 套。
enable_testing()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# 符号索引解析 C++ 源文件时传给 libclang 的 -std。默认 17：LLVM 14 已完整支持，
# 且能覆盖结构化绑定、if constexpr、inline 变量等；需要解析较新代码可设为 20/23。
set(HANDHAMMER_INDEX_CXX_STANDARD "17" CACHE STRING
    "符号索引使用的 C++ 标准（14/17/20/23）")
set_property(CACHE HANDHAMMER_INDEX_CXX_STANDARD PROPERTY STRINGS 14 17 20 23)
if(NOT HANDHAMMER_INDEX_CXX_STANDARD MATCHES "^(14|17|20|23)$")
    message(FATAL_ERROR
        "HANDHAMMER_INDEX_CXX_STANDARD 必须是 14/17/20/23，当前："
        "${HANDHAMMER_INDEX_CXX_STANDARD}")
endif()

# Qt6 起要求 C++17；Core5Compat 提供 QTextCodec（GB18030 转码仍在用）。
find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets Concurrent Network Core5Compat Sql)

# libclang（C API）：优先取发行版自带的 llvm 安装目录。
# 不同 Ubuntu 版本的 llvm 目录名不同（llvm-14/15/18...），这里统一扫描。
# 最低要求 LLVM 14：Qt6 已排除 Ubuntu 20.04（无 Qt6），而 22.04 官方源自带 LLVM 14；
# 低于 14 的版本解析新版 libstdc++ 头文件与 C++17/20 源码时表现明显更差。
set(HANDHAMMER_MIN_LLVM_VERSION 14)
file(GLOB _LIBCLANG_INCLUDE_HINTS /usr/lib/llvm-*/include)
file(GLOB _LIBCLANG_LIB_HINTS /usr/lib/llvm-*/lib)
find_path(LIBCLANG_INCLUDE_DIR clang-c/Index.h
    HINTS ${_LIBCLANG_INCLUDE_HINTS} /usr/include)
find_library(LIBCLANG_LIBRARY NAMES clang libclang
    HINTS ${_LIBCLANG_LIB_HINTS} /usr/lib/x86_64-linux-gnu)

if(NOT LIBCLANG_INCLUDE_DIR OR NOT LIBCLANG_LIBRARY)
    message(FATAL_ERROR
        "未找到 libclang：请安装 libclang-${HANDHAMMER_MIN_LLVM_VERSION}-dev"
        "（或更高版本，如 libclang-18-dev）")
endif()

message(STATUS "libclang 头文件: ${LIBCLANG_INCLUDE_DIR}")
message(STATUS "libclang 库:     ${LIBCLANG_LIBRARY}")

# libclang 依赖 libLLVM，但发行版常把 libLLVM 放在非默认搜索路径，且 libclang
# 自带的 RUNPATH 不会作用于间接依赖。把 libLLVM 作为直接依赖链入，让可执行文件
# 自身的 RPATH 负责定位，避免运行时找不到 libLLVM-*.so.1。
get_filename_component(LIBCLANG_LIBRARY_DIR "${LIBCLANG_LIBRARY}" DIRECTORY)
add_link_options("-Wl,-rpath,${LIBCLANG_LIBRARY_DIR}")

get_filename_component(_LIBCLANG_REAL "${LIBCLANG_LIBRARY}" REALPATH)
get_filename_component(_LIBCLANG_REAL_DIR "${_LIBCLANG_REAL}" DIRECTORY)

# 机器上可能同时装了多个 LLVM（如 13 与 14），libLLVM 必须与 libclang 同版本，
# 否则 ABI 不匹配会在运行时崩溃或报符号缺失。版本号从 libclang 的路径推断：
#   /usr/lib/llvm-14/lib/libclang.so        -> 14
#   /usr/lib/x86_64-linux-gnu/libclang-14.so.14.0.0 -> 14
set(_LIBCLANG_LLVM_VERSION "")
if(LIBCLANG_INCLUDE_DIR MATCHES "llvm-([0-9]+)")
    set(_LIBCLANG_LLVM_VERSION "${CMAKE_MATCH_1}")
elseif(_LIBCLANG_REAL MATCHES "libclang-([0-9]+)")
    set(_LIBCLANG_LLVM_VERSION "${CMAKE_MATCH_1}")
endif()

# 版本门槛：低于 14 时直接报错，避免用旧 libclang 静默丢符号。
if(_LIBCLANG_LLVM_VERSION)
    if(_LIBCLANG_LLVM_VERSION VERSION_LESS ${HANDHAMMER_MIN_LLVM_VERSION})
        message(FATAL_ERROR
            "libclang 版本 ${_LIBCLANG_LLVM_VERSION} 过低：HandHammer 要求 "
            "LLVM/libclang >= ${HANDHAMMER_MIN_LLVM_VERSION}。请安装 "
            "libclang-${HANDHAMMER_MIN_LLVM_VERSION}-dev 或更高版本，并确认 "
            "CMake 找到的是该版本（当前：${LIBCLANG_LIBRARY}）")
    endif()
else()
    message(WARNING
        "无法从路径推断 libclang 版本（${LIBCLANG_LIBRARY}）；"
        "请自行确认其 >= ${HANDHAMMER_MIN_LLVM_VERSION}")
endif()

if(_LIBCLANG_LLVM_VERSION)
    file(GLOB _LIBLLVM_CANDIDATES
        "${LIBCLANG_LIBRARY_DIR}/libLLVM-${_LIBCLANG_LLVM_VERSION}*.so*"
        "${_LIBCLANG_REAL_DIR}/libLLVM-${_LIBCLANG_LLVM_VERSION}*.so*"
        "/usr/lib/llvm-${_LIBCLANG_LLVM_VERSION}/lib/libLLVM*.so*")
else()
    file(GLOB _LIBLLVM_CANDIDATES
        "${LIBCLANG_LIBRARY_DIR}/libLLVM*.so*"
        "${_LIBCLANG_REAL_DIR}/libLLVM*.so*"
        "/usr/lib/llvm-*/lib/libLLVM*.so*")
endif()
if(_LIBLLVM_CANDIDATES)
    list(GET _LIBLLVM_CANDIDATES 0 LIBLLVM_LIBRARY)
elseif(_LIBCLANG_LLVM_VERSION)
    find_library(LIBLLVM_LIBRARY NAMES LLVM-${_LIBCLANG_LLVM_VERSION})
endif()
if(NOT LIBLLVM_LIBRARY)
    find_library(LIBLLVM_LIBRARY NAMES LLVM-14 LLVM-15 LLVM-16 LLVM-17 LLVM-18 LLVM-19 LLVM-20)
endif()
add_library(handhammer_libllvm INTERFACE)
if(LIBLLVM_LIBRARY)
    message(STATUS "libLLVM 库:      ${LIBLLVM_LIBRARY}")
    get_filename_component(_LIBLLVM_DIR "${LIBLLVM_LIBRARY}" DIRECTORY)
    target_link_options(handhammer_libllvm INTERFACE
        "-Wl,--no-as-needed" "-Wl,-rpath,${_LIBLLVM_DIR}")
    target_link_libraries(handhammer_libllvm INTERFACE "${LIBLLVM_LIBRARY}")
endif()

# Qt 装在非标准前缀（如 /tmp 下的本地部署）时，Qt 编译期记录的插件路径并不存在，
# 运行时会报 "Could not find the Qt platform plugin"。在构建目录生成 qt.conf，
# 指向实际的插件目录；标准系统安装下该路径同样正确。
get_target_property(_QT_CORE_LOCATION Qt6::Core IMPORTED_LOCATION_RELEASE)
if(NOT _QT_CORE_LOCATION)
    get_target_property(_QT_CORE_LOCATION Qt6::Core IMPORTED_LOCATION)
endif()
if(_QT_CORE_LOCATION)
    get_filename_component(_QT_LIB_DIR "${_QT_CORE_LOCATION}" DIRECTORY)
    foreach(_cand "${_QT_LIB_DIR}/qt6/plugins" "${_QT_LIB_DIR}/../plugins" "${_QT_LIB_DIR}/plugins")
        if(IS_DIRECTORY "${_cand}")
            get_filename_component(_QT_PLUGIN_DIR "${_cand}" ABSOLUTE)
            break()
        endif()
    endforeach()
    if(_QT_PLUGIN_DIR)
        file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/qt.conf"
             CONTENT "[Paths]\nPlugins=${_QT_PLUGIN_DIR}\n")
    endif()
endif()

set(HANDHAMMER_ALL_SOURCES
    src/main.cpp
    src/LegacyPaths.h
    src/AgentCli.h
    src/AgentCli.cpp
    src/MainWindow.h
    src/MainWindow.cpp
    src/FlowToolBar.h
    src/FlowToolBar.cpp
    src/MainWindowSupport.h
    src/MainWindowSupport.cpp
    src/MainWindowProject.cpp
    src/MainWindowTree.cpp
    src/MainWindowEditing.cpp
    src/MainWindowSearch.cpp
    src/MainWindowSession.cpp
    src/MainWindowAi.cpp
    src/AiSettingsController.h
    src/AiSettingsController.cpp
    src/SessionStore.h
    src/SessionStore.cpp
    src/AiProvider.h
    src/AiHistory.h
    src/AiHistory.cpp
    src/AiPanel.h
    src/AiPanel.cpp
    src/AiCommandDialog.h
    src/AiCommandDialog.cpp
    src/CommandAllowList.h
    src/CommandAllowList.cpp
    src/CommandAllowListDialog.h
    src/CommandAllowListDialog.cpp
    src/AiSettingsDialog.h
    src/AiSettingsDialog.cpp
    src/ExternalCommandProvider.h
    src/ExternalCommandProvider.cpp
    src/MarkdownRenderer.h
    src/MarkdownRenderer.cpp
    src/AiSessionStore.h
    src/AiSessionStore.cpp
    src/AiEditDialog.h
    src/AiEditDialog.cpp
    src/AiHistoryDialog.h
    src/AiHistoryDialog.cpp
    src/FileEditHistory.h
    src/FileEditHistory.cpp
    src/OpenAiCompatProvider.h
    src/OpenAiCompatProvider.cpp
    src/PromptBuilder.h
    src/PromptBuilder.cpp
    src/PromptLibrary.h
    src/PromptLibrary.cpp
    src/ProjectCommands.h
    src/ProjectCommands.cpp
    src/CodeIndexSnapshot.h
    src/ToolRegistry.h
    src/ToolArgs.h
    src/ToolSupport.h
    src/IndexTools.h
    src/IndexTools.cpp
    src/ProjectTools.h
    src/ProjectTools.cpp
    src/PatchApplier.h
    src/PatchApplier.cpp
    src/CommandRunner.h
    src/CommandRunner.cpp
    src/HttpStreamTransport.h
    src/HttpStreamTransport.cpp
    src/Diagnostics.h
    src/Diagnostics.cpp
    src/PatchVerify.h
    src/PatchVerify.cpp
    src/GitTools.h
    src/GitTools.cpp
    src/LspClient.h
    src/LspClient.cpp
    src/LspManager.h
    src/LspManager.cpp
    src/TraceExport.h
    src/TraceExport.cpp
    src/WorkspaceCheckpoint.h
    src/WorkspaceCheckpoint.cpp
    src/RepoMap.h
    src/TokenBudget.h
    src/TokenBudget.cpp
    src/AgentLoop.h
    src/AgentLoop.cpp
    src/RunStore.h
    src/RunStore.cpp
    src/TaskStore.h
    src/TaskStore.cpp
    src/AiController.h
    src/AiController.cpp
    src/BuildProbe.h
    src/BuildProbe.cpp
    src/SystemInfo.h
    src/SystemInfo.cpp
    src/ContextPolicy.h
    src/ContextPolicy.cpp
    src/AiHttpSettingsDialog.h
    src/AiHttpSettingsDialog.cpp
    src/AiModelStore.h
    src/AiModelStore.cpp
    src/AiModelProbe.h
    src/AiModelProbe.cpp
    src/TlsPolicy.h
    src/TlsPolicy.cpp
    src/TlsTrustDialog.h
    src/TlsTrustDialog.cpp
    src/TlsPinChangeDialog.h
    src/TlsPinChangeDialog.cpp
    # 第三方：md4c（Markdown 解析，MIT 许可），见 third_party/md4c/LICENSE.md
    third_party/md4c/md4c.c
    third_party/md4c/md4c-html.c
    third_party/md4c/entity.c
    src/Editor.h
    src/TextFileCodec.h
    src/TextFileCodec.cpp
    src/SafeFileWriter.h
    src/SafeFileWriter.cpp
    src/CodeEditor.h
    src/CodeEditor.cpp
    src/SyntaxHighlighter.h
    src/SyntaxHighlighter.cpp
    src/EmojiFont.h
    src/EmojiFont.cpp
    src/HexEditor.h
    src/HexEditor.cpp
    src/ImageViewer.h
    src/ImageViewer.cpp
    src/ClangIndex.h
    src/ClangIndex.cpp
    src/IndexBuilder.h
    src/IndexBuilder.cpp
    src/TextSearchIndex.h
    src/TextSearchIndex.cpp
    src/MemberCompletion.h
    src/MemberCompletion.cpp
)

# P0-5：主程序与「全源码探针」共用一份 OBJECT 库，避免 3 套全量编译各自重编。
# core 不含 main.cpp；main.o 单独编一次给主程序，探针自带 main。
set(HANDHAMMER_CORE_SOURCES ${HANDHAMMER_ALL_SOURCES})
list(REMOVE_ITEM HANDHAMMER_CORE_SOURCES src/main.cpp)
add_library(handhammer_core OBJECT ${HANDHAMMER_CORE_SOURCES})
add_library(handhammer_main OBJECT src/main.cpp)
set(_CORE_TARGETS handhammer_core handhammer_main)
foreach(_target IN LISTS _CORE_TARGETS)
    target_include_directories(${_target} PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src ${LIBCLANG_INCLUDE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/third_party/md4c)
    target_compile_definitions(${_target} PUBLIC
        HANDHAMMER_INDEX_CXX_STANDARD=${HANDHAMMER_INDEX_CXX_STANDARD})
    target_link_libraries(${_target} PUBLIC Qt6::Widgets Qt6::Concurrent Qt6::Network Qt6::Core5Compat Qt6::Sql ${LIBCLANG_LIBRARY} handhammer_libllvm)
endforeach()

add_executable(handhammer $<TARGET_OBJECTS:handhammer_core> $<TARGET_OBJECTS:handhammer_main>)
target_link_libraries(handhammer PRIVATE handhammer_core handhammer_main)

# 提示词外部化：把 prompts/ 复制到可执行文件旁的 prompts/，安装后仍可编辑；
# 源码树运行时 PromptLibrary 也会回落查找 <应用目录>/../prompts。
add_custom_command(TARGET handhammer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/prompts $<TARGET_FILE_DIR:handhammer>/prompts
    COMMENT "Copying prompts/ next to handhammer")

# ---- 验证探针（可选）----
# 复用同一份源码（去掉 main.cpp）再链接一个测试用可执行文件，
# 供 verification/ 下的离屏 GUI 场景探针使用。默认关闭，避免拖慢常规构建。
option(HANDHAMMER_BUILD_VERIFY "构建验证探针" OFF)
if(HANDHAMMER_BUILD_VERIFY)
    add_executable(index_robustness_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/index_robustness/index_robustness_probe.cpp
    )
    # 探针在临时构建目录里运行，需要源码树中的多语言 mock 工程路径
    target_compile_definitions(index_robustness_probe PRIVATE
        HANDHAMMER_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    target_link_libraries(index_robustness_probe PRIVATE handhammer_core)

    # 注册到 CTest：ctest --test-dir build/verify -R index_robustness_probe --output-on-failure
    enable_testing()
    add_test(NAME index_robustness_probe COMMAND index_robustness_probe)
    set_tests_properties(index_robustness_probe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 900)
endif()

# ---- 索引工具验证探针（可选）----
# 对 verification/index_tools/fixture 建真实索引，并用本地 mock /chat/completions
# 驱动 7 个索引工具的完整 Function Calling 链路，校验返回结果。
option(HANDHAMMER_BUILD_INDEX_TOOLS_PROBE "构建索引工具验证探针" OFF)
if(HANDHAMMER_BUILD_INDEX_TOOLS_PROBE)
    add_executable(index_tools_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/index_tools/index_tools_probe.cpp
    )
    target_compile_definitions(index_tools_probe PRIVATE
        HANDHAMMER_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    target_link_libraries(index_tools_probe PRIVATE handhammer_core)

    # 注册到 CTest：ctest --test-dir build/index-tools-probe -R index_tools_probe --output-on-failure
    enable_testing()
    add_test(NAME index_tools_probe COMMAND index_tools_probe)
    set_tests_properties(index_tools_probe PROPERTIES TIMEOUT 300)
endif()

# ---- 切换目录行为验证探针（可选）----
# 离屏驱动真实 MainWindow：切换目录前必须先完整关闭旧目录，再打开新目录。
option(HANDHAMMER_BUILD_DIR_SWITCH_PROBE "构建切换目录验证探针" OFF)
if(HANDHAMMER_BUILD_DIR_SWITCH_PROBE)
    add_executable(dir_switch_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/dir_switch/dir_switch_probe.cpp
    )
    target_link_libraries(dir_switch_probe PRIVATE handhammer_core)

    enable_testing()
    add_test(NAME dir_switch_probe COMMAND dir_switch_probe)
    set_tests_properties(dir_switch_probe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300)
endif()

# ---- AI 运行期只读浏览验证探针（可选）----
# 离屏驱动真实 MainWindow：AI 请求进行中仍可打开文件、切换标签，
# 但编辑器只读、标签页不可关闭；运行结束后恢复可写。
option(HANDHAMMER_BUILD_VIEW_ONLY_PROBE "构建只读浏览验证探针" OFF)
if(HANDHAMMER_BUILD_VIEW_ONLY_PROBE)
    add_executable(view_only_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/view_only/view_only_probe.cpp
    )
    target_link_libraries(view_only_probe PRIVATE handhammer_core)

    enable_testing()
    add_test(NAME view_only_probe COMMAND view_only_probe)
    set_tests_properties(view_only_probe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300)
endif()

# ---- 大目录性能：目录树懒加载 + 单遍扫描验证探针（可选）----
# 离屏驱动真实 MainWindow，在临时合成语料（small 25 文件 / big 10025 文件）上验证：
# 打开只建根的一层、展开才建子项、内容未变不重建子项、RSS 增量 < 200 MB、
# 后台扫描每个目录只访问一次且打开目录不读文件内容：
#   cmake -S . -B build/tree-lazy-probe -DHANDHAMMER_BUILD_TREE_LAZY_PROBE=ON
#   cmake --build build/tree-lazy-probe --target tree_lazy_probe
option(HANDHAMMER_BUILD_TREE_LAZY_PROBE "构建目录树懒加载验证探针" OFF)
if(HANDHAMMER_BUILD_TREE_LAZY_PROBE)
    add_executable(tree_lazy_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/tree_lazy/tree_lazy_probe.cpp
    )
    target_link_libraries(tree_lazy_probe PRIVATE handhammer_core)

    enable_testing()
    add_test(NAME tree_lazy_probe COMMAND tree_lazy_probe)
    set_tests_properties(tree_lazy_probe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300)
endif()

# ---- AI 面板流式渲染验证探针（可选）----
# 只编译 AiPanel 及其最小依赖（会话存储 / Markdown 渲染 / AgentLoop 的残片判定），
# 不需要 libclang，离屏对比「流式增量替换尾部」与「整篇重建」的文档内容：
#   cmake -S . -B build/ai-panel-stream-probe -DHANDHAMMER_BUILD_AI_PANEL_STREAM_PROBE=ON
#   cmake --build build/ai-panel-stream-probe --target ai_panel_stream_probe
option(HANDHAMMER_BUILD_AI_PANEL_STREAM_PROBE "构建 AI 面板流式渲染验证探针" OFF)
if(HANDHAMMER_BUILD_AI_PANEL_STREAM_PROBE)
    add_executable(ai_panel_stream_probe
        src/AiPanel.h
        src/AiPanel.cpp
        src/AiSessionStore.h
        src/AiSessionStore.cpp
        src/SafeFileWriter.h
        src/SafeFileWriter.cpp
        src/MarkdownRenderer.h
        src/MarkdownRenderer.cpp
        src/EmojiFont.h
        src/EmojiFont.cpp
        src/TokenBudget.h
        src/TokenBudget.cpp
        src/AgentLoop.h
        src/AgentLoop.cpp
        src/RunStore.h
        src/RunStore.cpp
        src/AiHistory.h
        src/AiHistory.cpp
        src/TraceExport.h
        src/TraceExport.cpp
        src/TlsPolicy.h
        src/TlsPolicy.cpp
        third_party/md4c/md4c.c
        third_party/md4c/md4c-html.c
        third_party/md4c/entity.c
        verification/ai_panel_stream/ai_panel_stream_probe.cpp
    )
    target_include_directories(ai_panel_stream_probe PRIVATE src third_party/md4c)
    target_link_libraries(ai_panel_stream_probe PRIVATE Qt6::Widgets Qt6::Concurrent Qt6::Network)

    enable_testing()
    add_test(NAME ai_panel_stream_probe COMMAND ai_panel_stream_probe)
    set_tests_properties(ai_panel_stream_probe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 120)
endif()

# ---- AI 会话窗口彩色 emoji 验证探针（可选）----
# 离屏驱动真实 AiPanel：整篇重建 / 流式尾部的输出区、以及输入框，都必须对 emoji
# 套用彩色字体族，同时不覆盖引用块前景色与代码块底色，非 emoji 文本不被误染。
#   cmake -S . -B build/ai-emoji-probe -DHANDHAMMER_BUILD_AI_EMOJI_PROBE=ON
#   cmake --build build/ai-emoji-probe --target ai_emoji_probe
# 注意：未安装彩色 emoji 字体时断言自动 SKIP，不判失败。
option(HANDHAMMER_BUILD_AI_EMOJI_PROBE "构建 AI 会话窗口彩色 emoji 验证探针" OFF)
if(HANDHAMMER_BUILD_AI_EMOJI_PROBE)
    add_executable(ai_emoji_probe
        src/AiPanel.h
        src/AiPanel.cpp
        src/AiSessionStore.h
        src/AiSessionStore.cpp
        src/SafeFileWriter.h
        src/SafeFileWriter.cpp
        src/MarkdownRenderer.h
        src/MarkdownRenderer.cpp
        src/EmojiFont.h
        src/EmojiFont.cpp
        src/TokenBudget.h
        src/TokenBudget.cpp
        src/AgentLoop.h
        src/AgentLoop.cpp
        src/RunStore.h
        src/RunStore.cpp
        src/AiHistory.h
        src/AiHistory.cpp
        src/TraceExport.h
        src/TraceExport.cpp
        src/TlsPolicy.h
        src/TlsPolicy.cpp
        third_party/md4c/md4c.c
        third_party/md4c/md4c-html.c
        third_party/md4c/entity.c
        verification/ai_emoji/ai_emoji_probe.cpp
    )
    target_include_directories(ai_emoji_probe PRIVATE src third_party/md4c)
    target_link_libraries(ai_emoji_probe PRIVATE Qt6::Widgets Qt6::Concurrent Qt6::Network)

    enable_testing()
    add_test(NAME ai_emoji_probe COMMAND ai_emoji_probe)
    set_tests_properties(ai_emoji_probe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 120)
endif()

# ---- AI 来源变更记录验证探针（可选）----
# 离屏驱动真实 MainWindow：切换 AI 来源后，下一次请求时才写一条分界线（延迟合并），
# 启动 / 重复选择同一来源 / 空会话切换都不写记录，且记录不含接口地址与密钥。
#   cmake -S . -B build/ai-source-switch-probe -DHANDHAMMER_BUILD_AI_SOURCE_SWITCH_PROBE=ON
#   cmake --build build/ai-source-switch-probe --target ai_source_switch_probe
option(HANDHAMMER_BUILD_AI_SOURCE_SWITCH_PROBE "构建 AI 来源变更记录验证探针" OFF)
if(HANDHAMMER_BUILD_AI_SOURCE_SWITCH_PROBE)
    add_executable(ai_source_switch_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/ai_source_switch/ai_source_switch_probe.cpp
    )
    target_link_libraries(ai_source_switch_probe PRIVATE handhammer_core)

    enable_testing()
    add_test(NAME ai_source_switch_probe COMMAND ai_source_switch_probe)
    set_tests_properties(ai_source_switch_probe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300)
endif()

# ---- 会话级模型来源恢复验证探针（可选）----
# 离屏驱动真实 MainWindow：切换会话 / 切换工程 / 重启后恢复会话记录的模型；
# 旧模型配置补齐稳定 id，会话字段可选且往返不丢；继续运行不会被恢复逻辑切回外部命令。
#   cmake -S . -B build/session-ai-source-probe -DHANDHAMMER_BUILD_SESSION_AI_SOURCE_PROBE=ON
#   cmake --build build/session-ai-source-probe --target session_ai_source_probe
option(HANDHAMMER_BUILD_SESSION_AI_SOURCE_PROBE "构建会话级模型来源恢复验证探针" OFF)
if(HANDHAMMER_BUILD_SESSION_AI_SOURCE_PROBE)
    add_executable(session_ai_source_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/session_ai_source/session_ai_source_probe.cpp
    )
    target_link_libraries(session_ai_source_probe PRIVATE handhammer_core)

    enable_testing()
    add_test(NAME session_ai_source_probe COMMAND session_ai_source_probe)
    set_tests_properties(session_ai_source_probe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300)
endif()

# ---- 输入提示验证探针（可选）----
# 只编译 CodeEditor 及其语法高亮依赖，离屏验证补全弹窗、候选合并与插入：
#   cmake -S . -B build/completion-probe -DHANDHAMMER_BUILD_COMPLETION_PROBE=ON
#   cmake --build build/completion-probe --target completion_probe
option(HANDHAMMER_BUILD_COMPLETION_PROBE "构建输入提示验证探针" OFF)
if(HANDHAMMER_BUILD_COMPLETION_PROBE)
    add_executable(completion_probe
        src/CodeEditor.h
        src/CodeEditor.cpp
        src/SafeFileWriter.h
        src/SafeFileWriter.cpp
        src/TextFileCodec.h
        src/TextFileCodec.cpp
        src/SyntaxHighlighter.h
        src/SyntaxHighlighter.cpp
        src/EmojiFont.h
        src/EmojiFont.cpp
        src/MemberCompletion.h
        src/MemberCompletion.cpp
        verification/completion/completion_probe.cpp
    )
    target_include_directories(completion_probe PRIVATE src)
    target_link_libraries(completion_probe PRIVATE Qt6::Widgets Qt6::Core5Compat)

    enable_testing()
    add_test(NAME completion_probe COMMAND completion_probe)
    set_tests_properties(completion_probe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 120)
endif()

# ---- emoji 渲染与光标列换算验证探针（可选）----
# 只编译 CodeEditor + SyntaxHighlighter，离屏验证彩色 emoji 字体族命中、
# 码点呈现属性判定、复合序列不拆段、与字符串/注释前景色叠加，以及含 emoji
# 行上「UTF-16 码元列」与「文件字节偏移」的互相可逆：
#   cmake -S . -B build/emoji-render-probe -DHANDHAMMER_BUILD_EMOJI_RENDER_PROBE=ON
#   cmake --build build/emoji-render-probe --target emoji_render_probe
# 注意：未安装彩色 emoji 字体时，渲染类断言自动 SKIP（只跑列换算），避免误报。
option(HANDHAMMER_BUILD_EMOJI_RENDER_PROBE "构建 emoji 渲染验证探针" OFF)
if(HANDHAMMER_BUILD_EMOJI_RENDER_PROBE)
    add_executable(emoji_render_probe
        src/CodeEditor.h
        src/CodeEditor.cpp
        src/SafeFileWriter.h
        src/SafeFileWriter.cpp
        src/TextFileCodec.h
        src/TextFileCodec.cpp
        src/SyntaxHighlighter.h
        src/SyntaxHighlighter.cpp
        src/EmojiFont.h
        src/EmojiFont.cpp
        src/MemberCompletion.h
        src/MemberCompletion.cpp
        verification/emoji_render/emoji_render_probe.cpp
    )
    target_include_directories(emoji_render_probe PRIVATE src)
    target_link_libraries(emoji_render_probe PRIVATE Qt6::Widgets Qt6::Core5Compat)

    enable_testing()
    add_test(NAME emoji_render_probe COMMAND emoji_render_probe)
    set_tests_properties(emoji_render_probe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 120)
endif()

# ---- 自动换行与折行滚动定位验证探针（可选）----
# 只编译 CodeEditor + SyntaxHighlighter，离屏验证换行开关、长行确实拆成多个
# 视觉行，以及折行/不折行两种模式下 setTopOffset ↔ topOffset 的往返一致性：
#   cmake -S . -B build/word-wrap-probe -DHANDHAMMER_BUILD_WORD_WRAP_PROBE=ON
#   cmake --build build/word-wrap-probe --target word_wrap_probe
option(HANDHAMMER_BUILD_WORD_WRAP_PROBE "构建自动换行验证探针" OFF)
if(HANDHAMMER_BUILD_WORD_WRAP_PROBE)
    add_executable(word_wrap_probe
        src/CodeEditor.h
        src/CodeEditor.cpp
        src/SafeFileWriter.h
        src/SafeFileWriter.cpp
        src/TextFileCodec.h
        src/TextFileCodec.cpp
        src/SyntaxHighlighter.h
        src/SyntaxHighlighter.cpp
        src/EmojiFont.h
        src/EmojiFont.cpp
        src/MemberCompletion.h
        src/MemberCompletion.cpp
        verification/word_wrap/word_wrap_probe.cpp
    )
    target_include_directories(word_wrap_probe PRIVATE src)
    target_link_libraries(word_wrap_probe PRIVATE Qt6::Widgets Qt6::Core5Compat)

    enable_testing()
    add_test(NAME word_wrap_probe COMMAND word_wrap_probe)
    set_tests_properties(word_wrap_probe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 120)
endif()

# ---- 办公文档外开验证探针（可选）----
# 离屏驱动真实 MainWindow：双击 docx/pdf 交给系统关联程序（用假 xdg-open 注入 PATH），
# 并验证无关联程序时回退十六进制、普通文本/二进制仍走编辑器：
#   cmake -S . -B build/document-open-probe -DHANDHAMMER_BUILD_DOCUMENT_OPEN_PROBE=ON
#   cmake --build build/document-open-probe --target document_open_probe
option(HANDHAMMER_BUILD_DOCUMENT_OPEN_PROBE "构建办公文档外开验证探针" OFF)
if(HANDHAMMER_BUILD_DOCUMENT_OPEN_PROBE)
    add_executable(document_open_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/document_open/document_open_probe.cpp
    )
    target_link_libraries(document_open_probe PRIVATE handhammer_core)

    enable_testing()
    add_test(NAME document_open_probe COMMAND document_open_probe)
    set_tests_properties(document_open_probe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300)
endif()

# ---- 执行命令确认对话框验证探针（可选）----
# 只编译 AiCommandDialog + CommandAllowList，不依赖 libclang，便于快速回归：
#   cmake -S . -B build/command-dialog-probe -DHANDHAMMER_BUILD_COMMAND_DIALOG_PROBE=ON
#   cmake --build build/command-dialog-probe --target command_dialog_probe
option(HANDHAMMER_BUILD_COMMAND_DIALOG_PROBE "构建执行命令确认对话框验证探针" OFF)
if(HANDHAMMER_BUILD_COMMAND_DIALOG_PROBE)
    add_executable(command_dialog_probe
        src/AiCommandDialog.h
        src/AiCommandDialog.cpp
        src/CommandAllowList.h
        src/CommandAllowList.cpp
        src/SafeFileWriter.h
        src/SafeFileWriter.cpp
        verification/command_dialog/command_dialog_probe.cpp
    )
    target_include_directories(command_dialog_probe PRIVATE src)
    target_link_libraries(command_dialog_probe PRIVATE Qt6::Widgets)

    enable_testing()
    add_test(NAME command_dialog_probe COMMAND command_dialog_probe)
    set_tests_properties(command_dialog_probe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60)
endif()

# ---- 命令白名单验证探针（可选）----
# 只编译 CommandAllowList（纯 QtCore），验证匹配键、会话/永久两级放行与过期淘汰：
#   cmake -S . -B build/command-allowlist-probe -DHANDHAMMER_BUILD_COMMAND_ALLOWLIST_PROBE=ON
#   cmake --build build/command-allowlist-probe --target command_allowlist_probe
option(HANDHAMMER_BUILD_COMMAND_ALLOWLIST_PROBE "构建命令白名单验证探针" OFF)
if(HANDHAMMER_BUILD_COMMAND_ALLOWLIST_PROBE)
    add_executable(command_allowlist_probe
        src/CommandAllowList.h
        src/CommandAllowList.cpp
        src/SafeFileWriter.h
        src/SafeFileWriter.cpp
        verification/command_allowlist/command_allowlist_probe.cpp
    )
    target_include_directories(command_allowlist_probe PRIVATE src)
    target_link_libraries(command_allowlist_probe PRIVATE Qt6::Core)

    enable_testing()
    add_test(NAME command_allowlist_probe COMMAND command_allowlist_probe)
    set_tests_properties(command_allowlist_probe PROPERTIES TIMEOUT 60)
endif()

# ---- TLS 策略验证探针（可选）----
# 只编译 TlsPolicy 与探针本身，不依赖 libclang / Widgets，便于快速回归：
#   cmake -S . -B build/tls-policy-probe -DHANDHAMMER_BUILD_TLS_POLICY_PROBE=ON
#   cmake --build build/tls-policy-probe --target tls_policy_probe
option(HANDHAMMER_BUILD_TLS_POLICY_PROBE "构建 TLS 策略验证探针" OFF)
if(HANDHAMMER_BUILD_TLS_POLICY_PROBE)
    add_executable(tls_policy_probe
        verification/tls_policy/tls_policy_probe.cpp
        src/TlsPolicy.h
        src/TlsPolicy.cpp
    )
    target_include_directories(tls_policy_probe PRIVATE src)
    target_compile_definitions(tls_policy_probe PRIVATE
        HANDHAMMER_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    target_link_libraries(tls_policy_probe PRIVATE Qt6::Network)

    enable_testing()
    add_test(NAME tls_policy_probe COMMAND tls_policy_probe)
    set_tests_properties(tls_policy_probe PROPERTIES TIMEOUT 120)
endif()

# ---- 整文件改写围栏解析验证探针（可选）----
# 只编译 EditProposal.h 与探针本身，纯 QtCore，便于快速回归解析规则：
#   cmake -S . -B build/edit-proposal-probe -DHANDHAMMER_BUILD_EDIT_PROPOSAL_PROBE=ON
#   cmake --build build/edit-proposal-probe --target edit_proposal_probe
option(HANDHAMMER_BUILD_EDIT_PROPOSAL_PROBE "构建整文件改写围栏解析验证探针" OFF)
if(HANDHAMMER_BUILD_EDIT_PROPOSAL_PROBE)
    add_executable(edit_proposal_probe
        verification/edit_proposal/edit_proposal_probe.cpp
        src/EditProposal.h
    )
    target_include_directories(edit_proposal_probe PRIVATE src)
    target_link_libraries(edit_proposal_probe PRIVATE Qt6::Core)

    enable_testing()
    add_test(NAME edit_proposal_probe COMMAND edit_proposal_probe)
    set_tests_properties(edit_proposal_probe PROPERTIES TIMEOUT 60)
endif()

# ---- 流式稳定性 / 网络故障验证探针（可选）----
# 编译流式稳定性与故障场景两个探针，并注册到 CTest；测试脚本负责启停本地 mock，
# 因此 ctest 一条命令即可覆盖「任意分片边界 + 故障恢复」这条最复杂的链路。
#   cmake -S . -B build/stream-stability-probe -DHANDHAMMER_BUILD_STREAM_STABILITY_PROBE=ON
#   cmake --build build/stream-stability-probe
#   (cd build/stream-stability-probe && ctest -R stream_stability_probe --output-on-failure)
option(HANDHAMMER_BUILD_STREAM_STABILITY_PROBE "构建流式稳定性验证探针" OFF)
if(HANDHAMMER_BUILD_STREAM_STABILITY_PROBE)
    set(HANDHAMMER_STREAM_PROBE_SOURCES
        src/OpenAiCompatProvider.h
        src/OpenAiCompatProvider.cpp
        src/PromptBuilder.h
        src/PromptBuilder.cpp
        src/PromptLibrary.h
        src/PromptLibrary.cpp
        src/AiHistory.h
        src/AiHistory.cpp
        src/AiSessionStore.h
        src/AiSessionStore.cpp
        src/GitTools.h
        src/GitTools.cpp
        src/IndexTools.h
        src/IndexTools.cpp
        src/ProjectTools.h
        src/ProjectTools.cpp
        src/PatchApplier.h
        src/PatchApplier.cpp
        src/CommandRunner.h
        src/CommandRunner.cpp
        src/HttpStreamTransport.h
        src/HttpStreamTransport.cpp
        src/Diagnostics.h
        src/Diagnostics.cpp
        src/PatchVerify.h
        src/PatchVerify.cpp
        src/RepoMap.h
        src/AiProvider.h
        src/TokenBudget.h
        src/TokenBudget.cpp
        src/AgentLoop.h
        src/AgentLoop.cpp
        src/RunStore.h
        src/RunStore.cpp
        src/TaskStore.h
        src/TaskStore.cpp
        src/WorkspaceCheckpoint.h
        src/WorkspaceCheckpoint.cpp
        src/BuildProbe.h
        src/BuildProbe.cpp
        src/EditProposal.h
        src/IndexBuilder.h
        src/IndexBuilder.cpp
        src/TextSearchIndex.h
        src/TextSearchIndex.cpp
        src/ClangIndex.h
        src/ClangIndex.cpp
        src/SystemInfo.h
        src/SystemInfo.cpp
        src/TlsPolicy.h
        src/TlsPolicy.cpp
        src/CommandAllowList.h
        src/CommandAllowList.cpp
        src/SafeFileWriter.h
        src/SafeFileWriter.cpp
    )
    add_executable(stream_stability_probe ${HANDHAMMER_STREAM_PROBE_SOURCES}
        verification/stream_stability/stream_stability_probe.cpp)
    add_executable(scenario_probe ${HANDHAMMER_STREAM_PROBE_SOURCES}
        verification/stream_stability/scenario_probe.cpp)
    foreach(probe stream_stability_probe scenario_probe)
        target_include_directories(${probe} PRIVATE src ${LIBCLANG_INCLUDE_DIR} third_party/md4c)
        target_compile_definitions(${probe} PRIVATE
            HANDHAMMER_INDEX_CXX_STANDARD=${HANDHAMMER_INDEX_CXX_STANDARD})
        target_link_libraries(${probe} PRIVATE Qt6::Network Qt6::Concurrent Qt6::Core Qt6::Sql ${LIBCLANG_LIBRARY} handhammer_libllvm)
    endforeach()

    enable_testing()
    add_test(NAME stream_stability_probe
        COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/verification/stream_stability/ctest_run.sh
                $<TARGET_FILE:stream_stability_probe>
                $<TARGET_FILE:scenario_probe>
                4)
    set_tests_properties(stream_stability_probe PROPERTIES TIMEOUT 300)
endif()

# ---- AgentLoop 工具循环 mock 验证探针（可选）----
# 直接驱动 AgentLoop 对接本地 mock 服务，覆盖非法参数、缓存命中、length 截断、
# 上下文打桩与轮龄老化打桩；同一条命令还跑「暂存 / 同轮提交」端到端场景（挂真实 provider
# 的工具集，因此需要 libclang 支撑的索引工具源文件）。
#   cmake -S . -B build/agent-loop-probe -DHANDHAMMER_BUILD_AGENT_LOOP_PROBE=ON
#   cmake --build build/agent-loop-probe --target agent_loop_probe
#   (cd build/agent-loop-probe && ctest -R agent_loop_probe --output-on-failure)
# AgentLoop + 真实 Provider 工具集共用的源文件清单：agent_loop_probe 与 eval_runner
# 都直接链接这些产品代码，避免两份清单漂移。
set(HANDHAMMER_AGENT_RUNTIME_SOURCES
    src/TokenBudget.h
    src/TokenBudget.cpp
    src/AgentLoop.h
    src/AgentLoop.cpp
    src/RunStore.h
    src/RunStore.cpp
    src/TaskStore.h
    src/TaskStore.cpp
    src/WorkspaceCheckpoint.h
    src/WorkspaceCheckpoint.cpp
    src/EditProposal.h
    src/TlsPolicy.h
    src/TlsPolicy.cpp
    src/OpenAiCompatProvider.h
    src/OpenAiCompatProvider.cpp
    src/PromptBuilder.h
    src/PromptBuilder.cpp
    src/PromptLibrary.h
    src/PromptLibrary.cpp
    src/AiHistory.h
    src/AiHistory.cpp
    src/AiSessionStore.h
    src/AiSessionStore.cpp
    src/GitTools.h
    src/GitTools.cpp
    src/IndexTools.h
    src/IndexTools.cpp
    src/ProjectTools.h
    src/ProjectTools.cpp
    src/PatchApplier.h
    src/PatchApplier.cpp
    src/CommandRunner.h
    src/CommandRunner.cpp
    src/HttpStreamTransport.h
    src/HttpStreamTransport.cpp
    src/Diagnostics.h
    src/Diagnostics.cpp
    src/PatchVerify.h
    src/PatchVerify.cpp
    src/RepoMap.h
    src/AiProvider.h
    src/BuildProbe.h
    src/BuildProbe.cpp
    src/IndexBuilder.h
    src/IndexBuilder.cpp
    src/TextSearchIndex.h
    src/TextSearchIndex.cpp
    src/ClangIndex.h
    src/ClangIndex.cpp
    src/SystemInfo.h
    src/SystemInfo.cpp
    src/CommandAllowList.h
    src/CommandAllowList.cpp
    src/SafeFileWriter.h
    src/SafeFileWriter.cpp
)

option(HANDHAMMER_BUILD_AGENT_LOOP_PROBE "构建 AgentLoop 工具循环验证探针" OFF)
if(HANDHAMMER_BUILD_AGENT_LOOP_PROBE)
    add_executable(agent_loop_probe
        verification/agent_loop/agent_loop_probe.cpp
        verification/agent_loop/staged_tools_probe.cpp
        ${HANDHAMMER_AGENT_RUNTIME_SOURCES}
    )
    target_include_directories(agent_loop_probe PRIVATE src ${LIBCLANG_INCLUDE_DIR} third_party/md4c)
    # 「提交后 run_build 编译新代码」要在临时工程里真的跑一次 cmake 配置
    target_compile_definitions(agent_loop_probe PRIVATE
        HANDHAMMER_CMAKE_COMMAND="${CMAKE_COMMAND}"
        HANDHAMMER_INDEX_CXX_STANDARD=${HANDHAMMER_INDEX_CXX_STANDARD})
    target_link_libraries(agent_loop_probe PRIVATE
        Qt6::Network Qt6::Concurrent Qt6::Core Qt6::Sql ${LIBCLANG_LIBRARY} handhammer_libllvm)

    enable_testing()
    add_test(NAME agent_loop_probe
        COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/verification/agent_loop/ctest_run.sh
                $<TARGET_FILE:agent_loop_probe>)
    set_tests_properties(agent_loop_probe PROPERTIES TIMEOUT 300)

    # 无头执行器端到端：驱动真实的 handhammer --agent 二进制对 mock 服务。
    add_test(NAME agent_cli_probe
        COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/verification/agent_cli/ctest_run.sh
                $<TARGET_FILE:handhammer>)
    set_tests_properties(agent_cli_probe PROPERTIES TIMEOUT 180)
endif()

# ---- T9 任务级 eval 驱动（可选）----
# 真实 Provider 修 fixture 中的缺陷，oracle 为 cmake --build + ctest；
# selftest 用本地 mock 服务验证「修缺陷 → 构建 → 测试」整条链路。
#   cmake -S . -B build/eval -DHANDHAMMER_BUILD_EVAL_RUNNER=ON
#   cmake --build build/eval --target eval_runner
#   HANDHAMMER_EVAL_BASE_URL=... HANDHAMMER_EVAL_API_KEY=... \
#       build/eval/eval_runner run
#   (cd build/eval && ctest -R eval_runner_selftest --output-on-failure)
option(HANDHAMMER_BUILD_EVAL_RUNNER "构建任务级 eval 驱动" OFF)
if(HANDHAMMER_BUILD_EVAL_RUNNER)
    add_executable(eval_runner
        verification/eval/eval_runner.cpp
        ${HANDHAMMER_AGENT_RUNTIME_SOURCES}
    )
    target_include_directories(eval_runner PRIVATE src ${LIBCLANG_INCLUDE_DIR} third_party/md4c)
    target_compile_definitions(eval_runner PRIVATE
        HANDHAMMER_CMAKE_COMMAND="${CMAKE_COMMAND}"
        HANDHAMMER_CTEST_COMMAND="${CMAKE_CTEST_COMMAND}"
        HANDHAMMER_INDEX_CXX_STANDARD=${HANDHAMMER_INDEX_CXX_STANDARD}
        HANDHAMMER_EVAL_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/verification/eval"
        HANDHAMMER_EVAL_CLI_PATH="$<TARGET_FILE:handhammer>")
    target_link_libraries(eval_runner PRIVATE
        Qt6::Network Qt6::Concurrent Qt6::Core Qt6::Sql ${LIBCLANG_LIBRARY} handhammer_libllvm)
    # --via-cli 直接执行产品无头入口，先保证二进制存在。
    add_dependencies(eval_runner handhammer)

    enable_testing()
    add_test(NAME eval_runner_selftest
        COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/verification/eval/ctest_run.sh
                $<TARGET_FILE:eval_runner>)
    set_tests_properties(eval_runner_selftest PROPERTIES TIMEOUT 300)
endif()

# ---- M0 性能基线探针（可选，默认不进 ctest）----
# 这是 P0-8 的一次性测量工具；60k 合成工程生成 + 索引耗时较长，故不放进
# scripts/verify.sh 的回归套件中。需要重测时手动 cmake -D...=ON 并运行。
option(HANDHAMMER_BUILD_M0_BASELINE_PROBE "构建 M0 性能基线测量器" OFF)
if(HANDHAMMER_BUILD_M0_BASELINE_PROBE)
    add_executable(m0_baseline_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/m0_baseline/m0_baseline_probe.cpp
    )
    target_link_libraries(m0_baseline_probe PRIVATE handhammer_core)
endif()

# ---- P0-2/P0-4/P0-6 第二周专项探针（可选，默认 OFF）----
# 分别验证：三处 save() 原子写、索引续做从 validBytes 继续、per-Tab 外部修改检测。
option(HANDHAMMER_BUILD_NONATOMIC_WRITES_PROBE "构建非原子写改造专项探针" OFF)
if(HANDHAMMER_BUILD_NONATOMIC_WRITES_PROBE)
    add_executable(nonatomic_writes_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/nonautic_writes/nonatomic_writes_probe.cpp
    )
    target_link_libraries(nonatomic_writes_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME nonatomic_writes_probe COMMAND nonatomic_writes_probe)
    set_tests_properties(nonatomic_writes_probe PROPERTIES TIMEOUT 120)
endif()

option(HANDHAMMER_BUILD_INDEX_RESUME_PROBE "构建索引续做专项探针" OFF)
if(HANDHAMMER_BUILD_INDEX_RESUME_PROBE)
    add_executable(index_resume_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/index_resume/index_resume_probe.cpp
    )
    target_link_libraries(index_resume_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME index_resume_probe COMMAND index_resume_probe)
    set_tests_properties(index_resume_probe PROPERTIES TIMEOUT 300)
endif()

option(HANDHAMMER_BUILD_EXTERNAL_MODIFICATION_PROBE "构建外部修改检测专项探针" OFF)
if(HANDHAMMER_BUILD_EXTERNAL_MODIFICATION_PROBE)
    add_executable(external_modification_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/external_modification/external_modification_probe.cpp
    )
    target_link_libraries(external_modification_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME external_modification_probe COMMAND external_modification_probe)
    set_tests_properties(external_modification_probe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 120)
endif()

# ---- P0-1/P0-3 第一周专项探针（可选，默认 OFF）----
# P0-1：GBK/CRLF 往返 + safeWriteFile 杀进程原子性 + 权限保留；
# P0-3：旧凭据迁移不丢 key、旧键清除、配置文件 0600。
option(HANDHAMMER_BUILD_TEXT_IO_PROBE "构建文本读写/原子写专项探针" OFF)
if(HANDHAMMER_BUILD_TEXT_IO_PROBE)
    add_executable(text_io_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/text_io/text_io_probe.cpp
    )
    target_link_libraries(text_io_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME text_io_probe COMMAND text_io_probe)
    set_tests_properties(text_io_probe PROPERTIES TIMEOUT 120)
endif()

option(HANDHAMMER_BUILD_CREDENTIAL_SECURITY_PROBE "构建凭据落盘安全专项探针" OFF)
if(HANDHAMMER_BUILD_CREDENTIAL_SECURITY_PROBE)
    add_executable(credential_security_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/credential_security/credential_security_probe.cpp
    )
    target_link_libraries(credential_security_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME credential_security_probe COMMAND credential_security_probe)
    set_tests_properties(credential_security_probe PROPERTIES TIMEOUT 120)
endif()

option(HANDHAMMER_BUILD_DIAGNOSTICS_PROBE "构建单文件语法自检专项探针" OFF)
if(HANDHAMMER_BUILD_DIAGNOSTICS_PROBE)
    add_executable(diagnostics_probe
        verification/diagnostics/diagnostics_probe.cpp
        src/Diagnostics.h
        src/Diagnostics.cpp
        src/BuildProbe.h
        src/BuildProbe.cpp
        src/ToolRegistry.h
    )
    target_include_directories(diagnostics_probe PRIVATE src)
    target_link_libraries(diagnostics_probe PRIVATE Qt6::Core)
    enable_testing()
    add_test(NAME diagnostics_probe COMMAND diagnostics_probe)
    set_tests_properties(diagnostics_probe PROPERTIES TIMEOUT 120)
endif()

# ---- C4-1：patch 后自动轻量校验专项探针 ----
option(HANDHAMMER_BUILD_PATCH_VERIFY_PROBE "构建 patch 暂存后自动语法校验专项探针" OFF)
if(HANDHAMMER_BUILD_PATCH_VERIFY_PROBE)
    add_executable(patch_verify_probe
        verification/patch_verify/patch_verify_probe.cpp
        src/PatchVerify.h
        src/PatchVerify.cpp
        src/Diagnostics.h
        src/Diagnostics.cpp
        src/BuildProbe.h
        src/BuildProbe.cpp
        src/RunStore.h
        src/RunStore.cpp
        src/ToolRegistry.h
    )
    target_include_directories(patch_verify_probe PRIVATE src)
    target_link_libraries(patch_verify_probe PRIVATE Qt6::Core)
    enable_testing()
    add_test(NAME patch_verify_probe COMMAND patch_verify_probe)
    set_tests_properties(patch_verify_probe PROPERTIES TIMEOUT 120)
endif()

# ---- P1-5：SQLite FTS5 全文检索专项探针 ----
option(HANDHAMMER_BUILD_FTS_SEARCH_PROBE "构建 FTS5 全文检索专项探针" OFF)
if(HANDHAMMER_BUILD_FTS_SEARCH_PROBE)
    add_executable(fts_search_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/fts_search/fts_search_probe.cpp
    )
    target_include_directories(fts_search_probe PRIVATE src ${LIBCLANG_INCLUDE_DIR} third_party/md4c)
    target_link_libraries(fts_search_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME fts_search_probe COMMAND fts_search_probe)
    set_tests_properties(fts_search_probe PROPERTIES TIMEOUT 300)
endif()

# ---- P1-6：并行索引专项探针 ----
# 同一份合成工程分别走单实例串行与多线程并行，校验索引结果一致并量化提速。
option(HANDHAMMER_BUILD_PARALLEL_INDEX_PROBE "构建并行索引专项探针" OFF)
if(HANDHAMMER_BUILD_PARALLEL_INDEX_PROBE)
    add_executable(parallel_index_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/parallel_index/parallel_index_probe.cpp
    )
    target_link_libraries(parallel_index_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME parallel_index_probe COMMAND parallel_index_probe)
    set_tests_properties(parallel_index_probe PROPERTIES TIMEOUT 300)
endif()

# ---- P2-4：token 预算估算专项探针 ----
# 校验 ASCII/中文/其它 Unicode 分权、上下文预算公式、误差计算与 tokenizer schema。
option(HANDHAMMER_BUILD_TOKEN_BUDGET_PROBE "构建 token 预算估算专项探针" OFF)
if(HANDHAMMER_BUILD_TOKEN_BUDGET_PROBE)
    add_executable(token_budget_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/token_budget/token_budget_probe.cpp
    )
    target_link_libraries(token_budget_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME token_budget_probe COMMAND token_budget_probe)
    set_tests_properties(token_budget_probe PROPERTIES TIMEOUT 120)
endif()

# ---- P2-1：clangd LSP 阶段一专项探针（内置桩服务，无需本机 clangd）----
option(HANDHAMMER_BUILD_LSP_PROBE "构建 clangd LSP 专项探针" OFF)
if(HANDHAMMER_BUILD_LSP_PROBE)
    add_executable(lsp_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/lsp/lsp_probe.cpp
    )
    target_link_libraries(lsp_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME lsp_probe COMMAND lsp_probe)
    set_tests_properties(lsp_probe PROPERTIES TIMEOUT 120)
endif()

# ---- P2-2：结构化 tool 消息专项探针 ----
option(HANDHAMMER_BUILD_STRUCTURED_HISTORY_PROBE "构建结构化 tool 消息专项探针" OFF)
if(HANDHAMMER_BUILD_STRUCTURED_HISTORY_PROBE)
    add_executable(structured_history_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/structured_history/structured_history_probe.cpp
    )
    target_link_libraries(structured_history_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME structured_history_probe COMMAND structured_history_probe)
    set_tests_properties(structured_history_probe PROPERTIES TIMEOUT 120)
endif()

# ---- P2-3：提示词外部化 + 稳定前缀专项探针 ----
option(HANDHAMMER_BUILD_PROMPT_PREFIX_PROBE "构建提示词外部化与稳定前缀专项探针" OFF)
if(HANDHAMMER_BUILD_PROMPT_PREFIX_PROBE)
    add_executable(prompt_prefix_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/prompt_prefix/prompt_prefix_probe.cpp
    )
    target_link_libraries(prompt_prefix_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME prompt_prefix_probe COMMAND prompt_prefix_probe)
    set_tests_properties(prompt_prefix_probe PROPERTIES TIMEOUT 120)
endif()

# ---- 工程级上下文：AGENTS.md 规则 + .handhammer/commands 自定义命令 ----
option(HANDHAMMER_BUILD_PROJECT_CONTEXT_PROBE "构建工程规则与自定义命令专项探针" OFF)
if(HANDHAMMER_BUILD_PROJECT_CONTEXT_PROBE)
    add_executable(project_context_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/project_context/project_context_probe.cpp
    )
    target_link_libraries(project_context_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME project_context_probe COMMAND project_context_probe)
    set_tests_properties(project_context_probe PROPERTIES TIMEOUT 120)
endif()

# ---- P2-5：工作区 checkpoint 专项探针 ----
option(HANDHAMMER_BUILD_WORKSPACE_CHECKPOINT_PROBE "构建工作区 checkpoint 专项探针" OFF)
if(HANDHAMMER_BUILD_WORKSPACE_CHECKPOINT_PROBE)
    add_executable(workspace_checkpoint_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/workspace_checkpoint/workspace_checkpoint_probe.cpp
    )
    target_link_libraries(workspace_checkpoint_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME workspace_checkpoint_probe COMMAND workspace_checkpoint_probe)
    set_tests_properties(workspace_checkpoint_probe PROPERTIES TIMEOUT 180)
endif()

# ---- 外部命令后端（traecli）专项探针 ----
option(HANDHAMMER_BUILD_EXTERNAL_PROVIDER_PROBE "构建外部命令后端专项探针" OFF)
if(HANDHAMMER_BUILD_EXTERNAL_PROVIDER_PROBE)
    add_executable(external_provider_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/external_provider/external_provider_probe.cpp
    )
    target_link_libraries(external_provider_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME external_provider_probe COMMAND external_provider_probe)
    set_tests_properties(external_provider_probe PROPERTIES TIMEOUT 120)
endif()

# ---- P2-6：结构化 git 工具专项探针 ----
option(HANDHAMMER_BUILD_GIT_TOOLS_PROBE "构建结构化 git 工具专项探针" OFF)
if(HANDHAMMER_BUILD_GIT_TOOLS_PROBE)
    add_executable(git_tools_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/git_tools/git_tools_probe.cpp
    )
    target_link_libraries(git_tools_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME git_tools_probe COMMAND git_tools_probe)
    set_tests_properties(git_tools_probe PROPERTIES TIMEOUT 180)
endif()

# ---- P2-7：可观测性导出专项探针 ----
option(HANDHAMMER_BUILD_TRACE_EXPORT_PROBE "构建轨迹导出专项探针" OFF)
if(HANDHAMMER_BUILD_TRACE_EXPORT_PROBE)
    add_executable(trace_export_probe
        $<TARGET_OBJECTS:handhammer_core>
        verification/trace_export/trace_export_probe.cpp
    )
    target_link_libraries(trace_export_probe PRIVATE handhammer_core)
    enable_testing()
    add_test(NAME trace_export_probe COMMAND trace_export_probe)
    set_tests_properties(trace_export_probe PROPERTIES TIMEOUT 120)
endif()

# ---- 多语言（i18n）----
# 英文为源语言，仅需把中文/西班牙文/葡语 .ts 编译成 .qm，并放到可执行文件同级的 translations/ 目录。
# 发行版若未安装 qttools（lrelease），则直接使用仓库中预生成的 .qm。
set(TRANSLATION_LANGS cn es pt)
set(TS_FILES)
set(QM_FILES)
foreach(LANG ${TRANSLATION_LANGS})
    list(APPEND TS_FILES ${CMAKE_CURRENT_SOURCE_DIR}/translations/handhammer_${LANG}.ts)
    list(APPEND QM_FILES ${CMAKE_CURRENT_BINARY_DIR}/translations/handhammer_${LANG}.qm)
endforeach()
find_program(LRELEASE_EXECUTABLE NAMES lrelease-qt6 lrelease6 lrelease)

# 某些发行版的 /usr/bin/lrelease 只是 qtchooser 壳，真实二进制可能缺失，
# 这里实际执行一次以确认可用，避免构建期报错。
set(LRELEASE_USABLE FALSE)
if(LRELEASE_EXECUTABLE)
    execute_process(COMMAND ${LRELEASE_EXECUTABLE} -version
        RESULT_VARIABLE LRELEASE_RESULT OUTPUT_QUIET ERROR_QUIET)
    if(LRELEASE_RESULT EQUAL 0)
        set(LRELEASE_USABLE TRUE)
    endif()
endif()

if(LRELEASE_USABLE)
    set(LRELEASE_COMMANDS COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/translations)
    foreach(LANG ${TRANSLATION_LANGS})
        list(APPEND LRELEASE_COMMANDS
            COMMAND ${LRELEASE_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/translations/handhammer_${LANG}.ts
                    -qm ${CMAKE_CURRENT_BINARY_DIR}/translations/handhammer_${LANG}.qm)
    endforeach()
    add_custom_command(OUTPUT ${QM_FILES}
        ${LRELEASE_COMMANDS}
        DEPENDS ${TS_FILES}
        COMMENT "生成中文/西班牙文/葡语翻译")
    add_custom_target(translations DEPENDS ${QM_FILES})
    add_dependencies(handhammer translations)
else()
    message(STATUS "未找到 lrelease，改用仓库中预生成的 translations/*.qm")
    foreach(LANG ${TRANSLATION_LANGS})
        add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/translations/handhammer_${LANG}.qm
            COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/translations
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    ${CMAKE_CURRENT_SOURCE_DIR}/translations/handhammer_${LANG}.qm
                    ${CMAKE_CURRENT_BINARY_DIR}/translations/handhammer_${LANG}.qm
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/translations/handhammer_${LANG}.qm
            COMMENT "复制 ${LANG} 翻译")
    endforeach()
    add_custom_target(translations DEPENDS ${QM_FILES})
    add_dependencies(handhammer translations)
endif()
