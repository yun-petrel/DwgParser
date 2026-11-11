// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 圆角命令（AutoCAD FILLET 的直线对直线分支）。交互与倒角一致：先选两条直线、再输半径。
///
/// 一次圆角 = 两条直线改端点 + 新增一段相切弧，用户心里是一步，
/// 因此同样用 CompositeEditUnit 合成单个撤销步（撤销逆序：先删弧、再恢复端点）。
/// 弧沿用第一条直线的图层与颜色：圆角是构件的延续，不该跳到当前图层。
/// </summary>
internal sealed partial class MainForm
{
    private void BeginFillet()
    {
        const string cmd = "FILLET";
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

        // 默认半径取两线包围盒短边的 10%，与倒角同一套估计
        double defaultRadius = 10.0;
        var box = SelectionBounds(lines);
        if (box is { } b)
        {
            double shorter = Math.Min(b.MaxX - b.MinX, b.MaxY - b.MinY);
            if (shorter > 1e-9) defaultRadius = Math.Max(shorter * 0.1, 0.1);
        }

        using var dlg = new FilletDialog(defaultRadius);
        if (dlg.ShowDialog(this) != DialogResult.OK)
        {
            _statusCursor.Text = $"{cmd}：已取消";
            return;
        }

        double radius = dlg.Radius;
        if (!EntityFillet.TryFillet(lines[0], lines[1], radius,
                out var newA, out var newB, out var arcData, out string reason))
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

        var arc = new DwgEntity
        {
            Kind = DwgEntityType.Arc,
            Center = arcData.Center,
            Radius = arcData.Radius,
            StartAngle = arcData.StartAngle,
            EndAngle = arcData.EndAngle,
            ColorIndex = lines[0].ColorIndex,
            LayerHandle = lines[0].LayerHandle
        };

        var append = new AppendEditUnit("圆角弧");
        append.Record(_scene.AllEntities.Count, arc);

        var composite = new CompositeEditUnit(string.Format(
            System.Globalization.CultureInfo.InvariantCulture, "圆角 R={0:0.###}", radius));
        composite.Add(endpoints);
        composite.Add(append);

        composite.Apply(_scene, undo: false);
        _editHistory.Push(composite);

        _canvas.SelectEntities(new List<DwgEntity> { lines[0], lines[1], arc }, false);
        RefreshEntityList(); // 新增了弧：结构变更，整表重建
        _canvas.InvalidateRender();
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        _statusCursor.Text = string.Format(
            System.Globalization.CultureInfo.InvariantCulture,
            "{0}：已圆角 R={1:0.###}（Ctrl+Z 可撤销）", cmd, radius);
    }
}