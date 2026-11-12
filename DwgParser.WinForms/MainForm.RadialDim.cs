// AI生成
using DwgParser.Core.Objects;
using DwgParser.Core.Render;

namespace DwgParser.WinForms;

/// <summary>
/// 半径 / 直径标注命令（DIMRADIUS / DIMDIAMETER）。
///
/// 分工与其它编辑命令一致：画布只负责「点谁、尺寸线放哪」，主窗体负责读目标几何、
/// 造标注实体、入场景与撤销栈。目标几何（圆心/半径/扫角）始终取自实体本身，
/// 不从鼠标点反推——否则标注值与图上实际圆对不上。
///
/// 创建后模式保持，与 AutoCAD 连续标多个圆的手感一致；Esc 退出。
/// </summary>
internal sealed partial class MainForm
{
    private void BeginRadialDim(bool diametric)
    {
        string cmd = diametric ? "DIMDIAMETER" : "DIMRADIUS";
        if (_scene == null)
        {
            _statusCursor.Text = $"{cmd}：当前没有打开的图纸";
            return;
        }

        _canvas.MeasureActive = false;   // 取点语义互斥
        _canvas.MoveActive = false;
        _canvas.BreakActive = false;
        _canvas.RotateActive = false;
        _canvas.ScaleActive = false;
        _canvas.OffsetActive = false;
        _canvas.MirrorActive = false;
        _canvas.TrimActive = false;
        _canvas.ExtendActive = false;
        _canvas.EndDraw();

        _canvas.RadialDiametric = diametric;
        _canvas.RadialActive = true;

        _statusCursor.Text = $"{cmd}：点击要标注的圆或圆弧（Esc 取消）";
    }

    /// <summary>画布第二次取点完成：按目标真实几何造标注并入撤销栈。</summary>
    private void CompleteRadialDim(DwgEntity target, Vec2 pick, bool diametric)
    {
        string cmd = diametric ? "DIMDIAMETER" : "DIMRADIUS";
        if (_scene is null) return;

        if (!_scene.IsEditable(target))
        {
            _statusCursor.Text = $"{cmd}：该对象位于锁定层，不可标注";
            return;
        }

        if (!DwgCanvas.CanDimensionRadial(target))
        {
            _statusCursor.Text = $"{cmd}：只能标注圆或圆弧";
            return;
        }

        // 尺寸线方向由取点方位定；圆弧会把方位夹到实际扫角内
        var dir = DwgCanvas.RadialDirection(target, pick);
        var at = new Vec2(target.Center.X + dir.X * target.Radius,
                          target.Center.Y + dir.Y * target.Radius);

        if (!DimensionRadialBuilder.TryBuild(target.Center, target.Radius, at, diametric,
                out var dim, out string reason) || dim is null)
        {
            _statusCursor.Text = $"{cmd}：{reason}，未创建";
            return;
        }

        dim.ColorIndex = 256;               // ByLayer
        dim.LayerHandle = DefaultLayerHandle();

        var unit = new AppendEditUnit(cmd);
        unit.Record(_scene.AllEntities.Count, dim);
        unit.Apply(_scene, undo: false);
        _editHistory.Push(unit);

        _canvas.SelectEntities(new List<DwgEntity> { dim }, false);
        RefreshEntityList();
        _canvas.InvalidateRender();
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        _statusCursor.Text = string.Format(System.Globalization.CultureInfo.InvariantCulture,
            "{0}：已创建 1 个标注（{1}{2:0.###}，Ctrl+Z 可撤销；继续点击圆或圆弧，Esc 退出）",
            cmd, diametric ? "Ø" : "R", dim.Measurement);
    }

    private void CancelRadialDim()
    {
        string cmd = _canvas.RadialDiametric ? "DIMDIAMETER" : "DIMRADIUS";
        _statusCursor.Text = $"{cmd}：已退出标注";
    }
}