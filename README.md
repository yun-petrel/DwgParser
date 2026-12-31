# DwgParser

> 开源 DWG/DXF 解析与编辑引擎——以本项目为后端，可以打造一个开源版 AutoCAD。
>
> Open-source DWG/DXF parsing and editing engine — use it as the backend to build your own open-source AutoCAD.

[中文](#中文) | [English](#english)

---

## 中文

DwgParser 是一套基于 C++20 的 DWG/DXF 底层格式引擎，覆盖**读取 → 模型化 → 编辑写回 → 多格式渲染输出**全链路。它不绑定任何 GUI 框架，可作为库被任意前端（MFC / Qt / Web / 命令行）嵌入，是构建开源 CAD 应用的核心后端。

### ✨ 项目独有特点

#### 1. 真正的"读 + 写回"双向引擎，而非只读解析器
绝大多数开源 DWG 库（libredwg、ODA 早期版本）止步于"把 DWG 解析成几何数据"。DwgParser 在此之上提供**原子编辑会话**（`edit_session` + `edit_ops_apply`），支持把修改直接回写成合法 DWG 文件：

- **几何变换类**：`copyEntity`（位移复制）、`offsetEntity`（过点偏移，支持多段线凸度拆段与斜接）、`arrayRectEntity` / `arrayPolarEntity`（矩形/极坐标阵列）、`transformEntity`（统一矩阵变换）。
- **属性编辑类**：`setText` / `setAttrib` / `setLayer` / `setColor` / `setLinetype` / `setLineWeight` / `setDimStyle` / `setTextStyle`。
- **结构操作类**：`delete`、`addLine/Circle/Arc/Ellipse/Spline/Polyline/Hatch/MText/Dimension/BlockRef`、表行增删、布局重命名。
- **MTEXT 写回**：`setMTextInsert` 可整段重编码前缀并保持正文/字高/其他属性不动。

#### 2. GRIP 夹点模型——为"选中-拖动"交互而生
每个实体族（Line / Arc / Circle / Ellipse / Spline / LWPolyline / MLine / Leader / MLeader / Dimension / Text / Solid / Face3D…）都实现了 `GripPoint { index, position, role }` 计算。这意味着前端只需：
1. 选中实体 → 枚举夹点
2. 用户拖动 → 计算新位置
3. 调用对应 `set*` 操作写回 DWG

——这正是 AutoCAD 夹点交互的开源等价物。

#### 3. 跨版本容器转换 + R2010+ 原生 writer
内置 R2000 (Ac1015) / R2004 (Ac1018) / R2007 (Ac1021) 三族容器间的对象帧与命名字典迁移器（11 个版本转换文件）。R2010 (Ac1024) / R2013 (Ac1027) / R2018 (Ac1032) 拥有独立的原生 writer（`r2010plus_writer_base` + `r2010/2013/2018_writer`），可读取旧版本文件并写回任意支持版本，也支持任意版本之间的跨版本转换。

#### 4. 中文工程图渲染能力
- 内嵌 100+ 个 SHX 字形文件，包括中文 `HZTXT` / `GBEITC` 与工程符号 `gdt` / `tssd`
- GBK ↔ UTF-8 双向编码转换
- MTEXT 解析与自动换行排版
- 虚线 dash 采样、视图变换、zlib deflate

#### 5. 渲染输出与 AutoCAD 效果一致
抽象出统一的 `render_device` 接口，一次渲染管线同时产出：
- **PDF**（含分层、按 layout 渲染）
- **SVG**
- **PNG**（栅格化）

渲染效果与 AutoCAD 原生出图一致：线宽档位、虚线 dash 采样、SHX/TTF 字体回退、MTEXT 排版、按 layout 拆分视口裁剪——全部按 AutoCAD PublishToWeb 光栅绘图仪与矢量打印口径还原。

#### 6. 第三方脏文件自修复
`owned_repair`、`eed_audit`、`proxy_graphics_transcode` 用于修复读取其他 CAD 软件产出的非标准/损坏文件。

### 🏗️ 模块结构

```
DwgParser/
├── Core/        # DWG/DXF 格式引擎（读写、压缩、实体模型、SAT/ACIS）
├── Rendering/   # 渲染设备层（PDF/SVG/PNG、SHX/TTF 字体、MTEXT 排版）
├── Api/         # 高层编辑 API（数据库、编辑器、写回操作、导出）
└── Cli/         # 命令行前端（dwgcli.exe）
```

依赖关系：`Core ← Rendering ← Api ← Cli`

### 📖 支持的 DWG 版本

| 版本 | 内部代号 | 读 | 写（同档重建） | 写（跨版本转换） |
|------|----------|----|----------------|------------------|
| R2000 | Ac1015 | ✅ | ✅ | ✅ |
| R2004 | Ac1018 | ✅ | ✅ | ✅ |
| R2007 | Ac1021 | ✅ | ✅ | ✅ |
| R2010 | Ac1024 | ✅ | ✅ | ✅ |
| R2013 | Ac1027 | ✅ | ✅ | ✅ |
| R2018 | Ac1032 | ✅ | ✅ | ✅ |

所有六档版本均可双向读写，并支持任意版本之间的跨版本转换（升级或降级）。

```bash
# 把 R2013 文件升级为 R2018
dwgcli input.dwg --convert R2018 --out output.dwg

# 把 R2018 文件降级为 R2007
dwgcli input.dwg --convert R2007 --out output.dwg
```

### 🚀 快速开始

需要 C++20 编译器（MSVC 14.51+ / GCC 13+）与 CMake 3.20+。

```bash
cmake -S . -B out/build-x64
cmake --build out/build-x64 --config Release
```

```bash
# 查看文件信息
dwgcli info drawing.dwg

# 导出为 SVG / PNG / PDF
dwgcli svg  drawing.dwg -o out.svg
dwgcli png  drawing.dwg -o out.png
dwgcli pdf  drawing.dwg -o out.pdf
```

### 🎯 以本项目为后端构建开源版 AutoCAD

| AutoCAD 概念 | 本项目对应能力 |
|--------------|----------------|
| 图形数据库 | `dwg::api::Database` |
| 命令行 | `dwgcli` 可直接复用 |
| 夹点编辑 | `GripPoint` 枚举 + `set*` 操作 |
| 对象特性面板 | `getProperty` / `setProperty` |
| 打印输出 | `pdf_device` / `svg_device` / `raster_device` |
| 模型空间 / 图纸空间 | layout 增删改 + 按 layout 渲染 |
| 图层管理 | `setLayer` / 表操作 API |
| 文字样式 | `setTextStyle`、SHX/TTF 字体回退 |
| 标注样式 | `setDimStyle` |

前端只需负责：画布渲染（OpenGL / Qt Graphics View / Canvas 2D）、鼠标交互、属性面板——所有 DWG 读写、实体模型、几何编辑都交给本项目。

---

## English

DwgParser is a C++20-based DWG/DXF low-level format engine covering the full pipeline: **read → model → edit & write-back → multi-format rendering**. It has no GUI dependency and can be embedded as a library into any frontend (MFC / Qt / Web / CLI) — it is the core backend for building open-source CAD applications.

### ✨ Key Features

#### 1. True read + write-back engine (not a read-only parser)
Most open-source DWG libraries (libredwg, early ODA) stop at "parsing DWG into geometry". DwgParser goes further with **atomic edit sessions** (`edit_session` + `edit_ops_apply`) that write modifications back into valid DWG files:

- **Geometric transforms**: `copyEntity` (displacement copy), `offsetEntity` (through-point offset, polyline bulge splitting & mitering), `arrayRectEntity` / `arrayPolarEntity` (rectangular / polar arrays), `transformEntity` (unified matrix transform).
- **Property edits**: `setText` / `setAttrib` / `setLayer` / `setColor` / `setLinetype` / `setLineWeight` / `setDimStyle` / `setTextStyle`.
- **Structural ops**: `delete`, `addLine/Circle/Arc/Ellipse/Spline/Polyline/Hatch/MText/Dimension/BlockRef`, table row add/remove, layout rename.
- **MTEXT write-back**: `setMTextInsert` re-encodes the prefix in one shot while preserving body text / height / other attributes.

#### 2. GRIP point model — built for select-and-drag interaction
Every entity family (Line / Arc / Circle / Ellipse / Spline / LWPolyline / MLine / Leader / MLeader / Dimension / Text / Solid / Face3D…) implements `GripPoint { index, position, role }` computation. A frontend only needs to:
1. Select an entity → enumerate grips
2. User drags → compute new position
3. Call the matching `set*` op to write back to DWG

— this is the open-source equivalent of AutoCAD grip interaction.

#### 3. Cross-version container conversion + native R2010+ writers
Built-in migrators between the R2000 (Ac1015) / R2004 (Ac1018) / R2007 (Ac1021) container families (11 version-conversion files). R2010 (Ac1024) / R2013 (Ac1027) / R2018 (Ac1032) have dedicated native writers (`r2010plus_writer_base` + `r2010/2013/2018_writer`). Reads older files and writes back to any supported target version, with cross-version conversion in both directions.

#### 4. Chinese engineering drawing rendering
- 100+ embedded SHX fonts, including Chinese `HZTXT` / `GBEITC` and engineering symbols `gdt` / `tssd`
- GBK ↔ UTF-8 bidirectional encoding conversion
- MTEXT parsing with automatic line wrapping
- Dashed-line dash sampling, view transform, zlib deflate

#### 5. Rendering output matches AutoCAD
A unified `render_device` interface — one rendering pipeline produces:
- **PDF** (layered, per-layout)
- **SVG**
- **PNG** (rasterized)

The rendered output matches AutoCAD's native plotting: line-weight tiers, dashed-line dash sampling, SHX/TTF font fallback, MTEXT layout, per-layout viewport clipping — all reproduced to the AutoCAD PublishToWeb raster plotter and vector plotting spec.

#### 6. Self-healing for third-party dirty files
`owned_repair`, `eed_audit`, `proxy_graphics_transcode` repair non-standard / corrupted files produced by other CAD software.

### 🏗️ Module Layout

```
DwgParser/
├── Core/        # DWG/DXF format engine (I/O, compression, entity model, SAT/ACIS)
├── Rendering/   # Render device layer (PDF/SVG/PNG, SHX/TTF fonts, MTEXT layout)
├── Api/         # High-level editing API (database, editor, write-back, export)
└── Cli/         # Command-line frontend (dwgcli.exe)
```

Dependency order: `Core ← Rendering ← Api ← Cli`

### 📖 Supported DWG Versions

| Version | Code | Read | Write (same-version) | Write (cross-version) |
|---------|------|------|----------------------|------------------------|
| R2000 | Ac1015 | ✅ | ✅ | ✅ |
| R2004 | Ac1018 | ✅ | ✅ | ✅ |
| R2007 | Ac1021 | ✅ | ✅ | ✅ |
| R2010 | Ac1024 | ✅ | ✅ | ✅ |
| R2013 | Ac1027 | ✅ | ✅ | ✅ |
| R2018 | Ac1032 | ✅ | ✅ | ✅ |

All six versions support bidirectional I/O and cross-version conversion (upgrade or downgrade).

```bash
# Upgrade an R2013 file to R2018
dwgcli input.dwg --convert R2018 --out output.dwg

# Downgrade an R2018 file to R2007
dwgcli input.dwg --convert R2007 --out output.dwg
```

### 🚀 Quick Start

Requires a C++20 compiler (MSVC 14.51+ / GCC 13+) and CMake 3.20+.

```bash
cmake -S . -B out/build-x64
cmake --build out/build-x64 --config Release
```

```bash
# Show file info
dwgcli info drawing.dwg

# Export to SVG / PNG / PDF
dwgcli svg  drawing.dwg -o out.svg
dwgcli png  drawing.dwg -o out.png
dwgcli pdf  drawing.dwg -o out.pdf
```

### 🎯 Build an Open-Source AutoCAD on Top of This Project

| AutoCAD Concept | This Project |
|-----------------|---------------|
| Drawing database | `dwg::api::Database` |
| Command line | `dwgcli` (reusable as-is) |
| Grip editing | `GripPoint` enumeration + `set*` ops |
| Properties panel | `getProperty` / `setProperty` |
| Plot output | `pdf_device` / `svg_device` / `raster_device` |
| Model / paper space | layout add/rename/delete + per-layout rendering |
| Layer management | `setLayer` / table APIs |
| Text styles | `setTextStyle`, SHX/TTF font fallback |
| Dimension styles | `setDimStyle` |

The frontend only needs to handle: canvas rendering (OpenGL / Qt Graphics View / Canvas 2D), mouse interaction, properties panel — all DWG I/O, entity modeling, and geometric editing are delegated to this project.

---

## 📄 License

**GNU Affero General Public License v3.0 or later** (AGPL-3.0-or-later)

Copyright (C) 2026 yun-petrel

This project uses the AGPL license — if you offer network services (SaaS) based on this project, you must also release your modified source code.

本项目采用 AGPL 协议——如果你基于本项目提供网络服务（SaaS），同样需要公开你的修改源码。
