# DwgParser 项目进展

> 容量约束：**本档 ≤ 8 KB**。细节已收口到 `.workbuddy/memory/`，本档只留现势目标、
> 里程碑摘要、未解决项与变更清单。

## 现势目标（2026-11-11）：前端 CAD 交互对齐

Autodesk/ZWCAD 用户的操作习惯逐项落地：图层语义（开关/冻结/锁定/淡显）、批量改色改层、
撤销重做栈、对象捕捉（端点/中点/圆心/象限/交点/垂足/切点）、测距与面积、底部命令栏。
新增能力一律复用既有 Core 渲染与实体模型，不改写侧字节流。

## 里程碑

- **实体类重构 W0-W4 完成（2026-11-06）**：`DwgEntity` 443→198 行、10 族几何模型实存储、
  读侧 33 codec 注册表、渲染单一决议源（`For`/`ForSvg`）、六门可执行（G1-G6），
  基线 5 fixture 全绿。M5 裁定写侧长期 record 驱动。MLeader 仍 BLOCKED（全盘无含
  MLEADER 的 DWG）。集合层收尾：`EntityCollection` 附着活视图，消除快照陈旧缺陷。
  逐波次细节见 `.workbuddy/memory/2026-11-06-entity-refactor.md`。
- **HATCH 渐变块跨版本修复（2026-09-29）**：降级丢弃 / 升级插入渐变块 + 两处写侧鲁棒性修复。
  文件清单与逐条根因见 `.workbuddy/memory/2026-09-29-hatch.md`。
- **前端命令行（2026-11-11）**：底部命令栏（Ctrl+9 显隐），命令别名分派到既有动作——
  `Z/ZE/ZS`、`U/REDO`、`ALL`、`AREA`、`LAYISO/LAYOFF/LAYON/LAYFRZ/LAYTHW/LAYLCK/LAYULK`、
  `FADE n`、`OSNAP`、`DARK`、`CROSSHAIR`、`HISTORY`、`?`；上下键翻历史、Esc 清空回画布。
  新增 `MainForm.Command.cs`，主窗体只留一行按键分派。验证：ci 4/4 PASS
  （G1 0 警告 0 错误、G5 ≤800 行、G6 依赖方向、G7 566/566）。

## 未解决项

1. **MLeader fixture 缺失**：盘上无含 MLEADER 的 DWG，真实渲染回归无法覆盖（外部依赖）。
2. **MgF2→AC1015 HATCH 17C9A 源侧缺陷**：polyline path bulge BD 消费位偏移，同版本 reload
   亦报错，测试断言已放宽为 `after.Errors <= before.Errors`。
3. **跨 R2007 边界的渐变名集中字符串流**：逻辑层已验，缺真实 DWG 复核。
4. **命令栏覆盖有限**：仅分派已有动作，绘制/夹点编辑/删除（ERASE）尚未实现。
