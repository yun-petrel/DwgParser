# dwg::core — 容器、对象流与实体模型。只依赖标准库（对应 C# DwgParser.Core）。
cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(dwg_core LANGUAGES CXX)
endif()
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../cmake")
include(DwgHelpers)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    dwg_apply_global_options()
    message(STATUS "dwg_core: standalone configure")
endif()
dwg_add_library(dwg_core)

# 源文件按职责分组；新增文件时只往对应组里加，保持列表可读。
target_sources(dwg_core PRIVATE
    # 基础
    src/version.cpp
    src/diagnostics.cpp
    # IO：字节流 / 位流
    src/io/byte_reader.cpp
    src/io/bit_reader.cpp
    src/io/bit_writer.cpp
    # 字符编码：GBK 真译（表由 tools/gen_gbk_table.py 生成），宽字符与 UTF-8 互转
    src/compat/gbk.cpp
    src/compat/gbk_reverse.cpp
    src/compat/utf8.cpp
    # 字符串挖掘与内容提取（t0249，--strings/--classes/--preview 的核心面）
    src/strings/string_extractor.cpp
    src/strings/content_extract.cpp
    # 编辑面（M5）：可撤销会话 + 命名组
    src/edit/edit_session.cpp
    src/edit/group.cpp
    # 校验与压缩
    src/compression/crc.cpp
    src/compression/r2004_checksum.cpp
    src/compression/rs_decoder.cpp
    src/compression/rs_encoder.cpp
    src/compression/chunk_locator.cpp
    src/compression/literal_scanner.cpp
    # 几何与实体模型
    src/model/geometry.cpp
    src/model/entity.cpp
    src/model/entities/line.cpp
    src/model/entities/circle.cpp
    src/model/entities/shape.cpp
    src/model/entities/arc.cpp
    src/model/entities/point.cpp
    src/model/entities/text.cpp
    src/model/entities/mtext.cpp
    src/model/entities/lw_polyline.cpp
    src/model/entities/polyline_2d.cpp
    src/model/entities/polyline_3d.cpp
    src/model/entities/insert.cpp
    src/model/entities/ellipse.cpp
    src/model/entities/spline.cpp
    src/model/entities/solid.cpp
    src/model/entities/face_3d.cpp
    src/model/entities/infinite_line.cpp
    src/model/entities/leader.cpp
    src/model/entities/viewport.cpp
    src/model/entities/dimension.cpp
    src/model/entities/tolerance.cpp
    src/model/entities/hatch.cpp
    src/model/entities/hatch_geometry.cpp
    src/model/entities/mleader.cpp
    src/model/entities/table.cpp
    src/model/table_companion_binder.cpp
    src/model/entities/block_markers.cpp
    src/model/entities/modeler_geometry_entity.cpp
    src/model/entities/region.cpp
    src/model/entities/solid3d.cpp
    src/model/entities/body.cpp
    src/model/entities/mline.cpp
    src/model/entities/wipeout.cpp
    # 容器
    src/format/file_header.cpp
    src/format/header_vars.cpp
    src/format/section.cpp
    src/format/container_r2000.cpp
    src/format/r2000_writer.cpp
    src/format/r2000_second_header.cpp   # 文件尾二级头读/写对称件（t0346 · M3a）
    src/format/r2000_stream_rebuild.cpp
    src/format/r2000_container_assembler.cpp   # R2000 容器组装（t0747，M3-B）
    src/format/r2004_writer.cpp
    src/format/cross_version_convert.cpp  # 跨档整文件转换（t0402 · M3c）
    src/format/r2004_writer_build.cpp
    src/format/r2010plus_writer_base.cpp   # R2010+ 写侧基类：公共三方法 + 版本钉（L1356）
    src/format/r2004_target_header.cpp   # R2004 目标补件：合成头/信息节/NOD 句柄（T0811）
    src/compression/rs_interleave.cpp
    src/compression/lz77_ac21.cpp
    src/compression/lz77_ac21_compress.cpp
    src/compression/rs_encoder_ac21.cpp
    src/compression/crc64_ac21.cpp
    src/compression/crc_random_encoder.cpp
    src/format/container_r2007.cpp
    src/format/r2007_writer.cpp
    src/format/r2007_writer_build.cpp
    src/format/r2007_page_build.cpp
    src/format/r2007_template.cpp   # AC1021 目标目录属性模板（t0919）
    src/format/r2007_target.cpp     # AC1021 目标容器腿：AcDs 剔除/ObjFreeSpace 降级（t0919）
    src/format/container_r2004.cpp
    src/format/summary_info.cpp   # AcDb:SummaryInfo 节体跨档串编码（t0966）
    src/format/info_sections.cpp   # AppInfo/AuxHeader 体随档重发（t0982）
    src/format/version_conversion.cpp
    src/format/version_conversion_sections.cpp   # 目标档整节形制补丁（t0951 拆件，守 800 行闸）
    src/format/frame_head_family_bridge.cpp   # 帧头族桥接（t1026）
    src/format/frame_head_family_bridge_up.cpp # 升档帧头族桥接（t1201/L93 刀C；与 L86 降档桥接隔离）
    src/format/version_conversion_objects.cpp
    src/format/version_conversion_stream_helpers.cpp  # 帧头类型码/LTYPE 序/实体链戳记（t1071 拆件）
    src/format/version_conversion_classes.cpp         # Classes 节跨档重编码（t1071 拆件）
    src/format/version_conversion_prune.cpp           # R2013+ 对象裁剪：VISUALSTYLE 的 XAI 字典对 + APPID（t0567）
    src/format/version_conversion_ac1021_proxy.cpp    # AC1021 目标 551→498/552→499 代理化 + t1077 实验轴（t1103 拆件，守 800 行闸）
    src/format/version_conversion_frame_account.cpp   # 帧账收尾：守恒校验 + 跨帧头族落账（t0592 拆件）
    src/format/version_conversion_cross_family_refusal.cpp  # 跨族原样搬用具名拒消息：逐帧句柄+方向（t0652 拆件，守 800 行闸）
    src/format/r2000_vx.cpp          # AC1015 目标 VX 控制表/记录合成（t1032）
    src/format/system_probe.cpp
    src/format/class_table.cpp
    src/format/acds_data_tree.cpp
    src/format/acis_sab.cpp
    src/format/sat_text_geometry.cpp
    # 对象流与工厂
    src/objects/object_frame.cpp
    src/objects/object_scanner.cpp
    src/objects/eed_audit.cpp
    src/objects/entity_factory.cpp
    src/objects/register_entities.cpp
    src/objects/object_walker.cpp
    src/objects/object_rescan.cpp
    src/objects/mleader_context_linkage.cpp
    src/objects/mleader_context_carry.cpp
    src/objects/object_stream_writer.cpp
    src/objects/object_stream_emitter.cpp   # 对象流组装 + handle→偏移（t0747，M3-B）
    src/objects/object_frame_rekey.cpp
    src/objects/frame_body_splice.cpp
    src/objects/r2010_bit_insert.cpp           # R2010+ 帧位插入（t0581：射程外 carry 补 has_ds_data）
    src/objects/entity_common_section.cpp
    src/objects/minimal_proxy_frame.cpp     # 最小代理帧 498/499（t1077）
    src/objects/proxy_graphics_transcode.cpp # 代理图形按目标档重编码（t1193/ISSUE-0198）
    src/objects/handle_stream.cpp          # 实体公共句柄流读/写对称件（t0340 · M2）
    src/objects/handle_stream_writer.cpp   # M2 通用句柄流写出器（t0741，旧测试仍在册）
    src/objects/entity_frame_reencoder.cpp
src/objects/entity_frame_reencoder_entry.cpp        # 公开入口（t0456 拆件：回行数预算）
    src/objects/entity_frame_reencoder_geometry.cpp  # 几何区分派（order-013a 拆分：零行为）
    src/objects/entity_frame_reencoder_tail.cpp      # 尾部/句柄流装配（order-013a 拆分：零行为）
    src/objects/entity_frame_reencoder_block.cpp   # BLOCK/ENDBLK 帧体 codec（t0808）
    src/objects/entity_frame_reencoder_growth.cpp  # 句柄流槽位谱增量的帧长重写（t0808）
src/objects/object_head_writer.cpp          # 对象公共头读/写对称件（t0781 · BUG-C）
    src/objects/object_head_eed_down.cpp       # EED 跨 R_2007 界降码（TU→码页 TV，全族单一实现；t0981）
    src/objects/object_head_eed_up.cpp         # EED 跨 R_2007 界升档（码页 TV→TU，全族单一实现；t0992）
src/objects/named_object_reencoder.cpp      # 非实体对象帧跨档转码器（t0781 · BUG-C）
    src/objects/string_region_writer.cpp        # R2007+ 帧尾集中串区写侧公共件（串区三段重算 + 位移回填；t0864 · S1）
    src/objects/named_object_reencoder_shared.cpp        # 帧信封/装壳/句柄流公共段（t0797 拆分）
    src/objects/named_object_reencoder_cmc.cpp           # 对象侧 CMC 基件（t0797 拆分）
    src/objects/named_object_reencoder_control.cpp       # 符号表九控制 + VX_CONTROL（t0797 拆分）
    src/objects/named_object_reencoder_scale_material.cpp # SCALE(506) + MATERIAL(508)（t0797 拆分）
    src/objects/named_object_reencoder_mleaderstyle.cpp  # MLEADERSTYLE(507)（t0797 拆分）
    src/objects/named_object_reencoder_visualstyle.cpp   # VISUALSTYLE(509)
    src/objects/named_object_reencoder_visualstyle_r2007.cpp # VISUALSTYLE(509) R2007+ 串区写侧（t0869 · 509 PartA）
    src/objects/named_object_reencoder_field.cpp         # FIELD(568) pre-R2007 xdic 位/槽重发
    src/objects/named_object_reencoder_dictionary.cpp    # DICTIONARY 家族 + PLACEHOLDER（t0797 拆分）
    src/objects/named_object_reencoder_xrecord.cpp       # XRECORD(0x4F)（t0799 BUG-C 第四刀；t0917 逐枚 resbuf 重编）
    src/objects/named_object_reencoder_sortents.cpp      # SORTENTSTABLE(517)（t0861）
    src/objects/named_object_reencoder_dimassoc.cpp      # DIMASSOC(518)（t0861 续）
    src/objects/named_object_reencoder_layer_ltype.cpp   # LAYER(0x33)+LTYPE(0x39)（t0800 第五刀 G1）
    src/objects/named_object_reencoder_appid.cpp          # APPID(0x43)（t0801 收口）
    src/objects/named_object_reencoder_style.cpp          # STYLE(0x35)（t0802 续）
    src/objects/named_object_reencoder_dimstyle.cpp       # DIMSTYLE(0x45)（t0802 续）
    src/objects/named_object_reencoder_mlinestyle.cpp     # MLINESTYLE(0x49)（t0808）
    src/objects/named_object_reencoder_block_vport.cpp   # BLOCK_HEADER(0x31)+VPORT(0x41)（t0800 第五刀 G2）
    src/objects/named_object_reencoder_vport_r2007.cpp   # VPORT(0x41) 跨 R2007 界串区/灯光块（t0877）
    src/objects/named_object_reencoder_material_r2007.cpp # MATERIAL(508) 跨 R2007 界串区/尾增量（t0880）
    src/objects/named_object_reencoder_render_settings.cpp # RAPIDRT/MENTALRAY 跨 R2007 界串区（t1079）
    src/objects/named_object_reencoder_image_def_r2007.cpp # IMAGEDEF(543) 跨 R2007 界串区（t1079）
    src/objects/named_object_reencoder_image_def_pre2007.cpp # IMAGEDEF(543) R2010+→pre-R2007 写器（t1144）
    src/objects/named_object_reencoder_mleaderstyle_r2007.cpp # MLEADERSTYLE(507) 跨 R2007 界串页脚/增量（t0881）
    src/objects/named_object_reencoder_sectionviewstyle_r2007.cpp # SECTIONVIEWSTYLE(510) 跨 R2007 界四枚串入池（t0885）
    src/objects/named_object_reencoder_cellstylemap_r2007.cpp # CELLSTYLEMAP(512) 跨 R2007 界逐格两串入池（t0895）
    src/objects/named_object_reencoder_layout.cpp        # LAYOUT(0x52)（t0800 第五刀 G3）
    src/objects/named_object_reencoder_viewstyle_cell.cpp # 510/511/512 + TABLESTYLE(504)（t0800 第五刀 G4）
    src/objects/named_object_reencoder_tablestyle_r2007.cpp # TABLESTYLE(504) 跨 R2007 界升档（t0888）
    src/objects/named_object_reencoder_tablestyle_down.cpp # TABLESTYLE(504) R2010+ 源降档（t0899）
    src/objects/entity_frame_reencoder_cross.cpp  # 跨档帧编排实现（t0352 · M3b）
    src/objects/entity_frame_version_reencoder.cpp  # 跨档实体帧编排（t0352 · M3b）
    src/objects/entity_layer_edit.cpp
    src/objects/entity_attr_edit.cpp     # Wave E2 L1221：实体属性/样式槽 + LAYER 记录字段帧级补丁
    src/objects/dimstyle_scale_frame.cpp
    src/objects/object_stream_edit.cpp
    src/objects/object_stream_frame_patch.cpp   # R2004+ 有界整帧补丁入口（t0903）
    src/objects/block_header_owned_repair.cpp   # BLOCK_HEADER(0x31) owned 去重（t0903）
    src/objects/edit_ops.cpp
    src/objects/edit_op_names.cpp
    src/objects/nurbs_sampler.cpp
    src/objects/edit_ops_block_def.cpp
    src/objects/block_header_attach.cpp
    src/objects/block_header_chain.cpp
    src/objects/dim_block_codec.cpp
    src/objects/line_geometry_codec.cpp
    src/objects/circle_geometry_codec.cpp
    src/objects/hatch_geometry_codec.cpp
    src/objects/point_geometry_codec.cpp
    src/objects/ellipse_geometry_codec.cpp
    src/objects/lw_polyline_geometry_codec.cpp
    src/objects/polyline2d_geometry_codec.cpp
    src/objects/polyline2d_frame_ops.cpp
    src/objects/text_geometry_codec.cpp
    src/objects/mtext_geometry_codec.cpp
    src/objects/spline_geometry_codec.cpp
    src/objects/spline_hatch_synth.cpp
    src/objects/solid_geometry_codec.cpp
    src/objects/insert_geometry_codec.cpp
    src/objects/face3d_geometry_codec.cpp
    src/objects/modeler_geometry_codec.cpp
    src/objects/sat_v1_from_sab.cpp
    src/objects/sat_v1_writer.cpp
    src/objects/leader_geometry_codec.cpp
    src/objects/tolerance_geometry_codec.cpp
    src/objects/viewport_geometry_codec.cpp
    src/objects/dimension_geometry_codec.cpp
    src/objects/mline_geometry_codec.cpp
    src/objects/mleader_geometry_codec.cpp
    src/objects/table_geometry_codec.cpp
    src/objects/table_geometry_codec_thin.cpp
    src/objects/table_geometry_codec_thick.cpp
    src/objects/table_geometry_codec_project.cpp
    src/objects/table_geometry_codec_down.cpp   # TABLE 厚→薄降版生成器（t0935）
    src/objects/table_geometry_codec_up.cpp     # TABLE 薄→厚升档生成器（t1201/L93 刀C）
    src/objects/table_companion_codec.cpp
    src/objects/table_decor_flatten.cpp
    src/objects/table_row_shrink.cpp       # TABLE 行数手术位刀（t0345：只缩不涨）
    src/objects/table_row_grow.cpp         # TABLE 加空行位刀（t0360：任意行号插入，规范空格位串）
    src/objects/table_column_grow.cpp      # TABLE 加空列位刀（t0375：逐行按位插入 + 水平锚格扩跨度）
    src/objects/layout_ops.cpp            # 布局族帧级刀（t0327：fitView/renameLayout）
    src/objects/symbol_record_rename.cpp   # Wave E4 L1302：符号表记录改名的 TV/TU 帧刀
    src/objects/layout_frame_codec.cpp     # 布局族增删帧装配 + 块控条目向量刀（t0341）
    src/objects/layer_add_frame.cpp        # Wave E5 L1310：LAYER 合成帧 + LAYER_CONTROL 条目刀
    src/objects/entity_frame_reencoder_companion.cpp
    src/objects/xrecord_frame_codec.cpp    # XRECORD 帧级读改写（t0627：§2565 出处标记承载件）
    src/objects/xdic_slot_inject.cpp       # 帧面 xdic 槽注入（t0689：C# AddXdicSlot 同构；拆除闭包红证前置）
    src/objects/wipeout_geometry_codec.cpp
    src/objects/tv_codepage.cpp
    src/objects/handle_map.cpp
    src/objects/handle_stream_transcode.cpp
    src/objects/reader/entity_reader.cpp
    src/objects/reader/entity_reader_names.cpp  # 非实体判别/类名识别（t0209 压行拆出）
    src/objects/reader/entity_reader_companion_dispatch.cpp
    src/objects/reader/entity_reader_field.cpp  # FIELD(568) capture-only 走查（t0693 · P3-3 第一批）
    src/objects/reader/entity_reader_dimassoc.cpp
    src/objects/reader/entity_reader_text.cpp
    src/objects/reader/entity_reader_shape.cpp
    src/objects/reader/entity_reader_polyline.cpp
    src/objects/reader/entity_reader_insert.cpp
    src/objects/reader/entity_reader_curves.cpp
    src/objects/reader/entity_reader_faces.cpp
    src/objects/reader/entity_reader_infinite.cpp
    src/objects/reader/entity_reader_annot.cpp
    src/objects/reader/entity_reader_markers.cpp
    src/objects/reader/entity_reader_dimension.cpp
    src/objects/reader/entity_reader_tolerance.cpp
    src/objects/reader/entity_reader_hatch.cpp
    src/objects/reader/entity_reader_mline.cpp
    src/objects/reader/entity_reader_wipeout.cpp
    src/objects/reader/entity_reader_mleader.cpp
    src/objects/reader/entity_reader_mleader_context.cpp  # t0017：567 MLEADER 外置上下文数据捕获读侧（用户裁定路线 a）
    src/objects/reader/entity_reader_acis.cpp
    src/objects/reader/entity_reader_table.cpp
    src/objects/reader/entity_reader_table_companion.cpp
    src/objects/reader/entity_reader_named_objects.cpp
    src/objects/reader/entity_reader_symbol_tables.cpp
    src/objects/reader/entity_reader_mlinestyle_record.cpp
    src/objects/reader/entity_reader_layout_vport.cpp
    src/objects/reader/entity_reader_object_records2.cpp
    src/objects/reader/entity_reader_object_records3.cpp
    src/objects/reader/entity_reader_style_records.cpp
    src/objects/reader/entity_reader_view_styles.cpp
    src/objects/reader/arc_aligned_text_capture.cpp
    # 门面
    src/document.cpp
)

# 头文件既给本工程用也给下游用；下游只经此路径拿到 Core 的公开面。
target_include_directories(dwg_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_compile_features(dwg_core PUBLIC cxx_std_20)

