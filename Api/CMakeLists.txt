# dwg::api —— 对外门面（对应 C# DwgParser.API）。
#
# 依赖方向硬约束：只能 link 上游（core / rendering），不得反向。
# 公开面**不得出现** core/rendering 的类型（与 C# 侧 ApiBoundaryTests 同一条约束）：
# 版本枚举在这里自带一份镜像，几何用本层自己的轻量类型转发。
#
# 这条约束在 C++ 里靠头文件隔离保证：本工程的公开头只 include 标准库与本层头，
# 不 include <dwg/core/...>；实现细节（.cpp）才见上游。
cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(dwg_api LANGUAGES CXX)
endif()
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../cmake")
include(DwgHelpers)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    dwg_apply_global_options()
    dwg_standalone_add_upstream(Api)
    message(STATUS "dwg_api: standalone configure")
endif()
dwg_add_library(dwg_api)

target_sources(dwg_api PRIVATE
    src/database.cpp
    src/content_query.cpp
    src/acis_query.cpp
    src/eed_audit_query.cpp
    src/database_projection.cpp
    src/database_projection_families.cpp
    src/dimension_plan.cpp
    src/dim_block_text.cpp   # t1078: dim block-backed display text (shared by render + projection)
    src/editor.cpp
    src/block_expand.cpp
    src/world_frame.cpp      # Wave D4：模型空间世界取景盒（MFC CadDoc::WorldFrame() 口径）
    src/mleader_render.cpp
    src/svg_export.cpp
    src/svg_export_project.cpp
    src/svg_export_viewport.cpp  # 布局页视口穿透/裁剪合成（t0434）
    src/svg_export_raster.cpp
    src/svg_export_io.cpp  # 落盘与诊断文本格式化（t0176 压行拆出）
    src/svg_projection_helpers.cpp
    src/tolerance_render.cpp
    src/svg_type_names.cpp
    src/version.cpp
    src/convert.cpp
    src/write_export.cpp
    src/write_export_edits.cpp
    src/edit_view_apply.cpp
    src/polyline2d_vertex_edits.cpp
    src/edit_ops_apply.cpp
    src/edit_ops_guards.cpp        # 操作单收口面：产物自证 + 重拼/HANDLES（t0370 拆分）
    src/edit_ops_apply_shared.cpp  # 算子层内部共享件实现（t0304 拆分）
    src/edit_ops_block_ref.cpp     # addBlockReference 块头登记面（t0319 拆分）
    src/edit_ops_block_def.cpp     # addBlockDefinition 多帧装配 + 块表登记（t0333 拆分）
    src/edit_ops_block_attrib.cpp  # addBlockReference 带属性链发射（t0355 拆分）
    src/edit_ops_dim_block.cpp     # addDimension §1046 EED / §1059 匿名块（t0336 拆分）
    src/edit_ops_layers.cpp
    src/edit_ops_attrs.cpp        # Wave E2 L1221：实体属性/样式类算子预判（setColor/setLinetype/…）
    src/edit_ops_r2000.cpp
    src/edit_ops_r2000_handles.cpp  # AcDb:Handles 页重排件（t0198 压行拆出）
    src/edit_ops_transplant.cpp
    src/edit_ops_table_clone.cpp    # addTableClone 同图源链 Δ 平移克隆（t0340 拆分）
    src/edit_ops_table_row_shrink.cpp  # setTableRowCount 行数收缩 / removeTableRowsAt 删行预演·自证（t0345/t0357）
    src/edit_ops_table_block_shrink.cpp  # setTableRowCount *T 显示块联动：带内弃/竖线坍缩/块头 owned 摘除（t0454）
    src/edit_ops_table_shrink_r2000.cpp  # setTableRowCount AC1015 专属腿：530 缩形 + *T 块面链形联动（t0465，ISSUE-0041）
    src/edit_ops_table_row_insert.cpp  # addTableEmptyRows 加行预演/自证（t0360 拆分）
    src/edit_ops_table_column_insert.cpp  # addTableEmptyColumns 加列预演/自证（t0375 拆分）
    src/edit_ops_table_mirror.cpp   # setTableCell 显示块镜像同步解析（t0367 拆分）
    src/edit_ops_table_plans.cpp    # 表格刀族预判编排：clone/shrink/remove/insert/col（t0490 拆分）
    src/edit_ops_layout.cpp         # 布局族算子预判/建帧（t0327：fitView/renameLayout）
    src/edit_ops_rename.cpp         # Wave E4 L1302：符号表记录改名算子预判/建帧
    src/layer_add_plan.cpp          # Wave E5 L1310：addLayer 预判/建帧/登记
    src/edit_ops_layout_r2000.cpp   # 布局族 R2000 腿：fitView 同长改写 + 组合腿（t0228 拆出）
    src/owned_repair.cpp            # BLOCK_HEADER(0x31) owned 去重门面（t0903）
)

target_link_libraries(dwg_api PRIVATE dwg_core dwg_rendering)

target_include_directories(dwg_api PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_compile_features(dwg_api PUBLIC cxx_std_20)
