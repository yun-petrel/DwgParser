# DwgParser2 顶层构建入口（GJ-1）。
#
# 设计要点：
#   * 唯一装载器：env.local 由 tools/envfile.py 解析，build.py 以环境变量注入；
#     本文件不解析 env.local（避免双装载器）。
#   * CRT/MFC 组合成对并由 dwg_apply_global_options() 在配置期守死：
#       SHARED = /MD + 共享 MFC + _AFXDLL
#       STATIC = /MT + 静态 MFC（uafxcw + mfcs140u）
#   * SHARED 档让并行车道只重链 1 个 DLL + 薄 exe，降低重链开销；
#     全量测试通过后可把 DWG_BUILD_SHARED 回切 OFF 得到 /MT 静态产物。
cmake_minimum_required(VERSION 3.20)
project(DwgParser2 LANGUAGES CXX VERSION 0.1.0)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(DwgHelpers)
include(DwgDeploy)   # L206：DWG_DEPLOY_DIR 与 dwg_deploy_artifact()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(DWG_BUILD_SHARED "建 SHARED 库（/MD + 共享 MFC + _AFXDLL）" ON)
option(DWG_STATIC_MFC "静态 MFC（/MT 档必须为 ON）" OFF)
option(DWG_ENABLE_PCH "对 dwg_core 启用 std-only 预编译头" ON)
option(DWG_BUILD_TESTS "构建 tests/（存在时）" ON)
option(DWG_ENABLE_ASAN "地址 sanitizer 档（给 MFC 宿主壳加 /fsanitize=address，不再改 MFC 链接）" OFF)

if(DWG_BUILD_SHARED AND DWG_STATIC_MFC)
    message(FATAL_ERROR "非法组合：DWG_BUILD_SHARED=ON 与 DWG_STATIC_MFC=ON 不能同时成立。")
endif()
if(NOT DWG_BUILD_SHARED AND NOT DWG_STATIC_MFC)
    message(FATAL_ERROR "非法组合：DWG_BUILD_SHARED=OFF 必须同时 DWG_STATIC_MFC=ON。")
endif()

# CMake 4.3 在中文 Windows 上会把 cl 的 /showIncludes 前缀按 ANSI 误读成
# “娉ㄦ剰: 鍖呭惈鏂囦欢:”，导致 ninja 的 msvc deps 永远匹配不上（每次全量重编）。
# 实测 cl 走管道输出 UTF-8 “注意: 包含文件:”；这里显式钉正前缀。
if(MSVC)
    set(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "注意: 包含文件:" CACHE STRING "" FORCE)
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "注意: 包含文件:" CACHE STRING "" FORCE)
endif()

dwg_apply_global_options()

# 输出集中到 out/build-<lane>/{bin,lib}；C: 与 D: 是同一块 NVMe，中间文件由
# build.py 把 TMP/TEMP 指到 out/build-<lane>/tmp，避免 cl 默认写 C:。
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# ---- MFC 探测：仅 MSVC + atlmfc 齐备时加入；未命中给出探测路径清单并跳过 ----
if(MSVC)
    dwg_find_mfc_root(_dwg_mfc_root)
    if(_dwg_mfc_root)
        set(DWG_MFC_ROOT "${_dwg_mfc_root}" CACHE PATH "atlmfc 根目录（含 include/afxwin.h）")
        if(DWG_BUILD_SHARED)
            if(DWG_MFC_SHARED_OK)
                set(DWG_ADD_MFC ON)
            else()
                message(STATUS "dwg_cad_mfc: SKIPPED (shared MFC import libs mfc140u.lib/mfcs140u.lib not found under ${DWG_MFC_ROOT})")
            endif()
        else()
            if(DWG_MFC_STATIC_OK)
                set(DWG_ADD_MFC ON)
            else()
                message(STATUS "dwg_cad_mfc: SKIPPED (static MFC libs uafxcw.lib/mfcs140u.lib not found under ${DWG_MFC_ROOT})")
            endif()
        endif()
    else()
        message(STATUS "dwg_cad_mfc: SKIPPED (atlmfc not found)")
        message(STATUS "  probed DWG_MFC_ROOT=$ENV{DWG_MFC_ROOT}")
        message(STATUS "  probed DWG_VS_ROOT=$ENV{DWG_VS_ROOT} -> VC/Tools/MSVC/*/atlmfc/include/afxwin.h")
        message(STATUS "  probed D:/vs2026/VC/Tools/MSVC/*/atlmfc/include/afxwin.h")
    endif()
endif()

# ---- 子项目；顺序即依赖方向 Core -> Rendering -> Api -> Cli ----
add_subdirectory(Core)
add_subdirectory(Rendering)
add_subdirectory(Api)
add_subdirectory(Cli)
# add_subdirectory(UOCli)  # 本地未同步 UOCli 模块
if(DWG_ADD_MFC)
    add_subdirectory(Mfc)
endif()

# PCH 只施加于 dwg_core（244 TU），且只含 std 头，不碰仓内业务头，
# 避免与各 TU 自身的 include 顺序冲突。dwg_rendering 的 SHX 生成 TU 不吃 PCH。
if(DWG_ENABLE_PCH)
    target_precompile_headers(dwg_core PRIVATE
        "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/cmake/dwg_pch.h>")
    message(STATUS "dwg_core: PCH ON (std-only: ${CMAKE_CURRENT_SOURCE_DIR}/cmake/dwg_pch.h)")
else()
    message(STATUS "dwg_core: PCH OFF")
endif()

# tests 属 GJ-4，本轮必须容忍缺席。
if(DWG_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
    enable_testing()
    add_subdirectory(tests)
elseif(DWG_BUILD_TESTS)
    message(STATUS "tests: SKIPPED (tests/CMakeLists.txt absent)")
endif()

# L206：部署目录伪目标 —— 即使本轮没有目标重链，也保证目录存在（关闭时跳过）。
if(NOT "${DWG_DEPLOY_DIR}" STREQUAL "")
    add_custom_target(dwg_deploy ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory "${DWG_DEPLOY_DIR}"
        COMMENT "确保部署目录存在：${DWG_DEPLOY_DIR}")
endif()
