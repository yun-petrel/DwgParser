// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

internal sealed partial class MainForm
{
    private readonly EditHistory _editHistory = new();

    /// <summary>
    /// 撤销最近一次编辑（Ctrl+Z）。撤销后把受影响实体重新选上——
    /// AutoCAD 的 U 同样回显受影响对象，方便连续比对。
    /// </summary>
    private void UndoEdit()
    {
        if (_scene == null)
        {
            _statusCursor.Text = "撤销：当前没有打开的图纸";
            return;
        }

        var unit = _editHistory.StepUndo(_scene);
        if (unit == null)
        {
            _statusCursor.Text = $"撤销：没有可撤销的操作（栈深 {_editHistory.UndoDepth}）";
            UpdateEditMenuState();
            return;
        }

        AfterEditStep(unit, "已撤销");
    }

    /// <summary>重做（Ctrl+Y）。</summary>
    private void RedoEdit()
    {
        if (_scene == null)
        {
            _statusCursor.Text = "重做：当前没有打开的图纸";
            return;
        }

        var unit = _editHistory.StepRedo(_scene);
        if (unit == null)
        {
            _statusCursor.Text = "重做：没有可重做的操作";
            UpdateEditMenuState();
            return;
        }

        AfterEditStep(unit, "已重做");
    }

    /// <summary>
    /// 撤销/重做后的统一收尾：重算可见集 → 重绘 → 逐行刷列表 → 重建选择集 → 刷层栏。
    /// 落到已关闭图层上的实体自然选不上，这与 CAD 中隐藏层不可选一致。
    /// </summary>
    private void AfterEditStep(EditUnit unit, string verb)
    {
        if (_scene == null) return;

        _scene.RefreshVisibility();

        var visible = new List<DwgEntity>();
        foreach (var e in unit.Affected)
            if (_scene.Contains(e) && !_scene.IsLayerHidden(e.LayerHandle))
                visible.Add(e);

        _canvas.SelectEntities(visible, false);
        _canvas.InvalidateRender();

        // 结构变更（ERASE）后索引已变，必须整表重建；属性编辑才走逐行刷新
        if (unit.StructuralChange) RefreshEntityList();
        else foreach (var e in visible) UpdateListRow(e);

        RefreshProperties();
        UpdateLayerButtonStates();
        UpdateEditMenuState();

        _statusCursor.Text = $"{verb}：{unit.Label}（剩可撤销 {_editHistory.UndoDepth} 步）";
    }

    /// <summary>栈空时把菜单项置灰，避免点了没反应。</summary>
    private void UpdateEditMenuState()
    {
        if (_miUndo != null) _miUndo.Enabled = _editHistory.CanUndo;
        if (_miRedo != null) _miRedo.Enabled = _editHistory.CanRedo;
    }

    /// <summary>
    /// 撤销历史面板。AutoCAD 本身没有这个面板，但长期使用下「看得见操作序列」明显更好用：
    /// 按从新到旧列出撤销项，分隔线后列出重做项，点第 N 项即回退或前进 N 步。
    /// </summary>
    private void ShowEditHistoryMenu()
    {
        if (_scene == null)
        {
            _statusCursor.Text = "历史：当前没有打开的图纸";
            return;
        }

        var undo = _editHistory.UndoItems;
        var redo = _editHistory.RedoItems;

        var menu = new ContextMenuStrip { ShowImageMargin = false };

        if (undo.Count == 0 && redo.Count == 0)
            menu.Items.Add(new ToolStripMenuItem("（暂无编辑历史）") { Enabled = false });

        for (int i = undo.Count - 1; i >= 0; i--)
        {
            int steps = undo.Count - i;
            var item = new ToolStripMenuItem($"{steps}. 撤销：{undo[i].Label}");
            item.Click += (_, _) => ApplyHistorySteps(true, steps);
            menu.Items.Add(item);
        }

        if (undo.Count > 0 || redo.Count > 0)
        {
            menu.Items.Add(new ToolStripSeparator());
            menu.Items.Add(new ToolStripMenuItem("── 当前状态 ──") { Enabled = false });
            menu.Items.Add(new ToolStripSeparator());
        }

        for (int i = redo.Count - 1; i >= 0; i--)
        {
            int steps = redo.Count - i;
            var item = new ToolStripMenuItem($"{steps}. 重做：{redo[i].Label}");
            item.Click += (_, _) => ApplyHistorySteps(false, steps);
            menu.Items.Add(item);
        }

        // ToolStripButton 是 ToolStripItem 不是 Control，只能挂在工具栏上、用按钮在工具栏内的坐标定位
        menu.Show(_toolbar, new Point(_btnHistory.Bounds.Left, _btnHistory.Bounds.Bottom));
    }

    /// <summary>
    /// 跳到历史中的某一步。受影响实体取所重放单元的并集，统一做一次重算与重绘——
    /// 不逐步刷 UI，否则点「退 5 步」会闪五次。
    /// </summary>
    private void ApplyHistorySteps(bool undo, int steps)
    {
        if (_scene == null) return;

        var applied = undo
            ? _editHistory.StepUndoMany(_scene, steps)
            : _editHistory.StepRedoMany(_scene, steps);

        if (applied.Count == 0)
        {
            UpdateEditMenuState();
            return;
        }

        var affected = new List<DwgEntity>();
        var seen = new HashSet<DwgEntity>();
        foreach (var unit in applied)
            foreach (var e in unit.Affected)
                if (seen.Add(e))
                    affected.Add(e);

        _scene.RefreshVisibility();

        var visible = new List<DwgEntity>();
        foreach (var e in affected)
            if (_scene.Contains(e) && !_scene.IsLayerHidden(e.LayerHandle))
                visible.Add(e);

        _canvas.SelectEntities(visible, false);
        _canvas.InvalidateRender();

        if (applied.Any(u => u.StructuralChange)) RefreshEntityList();
        else foreach (var e in visible) UpdateListRow(e);
        RefreshProperties();
        UpdateLayerButtonStates();
        UpdateEditMenuState();

        _statusCursor.Text = undo
            ? $"已撤销 {applied.Count} 步（剩可撤销 {_editHistory.UndoDepth} 步）"
            : $"已重做 {applied.Count} 步（剩可重做 {_editHistory.RedoDepth} 步）";
    }

    /// <summary>
    /// 删除选中实体（AutoCAD ERASE / Delete 键）。
    /// 锁定层上的对象只跳过不整体拒绝——与改色一致：AutoCAD 报 "n was on a locked layer"，
    /// 其余照删；全被跳过时明确告知原因，不制造「点了没反应」。
    /// </summary>
    private void EraseSelection()
    {
        if (_scene == null)
        {
            _statusCursor.Text = "删除：当前没有打开的图纸";
            return;
        }
        if (_canvas.SelectionCount == 0)
        {
            _statusCursor.Text = "删除：请先选择对象";
            return;
        }

        var unit = new EraseEditUnit();
        int locked = 0;
        foreach (var e in _canvas.SelectedEntities)
        {
            if (!_scene.IsEditable(e)) { locked++; continue; }
            unit.Record(e, _scene.IndexOfEntity(e));
        }

        if (unit.Affected.Count == 0)
        {
            _statusCursor.Text = $"删除：{locked} 个对象位于锁定层，不可删除";
            return;
        }

        unit.Apply(_scene, undo: false);
        _editHistory.Push(unit);

        // 先清选择再重建列表：否则列表选中项会指向已删除的行
        _canvas.SelectEntities(Array.Empty<DwgEntity>(), false);
        RefreshEntityList();
        _canvas.InvalidateRender();
        RefreshProperties();
        RefreshStatus();
        UpdateLayerButtonStates();
        UpdateEditMenuState();

        _statusCursor.Text = $"ERASE：已删除 {unit.Affected.Count} 个实体"
            + (locked > 0 ? $"，跳过锁定层 {locked} 个" : "")
            + "（Ctrl+Z 可撤销）";
    }

    private List<DwgEntity>? _transformTargets;
    private bool _transformCopy;
    private int _transformLocked;
    private int _transformUnsupported;

    /// <summary>移动选中实体（AutoCAD MOVE）。</summary>
    private void BeginMove() => BeginTransform(copy: false);

    /// <summary>复制选中实体（AutoCAD COPY）：同一套两点取点，落点后副本留下、原对象不动。</summary>
    private void BeginCopy() => BeginTransform(copy: true);

    /// <summary>
    /// MOVE/COPY 共用入口：先筛出可平移对象（锁定层与不支持的族跳过并报数），
    /// 再进入画布两点取点。与测距互斥——同一时刻只能有一种取点语义。
    /// </summary>
    private void BeginTransform(bool copy)
    {
        string cmd = copy ? "COPY" : "MOVE";
        if (_scene == null)
        {
            _statusCursor.Text = $"{cmd}：当前没有打开的图纸";
            return;
        }
        if (_canvas.SelectionCount == 0)
        {
            _statusCursor.Text = $"{cmd}：请先选择对象";
            return;
        }

        var targets = new List<DwgEntity>();
        int locked = 0, unsupported = 0;
        foreach (var e in _canvas.SelectedEntities)
        {
            if (!_scene.IsEditable(e)) { locked++; continue; }
            if (!EntityMove.CanTranslate(e)) { unsupported++; continue; }
            targets.Add(e);
        }

        if (targets.Count == 0)
        {
            _statusCursor.Text = locked > 0
                ? $"{cmd}：{locked} 个对象位于锁定层，不可{(copy ? "复制" : "移动")}"
                : $"{cmd}：选中的 {unsupported} 个对象类型暂不支持平移";
            return;
        }

        _transformTargets = targets;
        _transformCopy = copy;
        _transformLocked = locked;
        _transformUnsupported = unsupported;

        _btnMeasure.Checked = false; // 先退出测距，避免两套取点叠加
        _canvas.RotateActive = false;
        _canvas.ScaleActive = false;
        _canvas.OffsetActive = false;
        _canvas.MirrorActive = false;
        _canvas.MovePreviewCopy = copy;
        _canvas.MoveActive = true;
        _statusCursor.Text = $"{cmd}：指定基点（{targets.Count} 个对象"
            + (unsupported > 0 ? $"，{unsupported} 个类型不支持已跳过" : "")
            + (locked > 0 ? $"，{locked} 个锁定已跳过" : "")
            + "；落点也可在命令行输入 @ΔX,ΔY；Esc 取消）";
    }

    private void CompleteTransform(Vec2 basePoint, Vec2 target)
    {
        var targets = _transformTargets;
        bool copy = _transformCopy;
        int locked = _transformLocked;
        int unsupported = _transformUnsupported;
        _transformTargets = null;

        if (_scene == null || targets is not { Count: > 0 }) return;

        string cmd = copy ? "COPY" : "MOVE";
        double dx = target.X - basePoint.X;
        double dy = target.Y - basePoint.Y;
        if (dx == 0 && dy == 0)
        {
            _statusCursor.Text = $"{cmd}：位移为零，未做改动";
            return;
        }

        EditUnit unit;
        IReadOnlyList<DwgEntity> affected;
        if (copy)
        {
            // 副本先克隆再平移；落位索引取「当前末尾 + 序号」，撤销按降序移除即回到原状
            int baseIndex = _scene.AllEntities.Count;
            var created = new List<DwgEntity>(targets.Count);
            string copyLabel = string.Format(System.Globalization.CultureInfo.InvariantCulture,
                "复制（ΔX = {0:0.###}, ΔY = {1:0.###}）", dx, dy);
            var copyUnit = new AppendEditUnit(copyLabel);
            for (int i = 0; i < targets.Count; i++)
            {
                var clone = targets[i].Clone();
                EntityMove.TryTranslate(clone, dx, dy);
                created.Add(clone);
                copyUnit.Record(baseIndex + i, clone);
            }
            copyUnit.Apply(_scene, undo: false);
            unit = copyUnit;
            affected = created;
        }
        else
        {
            var moveUnit = new MoveEditUnit(dx, dy);
            foreach (var e in targets) moveUnit.Record(e);
            moveUnit.Apply(_scene, undo: false);
            unit = moveUnit;
            affected = targets;
        }

        _editHistory.Push(unit);

        // COPY 把选择集换成副本（AutoCAD 松手后新对象即当前选择），MOVE 保持原选择
        _canvas.SelectEntities(affected, false);
        _canvas.InvalidateRender();
        if (copy) RefreshEntityList();
        else foreach (var e in affected) UpdateListRow(e);
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        string delta = string.Format(System.Globalization.CultureInfo.InvariantCulture,
            "ΔX = {0:0.###}, ΔY = {1:0.###}", dx, dy);
        _statusCursor.Text = $"{cmd}：已{(copy ? "复制" : "移动")} {affected.Count} 个实体（{delta}）"
            + (unsupported > 0 ? $"，跳过不支持 {unsupported} 个" : "")
            + (locked > 0 ? $"，跳过锁定层 {locked} 个" : "")
            + "（Ctrl+Z 可撤销）";
    }

    private DwgEntity? _offsetSource;

    /// <summary>
    /// 偏移（AutoCAD OFFSET）：要求恰好一个可偏移对象，取「通过点」生成过该点的平行副本。
    /// 一次点击同时给出距离与侧，省掉「先输距离再点方向」的两段式。
    /// 多段线/样条等族的偏移要按段法向求交并处理凹凸角与自交，本界面不做近似，明确报不支持。
    /// </summary>
    private void BeginOffset()
    {
        if (_scene == null)
        {
            _statusCursor.Text = "OFFSET：当前没有打开的图纸";
            return;
        }
        if (_canvas.SelectionCount == 0)
        {
            _statusCursor.Text = "OFFSET：请先选择要偏移的对象";
            return;
        }

        var candidates = new List<DwgEntity>();
        int locked = 0, unsupported = 0;
        foreach (var e in _canvas.SelectedEntities)
        {
            if (!_scene.IsEditable(e)) { locked++; continue; }
            if (!EntityOffset.CanOffset(e)) { unsupported++; continue; }
            candidates.Add(e);
        }

        if (candidates.Count != 1)
        {
            _statusCursor.Text = candidates.Count == 0
                ? (locked > 0
                    ? $"OFFSET：{locked} 个对象位于锁定层，不可偏移"
                    : $"OFFSET：选中的 {unsupported} 个对象类型暂不支持偏移（仅直线/射线/构造线/圆/圆弧/全直线段多段线）")
                : $"OFFSET：请只选中 1 个对象（当前可偏移 {candidates.Count} 个）";
            return;
        }

        _offsetSource = candidates[0];
        _btnMeasure.Checked = false;
        _canvas.MoveActive = false;
        _canvas.RotateActive = false;
        _canvas.ScaleActive = false;
        _canvas.MirrorActive = false;
        _canvas.OffsetSource = _offsetSource;
        _canvas.OffsetActive = true;
        _statusCursor.Text = "OFFSET：指定通过点（连续偏移，Esc 结束）"
            + (unsupported > 0 ? $"；{unsupported} 个选中对象类型不支持已忽略" : "")
            + (locked > 0 ? $"；{locked} 个锁定层对象已忽略" : "");
    }

    private void CompleteOffset(Vec2 through)
    {
        var source = _offsetSource;
        if (_scene == null || source is null) return;

        var copy = EntityOffset.Offset(source, through);
        if (copy is null)
        {
            _statusCursor.Text = "OFFSET：通过点落在原对象上或几何退化，未创建副本";
            return;
        }

        var unit = new AppendEditUnit("偏移");
        unit.Record(_scene.AllEntities.Count, copy);
        unit.Apply(_scene, undo: false);
        _editHistory.Push(unit);

        _canvas.SelectEntities(new List<DwgEntity> { copy }, false);
        RefreshEntityList();
        _canvas.InvalidateRender();
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        // 源对象保持不变，可继续偏移同一对象的其它距离（AutoCAD 行为）
        _canvas.OffsetSource = source;
        _canvas.OffsetActive = true;
        _statusCursor.Text = "OFFSET：已创建 1 个偏移副本（Ctrl+Z 可撤销）；继续指定通过点，Esc 结束";
    }

    private void CancelOffset()
    {
        _offsetSource = null;
        _statusCursor.Text = "OFFSET：已结束";
    }

    private List<DwgEntity>? _scaleTargets;

    /// <summary>
    /// 缩放选中对象（AutoCAD SCALE）。第二点给的是比例参照点：
    /// k = 基点→光标距离 / 参照长度，参照长度取选中集包围盒的半对角线，
    /// 于是光标落在包围盒角点时 k 恰好为 1，往外拖放大、往里拖缩小。
    /// </summary>
    private void BeginScale()
    {
        if (_scene == null)
        {
            _statusCursor.Text = "SCALE：当前没有打开的图纸";
            return;
        }
        if (_canvas.SelectionCount == 0)
        {
            _statusCursor.Text = "SCALE：请先选择对象";
            return;
        }

        var targets = new List<DwgEntity>();
        int locked = 0, unsupported = 0;
        foreach (var e in _canvas.SelectedEntities)
        {
            if (!_scene.IsEditable(e)) { locked++; continue; }
            if (!EntityScale.CanScale(e)) { unsupported++; continue; }
            targets.Add(e);
        }

        if (targets.Count == 0)
        {
            _statusCursor.Text = locked > 0
                ? $"SCALE：{locked} 个对象位于锁定层，不可缩放"
                : $"SCALE：选中的 {unsupported} 个对象类型暂不支持缩放";
            return;
        }

        // 参照长度：选中集包围盒半对角线；包围盒不可用时退化为 1，保证 k 仍可计算
        double minX = double.MaxValue, minY = double.MaxValue;
        double maxX = double.MinValue, maxY = double.MinValue;
        bool any = false;
        foreach (var e in targets)
        {
            var b = _scene.BoundsOf(e);
            if (!b.IsFinite) continue;
            any = true;
            minX = Math.Min(minX, b.MinX);
            minY = Math.Min(minY, b.MinY);
            maxX = Math.Max(maxX, b.MaxX);
            maxY = Math.Max(maxY, b.MaxY);
        }

        double reference = 1.0;
        if (any)
        {
            double w = maxX - minX, h = maxY - minY;
            double half = Math.Sqrt(w * w + h * h) / 2.0;
            if (half > 1e-9) reference = half;
        }

        _scaleTargets = targets;
        _btnMeasure.Checked = false;
        _canvas.MoveActive = false;
        _canvas.RotateActive = false;
        _canvas.OffsetActive = false;
        _canvas.MirrorActive = false;
        _canvas.ScaleReference = reference;
        _canvas.ScaleActive = true;
        _statusCursor.Text = $"SCALE：指定基点（{targets.Count} 个对象"
            + (unsupported > 0 ? $"，{unsupported} 个类型不支持已跳过" : "")
            + (locked > 0 ? $"，{locked} 个锁定已跳过" : "")
            + "；定基点后可直接输入比例 k；Esc 取消）";
    }

    private void CompleteScale(Vec2 basePoint, double k)
    {
        var targets = _scaleTargets;
        _scaleTargets = null;
        if (_scene == null || targets is not { Count: > 0 }) return;

        var unit = new ScaleEditUnit(basePoint.X, basePoint.Y, k);
        foreach (var e in targets) unit.Record(e);
        unit.Apply(_scene, undo: false);
        _editHistory.Push(unit);

        _canvas.InvalidateRender();
        foreach (var e in targets) UpdateListRow(e);
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        _statusCursor.Text = string.Format(System.Globalization.CultureInfo.InvariantCulture,
            "SCALE：已缩放 {0} 个对象 k = {1:0.###}（Ctrl+Z 可撤销）", targets.Count, k);
    }

    private void CancelScale()
    {
        _scaleTargets = null;
        _statusCursor.Text = "SCALE：已取消";
    }

    private List<DwgEntity>? _mirrorTargets;

    /// <summary>
    /// 镜像选中对象（AutoCAD MIRROR）。两次取点定镜像线，第二点落定即反射；
    /// 源对象保留（AutoCAD 默认对「是否删除源对象」答 N），需要删源时再按 Del。
    /// </summary>
    private void BeginMirror()
    {
        if (_scene == null)
        {
            _statusCursor.Text = "MIRROR：当前没有打开的图纸";
            return;
        }
        if (_canvas.SelectionCount == 0)
        {
            _statusCursor.Text = "MIRROR：请先选择对象";
            return;
        }

        var targets = new List<DwgEntity>();
        int locked = 0, unsupported = 0;
        foreach (var e in _canvas.SelectedEntities)
        {
            if (!_scene.IsEditable(e)) { locked++; continue; }
            if (!EntityMirror.CanMirror(e)) { unsupported++; continue; }
            targets.Add(e);
        }

        if (targets.Count == 0)
        {
            _statusCursor.Text = locked > 0
                ? $"MIRROR：{locked} 个对象位于锁定层，不可镜像"
                : $"MIRROR：选中的 {unsupported} 个对象类型暂不支持镜像";
            return;
        }

        _mirrorTargets = targets;
        _btnMeasure.Checked = false;
        _canvas.MoveActive = false;
        _canvas.RotateActive = false;
        _canvas.ScaleActive = false;
        _canvas.MirrorActive = true;
        _statusCursor.Text = $"MIRROR：指定镜像线第一点（{targets.Count} 个对象"
            + (unsupported > 0 ? $"，{unsupported} 个类型不支持已跳过" : "")
            + (locked > 0 ? $"，{locked} 个锁定已跳过" : "")
            + "；Esc 取消）";
    }

    private void CompleteMirror(Vec2 lineStart, Vec2 lineEnd)
    {
        var targets = _mirrorTargets;
        _mirrorTargets = null;
        if (_scene == null || targets is not { Count: > 0 }) return;

        var unit = new MirrorEditUnit(lineStart.X, lineStart.Y, lineEnd.X, lineEnd.Y);
        foreach (var e in targets) unit.Record(e);
        if (unit.Affected.Count == 0)
        {
            _statusCursor.Text = "MIRROR：没有可镜像的对象";
            return;
        }

        unit.Apply(_scene, undo: false);
        _editHistory.Push(unit);

        _canvas.SelectEntities(unit.Affected, false);
        _canvas.InvalidateRender();
        foreach (var e in unit.Affected) UpdateListRow(e);
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        _statusCursor.Text = $"MIRROR：已镜像 {unit.Affected.Count} 个实体（Ctrl+Z 可撤销）";
    }

    private void CancelMirror()
    {
        _mirrorTargets = null;
        _statusCursor.Text = "MIRROR：已取消";
    }

    private List<DwgEntity>? _rotateTargets;
    private int _rotateLocked;
    private int _rotateUnsupported;

    /// <summary>
    /// 旋转选中实体（AutoCAD ROTATE）。与 MOVE/COPY 同一套两点取点框架，只是第二点取的是方向而非位移：
    /// 旋转角 = 「基点 → 光标」的极角，参照方向视为 0 度，与 AutoCAD 默认行为一致。
    /// </summary>
    private void BeginRotate()
    {
        const string cmd = "ROTATE";
        if (_scene == null)
        {
            _statusCursor.Text = $"{cmd}：当前没有打开的图纸";
            return;
        }
        if (_canvas.SelectionCount == 0)
        {
            _statusCursor.Text = $"{cmd}：请先选择对象";
            return;
        }

        var targets = new List<DwgEntity>();
        int locked = 0, unsupported = 0;
        foreach (var e in _canvas.SelectedEntities)
        {
            if (!_scene.IsEditable(e)) { locked++; continue; }
            if (!EntityRotate.CanRotate(e)) { unsupported++; continue; }
            targets.Add(e);
        }

        if (targets.Count == 0)
        {
            _statusCursor.Text = locked > 0
                ? $"{cmd}：{locked} 个对象位于锁定层，不可旋转"
                : $"{cmd}：选中的 {unsupported} 个对象类型暂不支持旋转";
            return;
        }

        _rotateTargets = targets;
        _rotateLocked = locked;
        _rotateUnsupported = unsupported;

        _btnMeasure.Checked = false;   // 取点语义互斥
        _canvas.MoveActive = false;    // 平移与旋转不能同时吃左键
        _canvas.ScaleActive = false;
        _canvas.OffsetActive = false;
        _canvas.MirrorActive = false;
        _canvas.RotateActive = true;
        _statusCursor.Text = $"{cmd}：指定基点（{targets.Count} 个对象"
            + (unsupported > 0 ? $"，{unsupported} 个类型不支持已跳过" : "")
            + (locked > 0 ? $"，{locked} 个锁定已跳过" : "")
            + "；定基点后可直接输入角度（度）；Esc 取消）";
    }

    private void CompleteRotate(Vec2 basePoint, double angle)
    {
        var targets = _rotateTargets;
        int locked = _rotateLocked;
        int unsupported = _rotateUnsupported;
        _rotateTargets = null;
        _rotateLocked = 0;
        _rotateUnsupported = 0;

        if (_scene == null || targets is not { Count: > 0 }) return;

        if (angle == 0)
        {
            _statusCursor.Text = "ROTATE：旋转角为零，未做改动";
            return;
        }

        var unit = new RotateEditUnit(basePoint.X, basePoint.Y, angle);
        foreach (var e in targets) unit.Record(e);
        if (unit.Affected.Count == 0)
        {
            _statusCursor.Text = "ROTATE：没有可旋转的对象";
            return;
        }

        unit.Apply(_scene, undo: false);
        _editHistory.Push(unit);

        var affected = unit.Affected;
        _canvas.SelectEntities(affected, false);
        _canvas.InvalidateRender();
        foreach (var e in affected) UpdateListRow(e);
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        string deg = string.Format(System.Globalization.CultureInfo.InvariantCulture, "{0:0.##}", angle * 180.0 / Math.PI);
        _statusCursor.Text = $"ROTATE：已旋转 {affected.Count} 个实体（{deg} 度，基点 "
            + string.Format(System.Globalization.CultureInfo.InvariantCulture, "{0:0.###}, {1:0.###}", basePoint.X, basePoint.Y)
            + "）"
            + (unsupported > 0 ? $"，跳过不支持 {unsupported} 个" : "")
            + (locked > 0 ? $"，跳过锁定层 {locked} 个" : "")
            + "（Ctrl+Z 可撤销）";
    }

    /// <summary>Esc 退出旋转取点：丢掉待旋转集合，避免下次点选误用旧目标。</summary>
    private void CancelRotate()
    {
        _rotateTargets = null;
        _rotateLocked = 0;
        _rotateUnsupported = 0;
        _statusCursor.Text = "ROTATE：已取消";
    }

    /// <summary>Esc 退出取点模式时由画布回调：丢掉待处理集合，避免下一次点选误用旧目标。</summary>
    private void CancelTransform()
    {
        string cmd = _transformCopy ? "COPY" : "MOVE";
        _transformCopy = false;
        _transformTargets = null;
        _transformLocked = 0;
        _transformUnsupported = 0;
        _statusCursor.Text = $"{cmd}：已取消";
    }

    /// <summary>
    /// 夹点拖动提交（AutoCAD GRIP）。几何在拖动过程中已由画布实时写回，
    /// 这里只把「旧点 → 新点」入栈并刷新受影响的视图，因此 unit 不必再 Apply 一次。
    /// </summary>
    private void OnGripCommitted(DwgEntity entity, int gripIndex, Vec2 oldPoint, Vec2 newPoint)
    {
        if (_scene == null) return;

        var unit = new GripEditUnit();
        unit.Record(entity, gripIndex, oldPoint, newPoint);
        _editHistory.Push(unit);

        UpdateListRow(entity);
        _canvas.InvalidateRender();
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        string delta = string.Format(System.Globalization.CultureInfo.InvariantCulture,
            "ΔX = {0:0.###}, ΔY = {1:0.###}", newPoint.X - oldPoint.X, newPoint.Y - oldPoint.Y);
        _statusCursor.Text = $"GRIP：已拉伸 1 处夹点（{delta}）（Ctrl+Z 可撤销）";
    }

    /// <summary>Esc 取消夹点拖动：画布已把几何还原到起点，这里只回显。</summary>
    private void OnGripCancelled()
    {
        _canvas.InvalidateRender();
        _statusCursor.Text = "GRIP：已取消";
    }

    /// <summary>夹点显示开关（AutoCAD GRIPS）。</summary>
    private void ToggleGrips()
    {
        _canvas.GripsEnabled = !_canvas.GripsEnabled;
        _statusCursor.Text = _canvas.GripsEnabled ? "GRIPS：夹点已开启" : "GRIPS：夹点已关闭";
    }

    /// <summary>换图时清栈：旧图的实体引用不能留到新图里。</summary>
    private void ResetEditHistory()
    {
        _editHistory.Clear();
        UpdateEditMenuState();
    }
}