# ADR-001 前端编辑写回 DWG：现状、路径与解冻条件

- 状态：**研究结论已定 / 实施待批准**（写侧现行裁定为「冻结」，见 `docs/entity-refactor-plan.md:132,192`）
- 日期：2026-11-12
- 相关：`docs/project-progress.md` 未解决项第 4 条；`DwgParser.Core/Objects/WriteSideEdits.cs`；
  `DwgParser.Core/Objects/Writer/**`；门禁 G4 / G9

## 1. 结论先说

前端（WinForms）的编辑能力已覆盖属性、图层语义、ERASE、MOVE、COPY、ROTATE、SCALE、夹点、
绘制（LINE/CIRCLE/ARC/RECTANG/PLINE）、阵列、偏移、镜像、倒角圆角、合并、打断、修剪、延伸，
但**全部只在本会话生效**。原因不是「没做完」，而是三处结构性缺口叠加：

1. `WriteSideEdits` 是 `internal`，`DwgParser.Core.csproj` 的 `InternalsVisibleTo` 不含
   `DwgParser.WinForms`，前端在编译期就无法登记任何写侧补丁。
2. `DwgConverter.Save` 判断「是否有改动」只看**对象记录指纹**（`RecordsFingerprint`）。
   前端改的是 `DwgEntity` 对象图，记录指纹不变，于是 `DwgConverter.cs:33-37` 直接
   `BaseDwgFile.Save` 把**原始字节**写出去——用户看到「保存成功」，产物里是旧内容。
3. 即使强制重建对象流，写侧仍是**记录驱动的帧级位切片搬运**（`DwgObjectStreamWriter.Common.cs`
   的 `CarriesSourceFrameCrc`），不是「模型 -> 字节」的编码器；只有已被捕获的字段（TEXT/ATTRIB/MTEXT
   的串字段）能值级改写，几何字段没有补丁位窗。

因此「直接把 `DwgScene.AllEntities` 交给 Save」不仅无效，还会撞上重复句柄静默跳过、
新增对象被判孤儿丢弃两类坑（见第 4 节）。

## 2. 只读画像探针（本轮新增，可直接复跑）

`dwginfo <图纸.dwg> --writeback-probe`：只读输出记录数、已解码实体、最大句柄与位宽、
实体类型分布、记录类型码分布，并列出三项写回前提的现状。不写盘、不改状态。

实测（`out/base` 下四份样本，2026-11-12）：

| 样本 | 版本 | 记录数 | 已解码实体 | 最大句柄 | 位宽 | 追加起点 | 链首宽度(AC1015 实测) |
|------|------|-------|-----------|---------|------|---------|----------------------|
| mgf2_1015.AC1015 | AC1015 | 763 | 326 | 0x17D28 | 17 bit (5 位) | 0x17D29 | 未解析出块头句柄流 |
| 晶体毛胚半成品.AC1015 | AC1015 | 690 | 283 | 0x16A93 | 17 bit (5 位) | 0x16A94 | 4..6 位（块头 26 个） |
| 测试RT1021 | AC1021 | 474 | 187 | 0x1898E | 17 bit (5 位) | 0x1898F | 不适用 |
| kindee测试260508.AC1024 | AC1024 | 788 | 347 | 0x1AE0D | 17 bit (5 位) | 0x1AE0E | 不适用 |
| OdWriteExXRef.AC1018 | AC1018 | 48 | 3 | 0x92 | 8 bit (2 位) | 0x93 | 不适用 |

读法：句柄已普遍用到 5 位十六进制，**AC1015 块头 owned 链首引用宽度是硬约束**
（`BlockHeaderOwnedSync.ChainHeadRefWidth`，装不下时 `TryRetargetChainHead` 失败返回 0）。
所以「新建对象落盘」在这批图纸上不是理论问题，而是默认就会撞墙。

## 3. 最小打通路径（按改动顺序，P0 -> P9）

| 级 | 改动点 | 性质 | 落点 |
|----|--------|------|------|
| P0 | `WriteSideEdits` 增公开登记口，或给 Core 加 `InternalsVisibleTo DwgParser.WinForms` | 可见性 | `WriteSideEdits.cs`、`DwgParser.Core.csproj` |
| P1 | `HasPendingWriteSideChanges` 纳入「前端登记数 > 0」判据，否则永远走原文写回 | 判据 | `DwgConverter.cs:52-63` |
| P2 | 统一 `HandleAllocator`：`max(records.Handle)+1` 起、跳过映射表已用项、AC1015 受链首宽度约束 | 句柄分配 | 新增 `Objects/HandleAllocator.cs`；替换 `SyntheticDrawingBuilder` 的两处就近分配、`R2000VxControl` |
| P3 | `DwgEntity.Clone` 与前端新建实体不再继承/留 0 句柄 | 句柄分配 | `DwgEntity.cs`、`MainForm.Draw.cs` |
| P4 | 几何字段位窗补丁通道（仿 `AttrEdit` 的串字段改写） | 补丁登记 + 位切片 | `DwgObjectStreamWriter` 逐记录循环挂分支 |
| P5 | 扩合成帧白名单与 `SyntheticDrawingBuilder.Append*`：LINE/CIRCLE/ARC/TEXT/LWPOLYLINE | 重建对象流 | `Synthetic.cs`、`SyntheticDrawingBuilder.cs` |
| P6 | 新记录必须 `AttachToDecodedVectors`；AC1015 补 `PrevRef/NextRef` 链首 | 重建对象流 | `BlockHeaderOwnedSync.cs` |
| P7 | 前端逐动作登记：ERASE -> `MarkDropped`；几何 -> 补丁；颜色/图层 -> 属性补丁 | 补丁登记 | 各 `*EditUnit`、`MainForm.Edit.cs` |
| P8 | 改写「另存为不落盘」的免责文案与提示 | 契约 | `MainForm.cs:738-775`、`Exporters.cs` |
| P9 | 新增「编辑 -> 落盘 -> 回读自证」门（仿 G9），与 G4 无编辑字节门并存 | 门禁 | `tools/gates/gates.py` |

## 4. 风险与硬约束

1. **不能把 `AllEntities` 当写侧对象流**：它是渲染展开表，块内实体是按 INSERT 实例克隆的副本，
   句柄重复（`FrameRenderer.cs` 克隆时 `Handle = e.Handle`）。直接重建会产出重复句柄帧。
2. **沿用源句柄会静默撞车**：`DwgObjectStreamWriter.Build` 的 `seenHandles.Add` 失败只做
   `SkippedDuplicateHandle++`，不报错——表现为「改了，产物没变」。这正是第 1 节第 2 条的成因。
3. **新对象不发 owned 向量会被判孤儿**：回读阶段 `DwgObjectReader` 只保留被块头 owned 向量认领的
   实体；不登记 `AttachToDecodedVectors`，前端保存成功、重开消失。
4. **AC1015 链首句柄宽度是硬墙（已实测）**：晶体图 26 个块头宽度并不一致（4..6 位），
   而追加起点 `0x16A94` 需要 5 位——挂到 4 位块头下必然失败，所以不能只看「全局最大句柄」，
   必须按目标块头逐个核对；`mgf2_1015` 的块头句柄流解析不出（与源侧缺陷同类），
   该图纸上暂时无法判断能否追加对象。
5. **写侧仍是位切片搬运**：未捕获几何（样条、块引用、标注、轻量多段线弧段等）无法值级改写，
   P4 只能做「已捕获字段」的补丁，覆盖面需按字段普查结果决定。
6. **G4 与编辑落盘互斥**：任何登记生效都会离开逐字节路径；必须先用 P9 的新门兜住，
   否则会以「G4 变红」的代价换取编辑落盘。

## 5. 解冻条件与分阶段建议

现行裁定（写侧冻结、record 驱动长期保留）是**正确的既有决策**，本 ADR 不推翻架构，只提出解冻的
前置条件与最小步幅：

- **阶段 A（只读，已完成）**：画像探针 + 本 ADR。不碰写侧，不改变任何产物字节。
- **阶段 B（句柄统一）**：P0 + P2 + P3。只统一句柄分配，不登记任何补丁，`HasPendingChanges` 仍为假，
  G4 逐字节基线不受影响；验收为「G4 仍逐字节相等 + 探针追加起点不撞车」。
- **阶段 C（单类属性补丁）**：P1 + P4（仅 TEXT/ATTRIB/MTEXT 之外的单一字段试验，例如颜色索引），
  配合 P9 门禁。一次只开一个字段，红了能立刻定位。
- **阶段 D（新建对象）**：P5 + P6，先只做 LINE 与 CIRCLE 两种 kind，按样本验证回读自证。
  追加前按目标块头逐个核对链首宽度（实测已出现 4..6 位不一致），装不下的块头跳过并报数，
  不要用「全局最大句柄」一把梭。

任一步在门禁上出现无法解释的字节漂移，立即回退该步，不带着问题进入下一步。

**批准要求**：阶段 B 起需要显式批准「解冻写侧」——它改变 `docs/entity-refactor-plan.md` 的现行裁定，
且与 G4 的语义有交互，属于架构级决策，不由实现方单方面推进。

## 6. 本轮交付物

- `DwgParser.Cli/WritebackProbe.cs` + `--writeback-probe` 参数（只读诊断，退出码 0/1）；
  已纳入 G10 只读诊断门（9 fixture x 5 模式全 rc=0，覆盖 38 -> 47 次调用）。
  后续补：探针经 `InternalsVisibleTo DwgParser.Cli` 实测 AC1015 块头链首位宽，
  把第 2 节的「大概率装得下」换成实测值（含 4..6 位不一致与解析失败的如实报告）。
- 本 ADR；`docs/project-progress.md` 未解决项第 4 条挂接本文。
- 未改动任何写侧代码、未改动 WinForms 共享分片、未触碰并行在制的 STRETCH 文件。