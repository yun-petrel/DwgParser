# dwg::rendering —— 绘制设备抽象与输出后端（对应 C# DwgParser.Rendering）。
#
# 依赖方向硬约束：只允许 link dwg_core（上游），不得反向。
# C# 侧的 System.Drawing.Common / SixLabors.Fonts 不进本工程 ——
# 渲染后端必须自持（SVG 先落地；位图侧自带光栅化，见 PORTING-PLAN §M4）。
cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(dwg_rendering LANGUAGES CXX)
endif()
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../cmake")
include(DwgHelpers)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    dwg_apply_global_options()
    dwg_standalone_add_upstream(Rendering)
    message(STATUS "dwg_rendering: standalone configure")
endif()
dwg_add_library(dwg_rendering)

# ---- 内置 SHX 字体嵌入（t0051，对应 C# 的 fonts/*.shx 嵌入资源）----
# 构建期把 fonts/*.shx 逐枚转成 C 数组源文件（零第三方依赖，不用资源系统）。
# 新增字体：把 .shx 拷进 fonts/ 即可，这里自动收编。
#
# 关键：生成内容未变时绝不重写文件。否则每次 configure 都会刷新 103 个生成 TU
# 的 mtime，ninja 判定全量重编，直接毁掉增量构建。
function(dwg_write_if_changed path content)
    if(EXISTS "${path}")
        file(READ "${path}" _old)
        if(_old STREQUAL content)
            return()
        endif()
    endif()
    file(WRITE "${path}" "${content}")
endfunction()

set(SHX_FONT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/fonts")
set(SHX_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/shx_fonts")
set(SHX_MANIFEST "${CMAKE_CURRENT_BINARY_DIR}/shx_fonts.manifest.txt")
file(MAKE_DIRECTORY "${SHX_GEN_DIR}")
file(GLOB SHX_FONT_FILES "${SHX_FONT_DIR}/*.shx")
# 按文件名排序：指纹与生成清单都必须稳定，不得随文件系统枚举次序漂移。
list(SORT SHX_FONT_FILES)
list(LENGTH SHX_FONT_FILES SHX_FONT_COUNT)
message(STATUS "DWG_SHX_TIMING_BEGIN")
string(TIMESTAMP SHX_T0 "%s")

# ---- 字体面指纹（GJ-11）----
# 逐枚取「文件名 + 字节数 + sha256」，拼成一张表再整体取 sha256。
# 只读元数据与内容哈希，不做 HEX 展开、不比较 65 MB 文本，故为毫秒级；
# 指纹未变 ⇒ 完全跳过逐文件 file(READ HEX) 与 dwg_write_if_changed()。
set(SHX_FP_ROWS "")
set(SHX_NAMES "")
set(SHX_SYMS "")
set(SHX_GEN_SOURCES "")
foreach(shx ${SHX_FONT_FILES})
    get_filename_component(fname "${shx}" NAME)
    string(MAKE_C_IDENTIFIER "${fname}" sym)
    file(SIZE "${shx}" fsize)
    file(SHA256 "${shx}" fhash)
    string(APPEND SHX_FP_ROWS "${fname}\t${fsize}\t${fhash}\n")
    list(APPEND SHX_NAMES "${fname}")
    list(APPEND SHX_SYMS "${sym}")
    list(APPEND SHX_GEN_SOURCES "${SHX_GEN_DIR}/shx_${sym}.cpp")
endforeach()
string(SHA256 SHX_FINGERPRINT "${SHX_FP_ROWS}")
set(decls "${SHX_GEN_DIR}/shx_fonts_decls.h")
set(registry "${SHX_GEN_DIR}/shx_fonts_registry.cpp")
list(APPEND SHX_GEN_SOURCES "${registry}")

# ---- 假绿闸门（GJ-11 关键正确性）----
# 三者同时成立才允许跳过：
#   1) 清单文件存在；
#   2) 清单里的指纹与当前字体面指纹逐字一致；
#   3) 生成的 registry（shx_fonts_registry.cpp）存在。
# 再逐个校验全部生成 TU（101 个 .cpp + 声明头）：用户删掉 build 目录里的任意生成文件
# 而清单还在时，一律判不可跳过并全量重生成 —— 否则就是「跳过但文件不存在」的假绿。
set(SHX_SKIP FALSE)
if(EXISTS "${SHX_MANIFEST}" AND EXISTS "${registry}" AND EXISTS "${decls}")
    file(READ "${SHX_MANIFEST}" SHX_MANIFEST_TEXT)
    if(SHX_MANIFEST_TEXT MATCHES "fingerprint: ([0-9a-f]+)")
        if(CMAKE_MATCH_1 STREQUAL SHX_FINGERPRINT)
            set(SHX_SKIP TRUE)
        endif()
    endif()
endif()
if(SHX_SKIP)
    foreach(gen ${SHX_GEN_SOURCES})
        if(NOT EXISTS "${gen}")
            message(STATUS "dwg_rendering: SHX generated file missing: ${gen}")
            set(SHX_SKIP FALSE)
        endif()
    endforeach()
endif()

if(SHX_SKIP)
    message(STATUS "dwg_rendering: SHX fingerprints unchanged, skip (${SHX_FONT_COUNT} fonts)")
else()
    set(SHX_FONT_DEFS "")
    list(LENGTH SHX_NAMES SHX_NAME_COUNT)
    math(EXPR SHX_LAST "${SHX_NAME_COUNT} - 1")
    foreach(i RANGE ${SHX_LAST})
        list(GET SHX_FONT_FILES ${i} shx)
        list(GET SHX_NAMES ${i} fname)
        list(GET SHX_SYMS ${i} sym)
        file(READ "${shx}" hex HEX)
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," byte_list "${hex}")
        set(gen "${SHX_GEN_DIR}/shx_${sym}.cpp")
        dwg_write_if_changed("${gen}"
"// 由 Rendering/CMakeLists.txt 生成（内嵌 ${fname}），勿手改。
#include <cstddef>
#include <cstdint>
namespace dwg::rendering {
extern const std::uint8_t kShx_${sym}[];
extern const std::size_t kShx_${sym}_size;
const std::uint8_t kShx_${sym}[] = {${byte_list}};
const std::size_t kShx_${sym}_size = sizeof(kShx_${sym});
}
")
        string(APPEND SHX_FONT_DEFS "    {\"${fname}\", dwg::rendering::kShx_${sym}, dwg::rendering::kShx_${sym}_size},\n")
    endforeach()
    set(SHX_DECLS "")
    foreach(i RANGE ${SHX_LAST})
        list(GET SHX_SYMS ${i} sym)
        string(APPEND SHX_DECLS "extern const std::uint8_t kShx_${sym}[];
extern const std::size_t kShx_${sym}_size;
")
    endforeach()
    dwg_write_if_changed("${decls}" "// generated: extern decls for embedded SHX fonts
#pragma once
#include <cstddef>
#include <cstdint>
namespace dwg::rendering {
${SHX_DECLS}}
")
    dwg_write_if_changed("${registry}" "// 由 Rendering/CMakeLists.txt 生成（内置 SHX 字体注册表），勿手改。
#include <cstddef>
#include <cstdint>
#include \"shx_font_data.hpp\"
#include \"shx_fonts_decls.h\"
namespace dwg::rendering {
const ShxFontData kBuiltinShxFonts[] = {
${SHX_FONT_DEFS}};
const std::size_t kBuiltinShxFontCount = sizeof(kBuiltinShxFonts) / sizeof(kBuiltinShxFonts[0]);
}
")
    # 全量生成完毕才写清单：指纹行供下次比对，逐文件行供人读与排障。
    dwg_write_if_changed("${SHX_MANIFEST}"
"# 由 Rendering/CMakeLists.txt 生成（内置 SHX 字体面清单 GJ-11），勿手改。
# fingerprint: ${SHX_FINGERPRINT}
# count: ${SHX_FONT_COUNT}
# columns: name<TAB>size<TAB>sha256
${SHX_FP_ROWS}")
endif()

string(TIMESTAMP SHX_T1 "%s")
math(EXPR SHX_ELAPSED_S "${SHX_T1} - ${SHX_T0}")
file(WRITE "${CMAKE_BINARY_DIR}/dwg_shx_timing.txt" "${SHX_T0} ${SHX_T1} ${SHX_ELAPSED_S}\n")
message(STATUS "DWG_SHX_TIMING_END")
if(SHX_SKIP)
    message(STATUS "dwg_rendering: SHX fonts=${SHX_FONT_COUNT}, manifest hit, configure conversion=${SHX_ELAPSED_S}s (skipped)")
else()
    message(STATUS "dwg_rendering: SHX fonts=${SHX_FONT_COUNT}, configure conversion=${SHX_ELAPSED_S}s")
endif()
target_sources(dwg_rendering PRIVATE
    src/draw_device.cpp
    src/viewport.cpp
    src/lineweight.cpp
    src/dash_sampler.cpp
    src/device_factory.cpp
    src/svg_device.cpp
    src/raster_device.cpp
    src/pixel_buffer.cpp
    src/png_encoder.cpp
    src/pdf_device.cpp
    src/aci_palette.cpp
    src/text_backend.cpp
    src/ttf_font.cpp
    src/mtext_parser.cpp
    src/mtext_layout.cpp
    src/mtext_wrap.cpp
    src/text_layout.cpp
    src/text_engine.cpp
    src/text_ink_box.cpp
    src/shx_font.cpp
    src/extension_fonts.cpp
    src/style_shx_fonts.cpp
    src/style_ttf_fonts.cpp
    src/shx_text_shapes.cpp
    src/shx_shape.cpp
    src/text_advance.cpp
    ${SHX_GEN_SOURCES}
)
target_include_directories(dwg_rendering PRIVATE "${SHX_GEN_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/src")

# SHX 生成 TU（101 枚字体 C 数组）在 /W4 下会触发 C1128（段数超限），必须 /bigobj。
# 该选项加在生成源所在 target 上；报告记录为「无条件触发」。
if(MSVC)
    target_compile_options(dwg_rendering PRIVATE /bigobj)
    message(STATUS "dwg_rendering: /bigobj enabled (SHX generated TUs)")
endif()

# PUBLIC：4 枚公开头（draw_device/text_backend/text_ink_box/view_transform）按值使用
# dwg::core::Vec2/Box3（Viewport::world_bounds、PathSeg::point、TextInkBoxWorld 返回值、
# ViewTransform::Apply 返回值），前置声明不敷用；外部消费者只链 dwg_rendering 时必须
# 经此拿到 Core 头路径，故 core 须 PUBLIC 传播。dwg_api 仍 PRIVATE link dwg_rendering，
# 故 Core 不经 api 漏给 Cli（CliOnlyKnowsApiLayer 不变）—— Cli 看见 Core 头的唯一通路
# 是**经显式白名单**：`Cli/CMakeLists.txt` 的 `target_link_libraries(dwg_cli_core
# PRIVATE dwg_core)` 只取头路径、不向下传播，且只许第四类契约面「IO 工具面」的一枚
# `dwg/core/io/atomic_write.hpp`（机检 `python tools/include_gate.py`）。
target_link_libraries(dwg_rendering PUBLIC dwg_core)

target_include_directories(dwg_rendering PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_compile_features(dwg_rendering PUBLIC cxx_std_20)
