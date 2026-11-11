// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 倒角命令（AutoCAD CHAMFER 的直线对直线分支）。
///
/// 交互取「先选中两条直线 → 再输距离」而不是 AutoCAD 的「点选第一条 → 点选第二条」：
/// 本项目现有的编辑命令都建立在选择集之上（MOVE/ROTATE/SCALE/OFFSET 皆是），
/// 复用选择集就不必为这个命令单独造一套「点选实体」的画布状态机，
/// 也顺带支持了「先选好再敲命令」这种更常见的操作习惯。
///
/// 一次倒角 = 两条直线改端点 + 新增一条倒角线，用户心里是一步，
/// 所以用 CompositeEditUnit 合成一个撤销步（撤销逆序：先删倒角线、再恢复两个端点）。
/// </summary>
internal sealed partial class MainForm
{
    private void BeginChamfer()
    {
        const string cmd = "CHAMFER";
        if (_scene == null)
        {
            _statusCursor.Text = $"{cmd}：当前没有打开的图纸";
            return;
        }

        var lines = new List<DwgEntity>(2);
        int locked = 0, other = 0;
        foreach (var e in _canvas.SelectedEntities)
        {
            if (!_scene.IsEditable(e)) { locked++; continue; }
            if (e.Kind != DwgEntityType.Line) { other++; continue; }
            lines.Add(e);
        }

        if (lines.Count != 2)
        {
            _statusCursor.Text = lines.Count > 2
                ? $"{cmd}：请只选两条直线（当前选中 {lines.Count} 条）"
                : $"{cmd}：请先选中两条直线"
                  + (other > 0 ? $"（已忽略 {other} 个非直线对象）" : "")
                  + (locked > 0 ? $"（{locked} 个锁定层对象不可编辑）" : "");
            return;
        }

        // 默认距离取两线包围盒短边的 10%：倒角大小通常与构件尺寸成比例，比固定值少改几次
        double defaultDistance = 10.0;
        var box = SelectionBounds(lines);
        if (box is { } b)
        {
            double shorter = Math.Min(b.MaxX - b.MinX, b.MaxY - b.MinY);
            if (shorter > 1e-9) defaultDistance = Math.Max(shorter * 0.1, 0.1);
        }

        using var dlg = new ChamferDialog(defaultDistance, defaultDistance);
        if (dlg.ShowDialog(this) != DialogResult.OK)
        {
            _statusCursor.Text = $"{cmd}：已取消";
            return;
        }

        double d1 = dlg.Distance1, d2 = dlg.Distance2;
        if (!EntityChamfer.TryChamfer(lines[0], lines[1], d1, d2,
                out var newA, out var newB, out var chamfer, out string reason))
        {
            _statusCursor.Text = $"{cmd}：{reason}";
            return;
        }

        var endpoints = new LineEndpointEditUnit();
        if (!endpoints.Record(lines[0], lines[0].Start, lines[0].End, newA.Start, newA.End)
            || !endpoints.Record(lines[1], lines[1].Start, lines[1].End, newB.Start, newB.End))
        {
            _statusCursor.Text = $"{cmd}：端点改写失败（对象可能已不在场景中）";
            return;
        }

        // 倒角线沿用第一条直线的图层/颜色等属性：倒角属于该构件的延续，不该跳到当前图层
        var chamferEntity = lines[0].Clone();
        chamferEntity.Start = chamfer.Start;
        chamferEntity.End = chamfer.End;

        var append = new AppendEditUnit("倒角线");
        append.Record(_scene.AllEntities.Count, chamferEntity);

        var composite = new CompositeEditUnit(string.Format(
            System.Globalization.CultureInfo.InvariantCulture,
            "倒角 {0:0.###}/{1:0.###}", d1, d2));
        composite.Add(endpoints);
        composite.Add(append);

        composite.Apply(_scene, undo: false);
        _editHistory.Push(composite);

        _canvas.SelectEntities(new List<DwgEntity> { lines[0], lines[1], chamferEntity }, false);
        RefreshEntityList(); // 新增了倒角线：结构变更，整表重建
        _canvas.InvalidateRender();
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        _statusCursor.Text = string.Format(
            System.Globalization.CultureInfo.InvariantCulture,
            "{0}：已倒角 {1:0.###} / {2:0.###}（Ctrl+Z 可撤销）", cmd, d1, d2);
    }
}