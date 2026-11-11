// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 拉伸命令（AutoCAD STRETCH）。交互四步：窗口两点 → 位移基点 → 位移目标。
///
/// 不需要预先选择集：窗口本身就是选择（交叉语义，压到就参与），这与 CAD 一致，
/// 也避免「先选一批、再框一遍」的双重操作。
///
/// 一次拉伸可能同时产出两类改动——窗内夹点逐个位移、穿过窗口但没有窗内夹点的实体整体平移。
/// 两类都用既有单元记录（GripEditUnit / MoveEditUnit），再用 CompositeEditUnit 合成一步：
/// 撤销时整体回退，不会出现「点回位了、线没回来」的半截状态。
///
/// 只在**可见且可编辑**的实体里找候选：锁定层的对象不参与，也不必为不可见对象偷偷改几何。
/// </summary>
internal sealed partial class MainForm
{
    private void BeginStretch()
    {
        const string cmd = "STRETCH";
        if (_scene == null)
        {
            _statusCursor.Text = $"{cmd}：当前没有打开的图纸";
            return;
        }

        // 互斥：拉伸要独占画布取点，先关掉其它取点/命令模式
        _canvas.MoveActive = false;
        _canvas.BreakActive = false;
        _canvas.RotateActive = false;
        _canvas.ScaleActive = false;
        _canvas.OffsetActive = false;
        _canvas.MirrorActive = false;
        _canvas.TrimActive = false;
        _canvas.ExtendActive = false;
        _canvas.StretchActive = true;

        _statusCursor.Text = $"{cmd}：指定窗口第一角点（圈住要拉动的部位；Esc 取消）";
    }

    private void CompleteStretch(Vec2 w0, Vec2 w1, Vec2 basePoint, Vec2 target)
    {
        const string cmd = "STRETCH";
        var scene = _scene;
        if (scene is null) return;

        double dx = target.X - basePoint.X, dy = target.Y - basePoint.Y;
        if (dx == 0 && dy == 0)
        {
            _statusCursor.Text = $"{cmd}：位移为零，未做改动";
            return;
        }

        var box = EntityStretch.StretchBox.From(w0, w1);
        var candidates = new List<DwgEntity>();
        foreach (var e in scene.VisibleEntities)
            if (scene.IsEditable(e)) candidates.Add(e);

        var grips = new List<EntityStretch.GripMove>();
        var moves = new List<DwgEntity>();
        EntityStretch.BuildPlan(candidates, box, new Vec2(dx, dy), grips, moves);

        if (grips.Count == 0 && moves.Count == 0)
        {
            _statusCursor.Text = $"{cmd}：窗口内没有可拉伸的关键点，也没有穿过窗口的对象";
            return;
        }

        // 两个单元只登记、不各自动手；统一由 Composite 正序执行一次，
        // 否则先 Apply 再进 Composite 会位移两遍。
        var composite = new CompositeEditUnit($"{cmd} 拉伸");
        if (moves.Count > 0)
        {
            var moveUnit = new MoveEditUnit(dx, dy);
            foreach (var e in moves) moveUnit.Record(e);
            composite.Add(moveUnit);
        }
        if (grips.Count > 0)
        {
            var gripUnit = new GripEditUnit();
            foreach (var g in grips) gripUnit.Record(g.Entity, g.GripIndex, g.OldPoint, g.NewPoint);
            composite.Add(gripUnit);
        }

        composite.Apply(scene, undo: false);
        _editHistory.Push(composite);

        var affected = new List<DwgEntity>(grips.Count + moves.Count);
        var seen = new HashSet<DwgEntity>();
        foreach (var g in grips) if (seen.Add(g.Entity)) affected.Add(g.Entity);
        foreach (var e in moves) if (seen.Add(e)) affected.Add(e);

        _canvas.SelectEntities(affected, false);
        _canvas.InvalidateRender();
        foreach (var e in affected) UpdateListRow(e);
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        _statusCursor.Text = $"{cmd}：已拉伸 {affected.Count} 个实体"
            + $"（窗内关键点 {grips.Count} 个、整体移动 {moves.Count} 个，Ctrl+Z 可撤销）";
    }

    private void CancelStretch()
    {
        _statusCursor.Text = "STRETCH：已取消";
    }
}