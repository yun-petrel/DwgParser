# CopyPdbIfExists.cmake —— 部署 PDB 的可选复制（L214）。
#
# POST_BUILD 以 -DSRC=<pdb> -DDST=<部署目录> -P 本脚本调用：
#   * SRC 为空或文件不存在（Release 无 /DEBUG）⇒ 静默成功，不拖垮链接；
#   * 存在则 copy_if_different，内容未变不反复写盘；
#   * 复制失败（权限/磁盘）仍按构建失败上报，不静默吞错。
if(NOT DEFINED SRC OR SRC STREQUAL "" OR NOT EXISTS "${SRC}")
    return()
endif()
if(NOT DEFINED DST OR DST STREQUAL "")
    message(FATAL_ERROR "CopyPdbIfExists: DST 未定义")
endif()
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SRC}" "${DST}"
    RESULT_VARIABLE _copy_rc)
if(NOT _copy_rc EQUAL 0)
    message(FATAL_ERROR "CopyPdbIfExists: 复制失败 rc=${_copy_rc}: ${SRC} -> ${DST}")
endif()
