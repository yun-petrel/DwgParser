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
- **ERASE 删除闭环（2026-11-11）**：`DwgScene.RemoveEntities` 批量按索引降序移除、
  `RestoreEntities` 按原索引升序插回；`EraseEditUnit` 入撤销栈，`EditUnit.StructuralChange`
  让撤销/重做整表重建实体列表（属性编辑仍逐行刷，避免大图卡顿）；`_present` 判存挡住
  「重做删除后又把已删对象选上」。入口：`E/ERASE/DEL/DELETE`、Delete 热键、编辑菜单；
  锁定层对象跳过并报数。验证：全量十二门 12/12 PASS（G1 0 警告 0 错误、G7 566/566、G12 570/570）。
- **MOVE 两点平移（2026-11-11）**：`EntityMove` 按实体族改各自锚点（线/弧圆/多段线/文字/块参照/
  点/椭圆/Solid·Trace/Spline），支持族白名单排除 Hatch/Table/MLeader/MLine/Tolerance/Viewport/
  Region/Solid3d/Body（几何为块引用或边段，改锚点等于画错）与 Dimension（显示由匿名块决定）；
  `DwgCanvas.Move` 两点取点（基点标记 + 橡皮筋虚线 + ΔX/ΔY 读数，共用 SnapEngine），
  `MoveEditUnit` 以反向平移撤销（前端编辑不写回，不做坐标快照）。入口：`M/MOVE`、编辑菜单。
  验证：全量十二门 12/12 PASS（G1 0 警告 0 错误、G7 566/566、G12 570/570）。
- **COPY 复制（2026-11-11）**：`DwgEntity.Clone()` 深拷贝（十族几何记录逐个换新实例 + Acis 字节数组，
  样条的节点/权重/拟合点单独分离——这三处是派生类只读集合，浅拷贝会让两条曲线共享同一份 List）；
  沿用 MOVE 的两点取点与支持族白名单，`CopyEditUnit` 按「追加末尾索引」登记，撤销降序移除、
  重做升序插回，复用 ERASE 的索引语义。入口：`CO/CP/COPY`、编辑菜单，落点后选择集切到副本。
  验证：全量十二门 12/12 PASS（G1 0 警告 0 错误、G7 566/566、G12 570/570）。
- **夹点编辑（2026-11-11）**：`EntityGrip` 给每个可拖族列夹点并定义写回语义（线端点=拉伸一端、
  多段线=挪单个顶点、文字/块参照/点=移插入点且 justified 文本同步对齐点、圆/弧/椭圆=移圆心、
  Solid/Trace=挪角点）；语义不确定的族不给夹点（Spline 控制点与拟合点是两套坐标，只改一套会错位）。
  画布拖动时实时写回几何（所见即所得），松手经 `GripEditUnit` 记录「旧点→新点」入栈，
  Esc 还原到起点；`GRIPS` 可整体关闭夹点显示。验证：全量十二门 12/12 PASS（G1 0 警告 0 错误、
  G5 全仓 ≤800 行、G7 566/566、G12 570/570）。
- **绘图类（2026-11-11）**：`L/LINE`（连续段）、`RE/RECTANG`（两角点矩形）、`PL/PLINE`（多点
  折线，Enter/Esc/右键收尾）、`C/CIRCLE`（圆心+半径点）、`A/ARC`（三点弧）。画布只管取点与预览
  （线长/半径/宽×高读数、弧与折线都用折线投影预览），主窗体把点变成实体 `AppendEditUnit` 入栈——
  COPY 打通的「追加实体 + 索引式撤销」直接复用；三点弧解算 `ArcMath` 预览与建实体共用一套
  （CCW 起止角、中点落在反向路径时互换），避免预览和落点画出来不一样。
  矩形与多段线都落成 `LwPolyline`：矩形四顶点闭合，多段线按取点顺序存点、不闭合——这样夹点、
  MOVE、COPY、ERASE 全都自动可用，不必为「矩形」新造一种实体类型。
  **PLINE 的撤销粒度**：只在收尾时一次性建一条多段线，而不是每点建一个实体——否则撤销一次只回退
  一段，与「一条多段线」的直觉不符。新对象随层（ColorIndex=256）、落当前层
  （优先选中对象同层，否则图纸 "0" 层）。
  验证：全量十二门 12/12 PASS（G1 0 警告 0 错误、G5 全仓 ≤800 行、G7 566/566、G12 570/570）。
- **旋转（ROTATE，2026-11-11）**：`RO/ROTATE` 取「基点 → 方向点」，第二点给的是方向而非位移，
  旋转角 = 基点指向光标的极角（参照方向即 0 度，与 AutoCAD 默认一致）。可旋族直接复用 MOVE 的
  白名单——同一批族锚点齐全；Hatch/Table/MLeader 等几何来自块引用或边界段，改锚点不等于把图元
  转过去。撤销 = 同一函数传反角：旋转是刚体变换，反角即精确复原，与 MOVE 一样不存坐标快照。
  各族语义差异都按字段本义处理：弧与椭圆的角度端点整体加 θ（圆心转过去后角度才跟得上）、
  椭圆长轴向量只转向不平移、文字与块参照的 Rotation 加 θ、样条的 Points 与 FitPoints 两套坐标
  同时转（漏一处拟合分支会回弹）。预览只画基点到光标的射线与角度读数，不实时重投影整套几何：
  实时旋转预览要重算每条曲线的字形与线宽，代价远高于收益。
  顺带修掉 `ApplyCanvasCursor` 的一处自递归——鼠标移出画布时 `!_mouseInside` 分支又调回自己，
  退出画布即栈溢出。

## 未解决项

1. **MLeader fixture 缺失**：盘上无含 MLEADER 的 DWG，真实渲染回归无法覆盖（外部依赖）。
2. **MgF2→AC1015 HATCH 17C9A 源侧缺陷**：polyline path bulge BD 消费位偏移，同版本 reload
   亦报错，测试断言已放宽为 `after.Errors <= before.Errors`。
3. **跨 R2007 边界的渐变名集中字符串流**：逻辑层已验，缺真实 DWG 复核。
4. **前端编辑仍不写回 DWG**：属性编辑、图层语义、ERASE、MOVE、COPY、ROTATE、夹点拉伸、绘制
   （LINE/RECTANG/PLINE/CIRCLE/ARC）都已闭环，但全部只在本会话生效；求值走了 Core 的写侧补丁
   通道后发现前端改动既未登记到 `WriteSideEdits`、新对象也沿用源句柄，因此**不能**直接复用
   `DwgConverter.Save` 落盘（会静默写出旧内容）；还缺 OFFSET / 标注 / 多选批量属性编辑。
