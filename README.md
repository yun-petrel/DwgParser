# DwgParser

> 开源 DWG/DXF 解析与编辑引擎——以本项目为后端，可以打造一个开源版 AutoCAD。

DwgParser 是一套基于 C++20 的 DWG/DXF 底层格式引擎，覆盖**读取 → 模型化 → 编辑写回 → 多格式渲染输出**全链路。它不绑定任何 GUI 框架，可作为库被任意前端（MFC / Qt / Web / 命令行）嵌入，是构建开源 CAD 应用的核心后端。

---

## ✨ 项目独有特点

### 1. 真正的"读 + 写回"双向引擎，而非只读解析器
绝大多数开源 DWG 库（libredwg、ODA 早期版本）止步于"把 DWG 解析成几何数据"。DwgParser 在此之上提供**原子编辑会话**（`edit_session` + `edit_ops_apply`），支持把修改直接回写成合法 DWG 文件：

- **几何变换类**：`copyEntity`（位移复制）、`offsetEntity`（过点偏移，支持多段线凸度拆段与斜接）、`arrayRectEntity` / `arrayPolarEntity`（矩形/极坐标阵列）、`transformEntity`（统一矩阵变换）。
- **属性编辑类**：`setText` / `setAttrib` / `setLayer` / `setColor` / `setLinetype` / `setLineWeight` / `setDimStyle` / `setTextStyle`。
- **结构操作类**：`delete`、`addLine/Circle/Arc/Ellipse/Spline/Polyline/Hatch/MText/Dimension/BlockRef`、表行增删、布局重命名。
- **MTEXT 写回**：`setMTextInsert` 可整段重编码前缀并保持正文/字高/其他属性不动。

### 2. GRIP 夹点模型——为"选中-拖动"交互而生
每个实体族（Line / Arc / Circle / Ellipse / Spline / LWPolyline / MLine / Leader / MLeader / Dimension / Text / Solid / Face3D…）都实现了 `GripPoint { index, position, role }` 计算。这意味着前端只需：
1. 选中实体 → 枚举夹点
2. 用户拖动 → 计算新位置
3. 调用对应 `set*` 操作写回 DWG

——这正是 AutoCAD 夹点交互的开源等价物。

### 3. 跨版本容器转换
内置 R2000 (Ac1015) / R2004 (Ac1018) / R2007 (Ac1021) 三族容器间的对象帧与命名字典迁移器（11 个版本转换文件）。可以读取旧版本文件并写回任意支持版本，也支持 R2010/R2013/R2018 的读取。

### 4. 中文工程图渲染能力
- 内嵌 100+ 个 SHX 字形文件，包括中文 `HZTXT` / `GBEITC` 与工程符号 `gdt` / `tssd`
- GBK ↔ UTF-8 双向编码转换
- MTEXT 解析与自动换行排版
- 虚线 dash 采样、视图变换、zlib deflate

### 5. 多格式输出设备
抽象出统一的 `render_device` 接口，一次渲染管线同时产出：
- **PDF**（含分层、按 layout 渲染）
- **SVG**
- **PNG**（栅格化）

### 6. 第三方脏文件自修复
`owned_repair`、`eed_audit`、`proxy_graphics_transcode` 用于修复读取其他 CAD 软件产出的非标准/损坏文件。

---

## 🏗️ 模块结构

```
DwgParser/
├── Core/        # DWG/DXF 格式引擎（读写、压缩、实体模型、SAT/ACIS）
├── Rendering/   # 渲染设备层（PDF/SVG/PNG、SHX/TTF 字体、MTEXT 排版）
├── Api/         # 高层编辑 API（数据库、编辑器、写回操作、导出）
└── Cli/         # 命令行前端（dwgcli.exe）
```

依赖关系：`Core ← Rendering ← Api ← Cli`

---

## 📖 支持的 DWG 版本

| 版本 | 内部代号 | 读 | 写（同档重建） | 写（跨版本转换） |
|------|----------|----|----------------|------------------|
| R2000 | Ac1015 | ✅ | ✅ | ✅ |
| R2004 | Ac1018 | ✅ | ✅ | ✅ |
| R2007 | Ac1021 | ✅ | ✅ | ✅ |
| R2010 | Ac1024 | ✅ | ✅ | ✅ |
| R2013 | Ac1027 | ✅ | ✅ | ✅ |
| R2018 | Ac1032 | ✅ | ✅ | ✅ |

所有六档版本均可双向读写，并支持任意版本之间的跨版本转换（升级或降级）。

### 命令行跨版本转换

```bash
# 把 R2013 文件升级为 R2018
dwgcli input.dwg --convert R2018 --out output.dwg

# 把 R2018 文件降级为 R2007
dwgcli input.dwg --convert R2007 --out output.dwg
```

`--convert` 接受 `AC1015 / AC1018 / AC1021 / AC1024 / AC1027 / AC1032`，或等价的 `R2000 / R2004 / R2007 / R2010 / R2013 / R2018`。

---

## 🚀 快速开始

### 构建

需要 C++20 编译器（MSVC 14.51+ / GCC 13+）与 CMake 3.20+。

```bash
cmake -S . -B out/build-x64
cmake --build out/build-x64 --config Release
```

### 命令行使用

构建完成后可执行文件位于 `out/build-x64/bin/`：

```bash
# 查看文件信息
dwgcli info drawing.dwg

# 导出为 SVG / PNG / PDF
dwgcli svg  drawing.dwg -o out.svg
dwgcli png  drawing.dwg -o out.png
dwgcli pdf  drawing.dwg -o out.pdf

# 实体查询
dwgcli entities drawing.dwg
dwgcli json     drawing.dwg
```

完整命令列表见 `dwgcli --help`。

### 作为库嵌入

```cpp
#include <dwg/api/database.hpp>
#include <dwg/api/editor.hpp>

using namespace dwg::api;

Database db = Database::open("drawing.dwg");
Editor editor(db);

// 复制某个实体
editor.copyEntity(entityHandle, {100.0, 50.0, 0.0});

// 写回磁盘
db.saveAs("modified.dwg");
```

---

## 🎯 以本项目为后端构建开源版 AutoCAD

DwgParser 刻意保持**无 GUI 依赖**。如果你想做一个开源 CAD 前端，本项目提供：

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

## 📄 许可证

**GNU Affero General Public License v3.0 or later** (AGPL-3.0-or-later)

Copyright (C) 2026 yun-petrel

本项目采用 AGPL 协议——如果你基于本项目提供网络服务（SaaS），同样需要公开你的修改源码。
