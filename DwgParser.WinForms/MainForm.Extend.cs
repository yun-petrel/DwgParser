// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 延伸命令（AutoCAD EXTEND 的直线/圆弧分支）。
///
/// 交互与 TRIM 同构：先定边界集（有选中集用选中集，否则全部可见可编辑对象），
/// 再单击目标——**点在哪一头就往哪一头长**，一次单击只延伸一次，模式保持可连续操作，Esc 退出。
///
/// 与 TRIM 共用同一套边界折线化口径，所以两条命令对同一条边界给出的交点一致；
/// 差异只在几何方向：TRIM 在框架内删一段，EXTEND 把端点推到框架外最近的交点。
///
/// 撤销走端点/角度快照：直线用 LineEndpointEditUnit（存旧/新端点），
/// 圆弧用 ArcAngleEditUnit（存旧/新起止角）——延伸只改扫角，圆心与半径不动。
/// </summary>
internal sealed partial class MainForm
{
    /// <summary>进入延伸模式时定下的边界集；Esc 时清空。</summary>
    private List<DwgEntity>? _extendBoundaries;

    private void BeginExtend()
    {
        const string cmd = "EXTEND";
        if (_scene == null)
        {
            _statusCursor.Text = $"{cmd}：当前没有打开的图纸";
            return;
        }

        var scene = _scene;
        var boundaries = new List<DwgEntity>();
        bool fromSelection = _canvas.SelectionCount > 0;

        if (fromSelection)
        {
            int skipped = 0;
            foreach (var e in _canvas.SelectedEntities)
            {
                if (!scene.IsEditable(e) || !EntityTrim.CanBeBoundary(e)) { skipped++; continue; }
                boundaries.Add(e);
            }
            if (boundaries.Count == 0)
            {
                _statusCursor.Text = $"{cmd}：选中的 {skipped} 个对象都不能作为延伸边界"
                    + "（需为直线/多段线/圆/圆弧/椭圆）";
                return;
            }
        }
        else
        {
            foreach (var e in scene.VisibleEntities)
                if (scene.IsEditable(e) && EntityTrim.CanBeBoundary(e)) boundaries.Add(e);

            if (boundaries.Count == 0)
            {
                _statusCursor.Text = $"{cmd}：图上没有可用作延伸边界的对象";
                return;
            }
        }

        _extendBoundaries = boundaries;
        _canvas.MoveActive = false;
        _canvas.BreakActive = false;
        _canvas.RotateActive = false;
        _canvas.ScaleActive = false;
        _canvas.OffsetActive = false;
        _canvas.MirrorActive = false;
        _canvas.TrimActive = false;
        _canvas.ExtendActive = true;

        _statusCursor.Text = fromSelection
            ? $"{cmd}：边界 {boundaries.Count} 个（来自选中集），点击要延伸的一端；Esc 退出"
            : $"{cmd}：边界为全部可见对象（{boundaries.Count} 个），点击要延伸的一端；Esc 退出";
    }

    /// <summary>单击命中目标：把它延伸到最近的边界；模式保持，可连续延伸。</summary>
    private void CompleteExtend(DwgEntity target, Vec2 pick)
    {
        const string cmd = "EXTEND";
        var scene = _scene;
        var boundaries = _extendBoundaries;
        if (scene is null || boundaries is null) return;

        if (!scene.IsEditable(target))
        {
            _statusCursor.Text = $"{cmd}：该对象位于锁定层，不可延伸";
            return;
        }

        if (!EntityExtend.TryExtend(target, pick, boundaries, out var outcome, out string reason))
        {
            _statusCursor.Text = $"{cmd}：{reason}";
            return;
        }

        EditUnit unit;
        if (target.Kind == DwgEntityType.Line)
        {
            var oldStart = target.Start;
            var oldEnd = target.End;
            var newStart = outcome.AtStart ? outcome.Point : oldStart;
            var newEnd = outcome.AtStart ? oldEnd : outcome.Point;

            var lineUnit = new LineEndpointEditUnit();
            if (!lineUnit.Record(target, oldStart, oldEnd, newStart, newEnd))
            {
                _statusCursor.Text = $"{cmd}：目标类型与延伸结果不匹配，未做改动";
                return;
            }
            unit = lineUnit;
        }
        else if (target.Kind is DwgEntityType.LwPolyline or DwgEntityType.Polyline2D)
        {
            int vi = outcome.VertexIndex;
            if (vi < 0 || vi >= target.Points.Count)
            {
                _statusCursor.Text = $"{cmd}：目标类型与延伸结果不匹配，未做改动";
                return;
            }

            var oldPoint = target.Points[vi];
            int bi = outcome.BulgeIndex;
            double oldBulge = bi >= 0 && bi < target.Bulges.Count ? target.Bulges[bi] : 0.0;
            double newBulge = double.IsNaN(outcome.Bulge) ? oldBulge : outcome.Bulge;

            var polyUnit = new PolyVertexEditUnit();
            if (!polyUnit.Record(target, vi, oldPoint, outcome.Point, bi, oldBulge, newBulge))
            {
                _statusCursor.Text = $"{cmd}：目标类型与延伸结果不匹配，未做改动";
                return;
            }
            unit = polyUnit;
        }
        else
        {
            double oldStart = target.StartAngle, oldEnd = target.EndAngle;
            double newStart = outcome.AtStart ? outcome.Angle : oldStart;
            double newEnd = outcome.AtStart ? oldEnd : outcome.Angle;

            var arcUnit = new ArcAngleEditUnit();
            if (!arcUnit.Record(target, oldStart, oldEnd, newStart, newEnd))
            {
                _statusCursor.Text = $"{cmd}：目标类型与延伸结果不匹配，未做改动";
                return;
            }
            unit = arcUnit;
        }

        unit.Apply(scene, undo: false);
        _editHistory.Push(unit);

        _canvas.SelectEntities(new List<DwgEntity> { target }, false);
        _canvas.InvalidateRender();
        UpdateListRow(target);
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        _statusCursor.Text = string.Format(System.Globalization.CultureInfo.InvariantCulture,
            "{0}：已延伸到边界（改{1}端，Ctrl+Z 可撤销；继续点击或 Esc 退出）",
            cmd, outcome.AtStart ? "起点" : "终点");
    }

    private void CancelExtend()
    {
        _extendBoundaries = null;
        _statusCursor.Text = "EXTEND：已退出延伸";
    }
}