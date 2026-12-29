# DwgDeploy.cmake —— 编译产物统一部署目录（L206）。
#
# 目标：所有对外可用的 DLL / EXE / PDB 在链接完成后自动复制到一个固定目录，
# 供上层壳程序或人工验证直接取用；中间产物仍留在 out/build-<lane>/{bin,lib}，
# 不改变现有构建布局与增量语义。
#
# 口径：
#   * 缓存变量 DWG_DEPLOY_DIR 缺省 <仓根>/out/_deploy/DwgParserCli（项目内部，L343 起；
#     2026-12-15 前缺省 D:/Project/DllOutput2/DwgParserCli 已废弃，不再写项目外目录）；
#     可用 -DDWG_DEPLOY_DIR=<目录> 覆盖，或同名环境变量覆盖；
#     显式置空（-DDWG_DEPLOY_DIR= 或环境变量空串）表示关闭部署。
#   * 既有 build-* 的 CMakeCache 里若仍是旧缺省值，configure 时自动迁到新缺省（见下）。
#   * 只复制 TARGET_FILE（SHARED DLL / EXE）与 TARGET_PDB_FILE；静态库不入部署目录。
#   * 每个目标 POST_BUILD 复制，缺目录即建；同内容 copy_if_different 不反复写盘。
include_guard(GLOBAL)

get_filename_component(_dwg_deploy_default
    "${CMAKE_CURRENT_LIST_DIR}/../out/_deploy/DwgParserCli" ABSOLUTE)

if(DEFINED ENV{DWG_DEPLOY_DIR})
    set(_dwg_deploy_dir_env "$ENV{DWG_DEPLOY_DIR}")
    if(NOT _dwg_deploy_dir_env STREQUAL "")
        set(DWG_DEPLOY_DIR "${_dwg_deploy_dir_env}" CACHE PATH
            "编译产物部署目录（空 = 关闭部署）" FORCE)
    else()
        set(DWG_DEPLOY_DIR "" CACHE PATH "编译产物部署目录（空 = 关闭部署）" FORCE)
    endif()
elseif(NOT DEFINED DWG_DEPLOY_DIR)
    set(DWG_DEPLOY_DIR "${_dwg_deploy_default}" CACHE PATH
        "编译产物部署目录（空 = 关闭部署）")
elseif(DWG_DEPLOY_DIR STREQUAL "D:/Project/DllOutput2/DwgParserCli" OR
       DWG_DEPLOY_DIR STREQUAL "D:\\Project\\DllOutput2\\DwgParserCli")
    # L343 迁移：旧缺省曾被写进既有 build-* 的 CMakeCache；按旧缺省缓存的值自动迁到项目内新缺省。
    set(DWG_DEPLOY_DIR "${_dwg_deploy_default}" CACHE PATH
        "编译产物部署目录（空 = 关闭部署）" FORCE)
    message(STATUS "DWG_DEPLOY_DIR: 旧缺省 D:/Project/DllOutput2/DwgParserCli 已迁移到 ${DWG_DEPLOY_DIR}")
endif()

# 给一个已存在的目标挂 POST_BUILD 复制；未启用或目标无输出时静默跳过。
function(dwg_deploy_artifact target)
    if(NOT TARGET ${target})
        return()
    endif()
    if("${DWG_DEPLOY_DIR}" STREQUAL "")
        return()
    endif()
    if(NOT MSVC)
        return()
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${DWG_DEPLOY_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_FILE:${target}>" "${DWG_DEPLOY_DIR}/"
        # Release 档可能不产 PDB；有则复制、没有就跳过，部署不得把链接判失败。
        # L214：cmd /c if exist 的尾随反斜杠会吃掉外层引号（worktree 路径必炸），
        # 改走 CMake 脚本内判存在，既不做 shell 引号拼接，也容缺 PDB。
        COMMAND ${CMAKE_COMMAND}
                "-DSRC=$<TARGET_PDB_FILE:${target}>"
                "-DDST=${DWG_DEPLOY_DIR}"
                -P "${CMAKE_SOURCE_DIR}/cmake/CopyPdbIfExists.cmake"
        COMMENT "部署 ${target} -> ${DWG_DEPLOY_DIR}")
endfunction()
