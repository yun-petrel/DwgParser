# dwgcli_core —— 通用命令行面（对应 C# DwgParser.Cli.Program 的「继承面」）。
#
# 为什么拆成库：C# 侧 UOCLI **继承** DwgParser.Cli，不带自有旗标时把 argv 整支交棒过去。
# C++ 侧要复刻这一点，就得让 dwg_uocli 能调用通用面的入口 —— 于是把通用面的实现抽成
# 静态库，dwgcli 与 dwg_uocli 各自只放一个瘦 main。
#
# 依赖方向：本库与 dwgcli 的**公开面**依赖仍是 dwg_api；Core 只经 PRIVATE 取头路径
# （见文件下半部分的第四类「IO 工具面」白名单注），不向下传播。
cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(dwg_cli LANGUAGES CXX)
endif()
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../cmake")
include(DwgHelpers)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    dwg_apply_global_options()
    dwg_standalone_add_upstream(Cli)
    message(STATUS "dwg_cli: standalone configure")
endif()
dwg_add_library(dwg_cli_core)

target_sources(dwg_cli_core PRIVATE
    src/args.cpp
    src/commands.cpp
    src/json_entities.cpp
    src/json_dimension_entities.cpp  # Dimension 族键面（t1070 拆件：样式追加键 + points）
    src/command_content.cpp
    src/command_export.cpp
    src/command_inspect.cpp       # 候选清单面（t0258，C# --inspect 同档）
    src/command_multi.cpp         # 同趟多产物面（t0301，C# QueryMode 同语义）
    src/command_diag.cpp          # 只读普查两枚（t0301，--fieldize/--census 接口认领）
    src/command_tables.cpp
    src/command_write.cpp
    src/ops_json.cpp
    src/ops_json_block_attrib.cpp  # addBlockReference attributes 数组解析（t0355 拆分）
    src/ops_json_table.cpp         # 表格族七算子解析（t0375 拆分）
    src/json_value.cpp
    src/run_main.cpp
    src/text_encoding.cpp
)

target_link_libraries(dwg_cli_core PUBLIC dwg_api)

# 头文件给同目录的 main.cpp 与下游 dwg_uocli 共用。
target_include_directories(dwg_cli_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)

# 注（GJ-19 改写）：分层判据 `CliOnlyKnowsApiLayer` 依然成立，但取得的路径从
# 「不可能」变成「显式白名单」—— 原先 Cli 连 Core 的头路径都拿不到，GJ-17 只好用
# `#include "../../Core/include/dwg/core/io/atomic_write.hpp"` 的源文件相对路径绕，
# 而那条判据此前**全仓无机检**，注释写了也不算数。
#
# 现在：
#   * `PRIVATE dwg_core` **只给本库的编译取 Core 头路径**，不进入
#     `INTERFACE_LINK_LIBRARIES`，故下游（dwgcli / dwg_uocli / dwg_tests_l3）
#     **拿不到** Core 头路径 —— 传播面一个字没变。
#   * 允许出现的 Core 头只有**第四类契约面「IO 工具面」白名单**，当前仅一枚：
#     `Core/include/dwg/core/io/atomic_write.hpp`（纯标准库、无领域类型）。
#   * 这条白名单由 `tools/include_gate.py` 机检（白名单外命中或相对路径逃逸即退出 1），
#     `docs/architecture.md` 的第四类契约面段落是它的文字口径。
target_link_libraries(dwg_cli_core PRIVATE dwg_core)

# 注：下游 cli_core 只依赖 dwg_api 的**公开面**；唯一例外是经上条显式白名单取 Core
# 的 IO 工具头（第四类契约面），而非经 Api 泄漏。argv 的编码转换住在本工程
# （text_encoding），不向 Core 借 —— 那是入口层的活儿。

target_compile_features(dwg_cli_core PUBLIC cxx_std_20)

# 瘦入口：只剩「转调 dwg_cli_core」。
add_executable(dwgcli)
target_sources(dwgcli PRIVATE src/main.cpp)
target_link_libraries(dwgcli PRIVATE dwg_cli_core)
target_compile_features(dwgcli PRIVATE cxx_std_20)

# MSVC：窄 main 在中文路径下按 ANSI 代码页解释，宽入口可绕开。
if(MSVC)
    target_compile_definitions(dwgcli PRIVATE UNICODE _UNICODE)
    target_link_options(dwgcli PRIVATE /ENTRY:wmainCRTStartup)
endif()

# MCP stdio 连接器已随 t0738 迁至 UOCli/mcp（归属 UO 面，命名空间 dwg::uocli::mcp）。

# L206：命令行产物链接后落 DWG_DEPLOY_DIR。
dwg_deploy_artifact(dwgcli)
