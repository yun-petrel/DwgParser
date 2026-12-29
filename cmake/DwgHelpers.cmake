# DwgHelpers.cmake —— GJ-1 构建基座的公共 CMake 助手。
#
# 这里只放「顶层与各子项目共用」的最小机制：库类型切换、MSVC 全局选项、
# CRT/MFC 矩阵守卫、MFC 根探测，以及子项目独立 configure 时的上游定位。
# 不在这里解析 env.local：环境文件只由 tools/envfile.py 单点解析，build.py 以
# 环境变量注入，避免出现第二个装载器。
include_guard(GLOBAL)

if(NOT DEFINED DWG_BUILD_SHARED)
    option(DWG_BUILD_SHARED "建 SHARED 库（/MD + 共享 MFC + _AFXDLL）" ON)
endif()
if(NOT DEFINED DWG_STATIC_MFC)
    option(DWG_STATIC_MFC "静态 MFC（/MT 档必须为 ON）" OFF)
endif()
if(NOT DEFINED DWG_ENABLE_PCH)
    option(DWG_ENABLE_PCH "对 dwg_core 启用 std-only 预编译头" ON)
endif()
if(NOT DEFINED DWG_BUILD_TESTS)
    option(DWG_BUILD_TESTS "构建 tests/（存在时）" ON)
endif()
if(NOT DEFINED DWG_ENABLE_ASAN)
    option(DWG_ENABLE_ASAN "地址 sanitizer 档（给 MFC 宿主壳加 /fsanitize=address，不再改 MFC 链接）" OFF)
endif()

# 全局编译选项与 CRT/MFC 组合矩阵。必须在任何 add_library/add_executable 之前调用。
function(dwg_apply_global_options)
    if(NOT MSVC)
        message(FATAL_ERROR "DwgParser2 当前只支持 MSVC（Windows + Visual Studio 工具链）。")
    endif()

    add_compile_options(/utf-8 /permissive- /EHsc /Zc:__cplusplus)
    # MFC 宿主壳在 Mfc/CMakeLists.txt 单独降到 /W3；全局 /W4 只注入其他目标，
    # 避免 cl 同时收到 /W4 与 /W3 触发命令行 D9025。
    add_compile_options("$<$<NOT:$<STREQUAL:$<TARGET_PROPERTY:NAME>,dwg_cad_mfc>>:/W4>")
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)

    # 中文 Windows 的 cl /showIncludes 前缀修正。CMake 4.3 自动探测会把它
    # 误读成“娉ㄦ剰: 鍖呭惈鏂囦欢:”，ninja 的 msvc deps 永远不匹配。
    set(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "注意: 包含文件:" CACHE STRING "" FORCE)
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "注意: 包含文件:" CACHE STRING "" FORCE)
    # CMakeCXXCompiler.cmake 在首次探测时会写一个同名 normal 变量并遮住 cache，
    # 独立 configure 必须把 normal 变量也钉回正确前缀。
    set(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "注意: 包含文件:" PARENT_SCOPE)
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "注意: 包含文件:" PARENT_SCOPE)

    if(DWG_BUILD_SHARED)
        # 共享档：/MD + 共享 MFC（mfc140u）+ _AFXDLL。四者必须成对，不能只改一半。
        if(DWG_STATIC_MFC)
            message(FATAL_ERROR
                "非法组合：DWG_BUILD_SHARED=ON 要求 DWG_STATIC_MFC=OFF。"
                " 共享 CRT 与静态 MFC 不可混用。")
        endif()
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL" PARENT_SCOPE)
        set(CMAKE_MFC_FLAG 1 PARENT_SCOPE)
        # dwg_tests_mfc 是“不链 MFC 的纯逻辑”目标，tests/CMakeLists.txt 已对它
        # 显式 /U_AFXDLL；全局若仍注入 _AFXDLL，cl 会报命令行 D9025（/D 被 /U 重写）。
        # 这里只对非 dwg_tests_mfc 目标注入，宿主壳另有 target 级 _AFXDLL 兜底。
        add_compile_definitions("$<$<NOT:$<STREQUAL:$<TARGET_PROPERTY:NAME>,dwg_tests_mfc>>:_AFXDLL>")
        message(STATUS "DWG build mode: SHARED (/MD, shared MFC, _AFXDLL)")
    else()
        # 静态档：/MT + 静态 MFC（uafxcw + mfcs140u）。
        if(NOT DWG_STATIC_MFC)
            message(FATAL_ERROR
                "非法组合：DWG_BUILD_SHARED=OFF 要求 DWG_STATIC_MFC=ON。"
                " 静态 CRT 必须配静态 MFC。")
        endif()
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" PARENT_SCOPE)
        set(CMAKE_MFC_FLAG 2 PARENT_SCOPE)
        message(STATUS "DWG build mode: STATIC (/MT, static MFC)")
    endif()
endfunction()

# 库类型切换：构建期只需在顶层改一个开关；SHARED 档并行车道只重链 1 个 DLL + 薄 exe，
# 显著降低无效重链；全量测试通过后可回切 STATIC。
function(dwg_add_library name)
    if(DWG_BUILD_SHARED)
        add_library(${name} SHARED ${ARGN})
        set_target_properties(${name} PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
        # L206：共享库链接后统一落 DWG_DEPLOY_DIR（DLL + PDB）；静态档不部署。
        if(COMMAND dwg_deploy_artifact)
            dwg_deploy_artifact(${name})
        endif()
    else()
        add_library(${name} STATIC ${ARGN})
    endif()
endfunction()

# 从 DWG_MFC_ROOT 或 DWG_VS_ROOT 探测可用的 atlmfc。支持 14.16 工具集布局：
#   <vs>/VC/Tools/MSVC/<ver>/atlmfc/{include,lib/x64}
# 返回变量：DWG_MFC_ROOT（若找到）；DWG_MFC_SHARED_OK / DWG_MFC_STATIC_OK。
function(dwg_find_mfc_root out_var)
    set(_candidates "")
    if(DEFINED ENV{DWG_MFC_ROOT} AND NOT "$ENV{DWG_MFC_ROOT}" STREQUAL "")
        list(APPEND _candidates "$ENV{DWG_MFC_ROOT}")
    endif()

    set(_vs_roots "")
    if(DEFINED ENV{DWG_VS_ROOT} AND NOT "$ENV{DWG_VS_ROOT}" STREQUAL "")
        list(APPEND _vs_roots "$ENV{DWG_VS_ROOT}")
    endif()
    if(DEFINED ENV{ProgramFiles})
        list(APPEND _vs_roots "$ENV{ProgramFiles}/Microsoft Visual Studio")
    endif()
    list(APPEND _vs_roots "D:/vs2026")

    foreach(_vs IN LISTS _vs_roots)
        if(EXISTS "${_vs}/VC/Tools/MSVC")
            file(GLOB _vers LIST_DIRECTORIES true "${_vs}/VC/Tools/MSVC/*")
            list(SORT _vers COMPARE NATURAL ORDER DESCENDING)
            foreach(_ver IN LISTS _vers)
                if(EXISTS "${_ver}/atlmfc/include/afxwin.h")
                    list(APPEND _candidates "${_ver}/atlmfc")
                endif()
            endforeach()
        endif()
    endforeach()

    set(_found "")
    set(_shared_ok FALSE)
    set(_static_ok FALSE)
    foreach(_mfc IN LISTS _candidates)
        if(EXISTS "${_mfc}/include/afxwin.h")
            set(_found "${_mfc}")
            if(EXISTS "${_mfc}/lib/x64/mfc140u.lib" AND EXISTS "${_mfc}/lib/x64/mfcs140u.lib")
                set(_shared_ok TRUE)
            endif()
            if(EXISTS "${_mfc}/lib/x64/uafxcw.lib" AND EXISTS "${_mfc}/lib/x64/mfcs140u.lib")
                set(_static_ok TRUE)
            endif()
            break()
        endif()
    endforeach()

    set(${out_var} "${_found}" PARENT_SCOPE)
    set(DWG_MFC_SHARED_OK "${_shared_ok}" PARENT_SCOPE)
    set(DWG_MFC_STATIC_OK "${_static_ok}" PARENT_SCOPE)
endfunction()

# 子项目独立 configure 的上游定位。只在 CMAKE_SOURCE_DIR==CMAKE_CURRENT_SOURCE_DIR
# 时调用；顶层构建由顶层 CMakeLists 统一 add_subdirectory。
function(dwg_standalone_add_upstream module)
    set(_need "")
    if(NOT module STREQUAL "Core")
        list(APPEND _need Core)
    endif()
    if(module STREQUAL "Api" OR module STREQUAL "Cli" OR module STREQUAL "UOCli" OR module STREQUAL "Mfc")
        list(APPEND _need Rendering)
    endif()
    if(module STREQUAL "Cli" OR module STREQUAL "UOCli" OR module STREQUAL "Mfc")
        list(APPEND _need Api)
    endif()
    if(module STREQUAL "UOCli")
        list(APPEND _need Cli)
    endif()

    foreach(_dep IN LISTS _need)
        if(NOT TARGET dwg_${_dep})
            if(_dep STREQUAL "Core")
                set(DWG_CORE_DIR "${CMAKE_CURRENT_LIST_DIR}/../Core" CACHE PATH "dwg_core 源码目录")
                add_subdirectory("${DWG_CORE_DIR}" "${CMAKE_BINARY_DIR}/deps/dwg_core")
            elseif(_dep STREQUAL "Rendering")
                set(DWG_RENDERING_DIR "${CMAKE_CURRENT_LIST_DIR}/../Rendering" CACHE PATH "dwg_rendering 源码目录")
                add_subdirectory("${DWG_RENDERING_DIR}" "${CMAKE_BINARY_DIR}/deps/dwg_rendering")
            elseif(_dep STREQUAL "Api")
                set(DWG_API_DIR "${CMAKE_CURRENT_LIST_DIR}/../Api" CACHE PATH "dwg_api 源码目录")
                add_subdirectory("${DWG_API_DIR}" "${CMAKE_BINARY_DIR}/deps/dwg_api")
            elseif(_dep STREQUAL "Cli")
                set(DWG_CLI_DIR "${CMAKE_CURRENT_LIST_DIR}/../Cli" CACHE PATH "dwg_cli_core 源码目录")
                add_subdirectory("${DWG_CLI_DIR}" "${CMAKE_BINARY_DIR}/deps/dwg_cli")
            endif()
        endif()
    endforeach()
endfunction()

# 部署伪目标占位（原 DwgDeploy.cmake 提供）。顶层构建若未定义 DWG_DEPLOY_DIR，则空操作。
function(dwg_deploy_artifact target)
endfunction()
