// AI生成
using System.Drawing.Drawing2D;
using DwgParser.Core.Objects;
using DwgParser.Core.Render;

namespace DwgParser.WinForms;

/// <summary>
/// 画布上的半径 / 直径标注取点（DIMRADIUS / DIMDIAMETER）。
///
/// 与三点取点的标注不同，这里要先选「标谁」：第一次单击必须命中圆或圆弧，
/// 第二次单击才定尺寸线位置。因此单独一个分片，而不是往 <see cref="DrawKind"/> 里塞——
/// DrawKind 的通道假定点与点之间没有目标语义，混进去会让预览不知道半径从哪来。
///
/// 圆弧目标做扫角夹取：取点方向落在弧外时，箭头夹到最近的弧端点，
/// 避免尺寸线指向一段并不存在的弧。
/// </summary>
internal sealed partial class DwgCanvas
{
    private bool _radialActive;
    private bool _radialDiametric;
    private DwgEntity? _radialTarget;
    private Vec2? _radialCursor;
    private DwgEntity? _radialHover;

    /// <summary>第二次取点完成时抛出（目标实体、尺寸线位置、是否直径）。</summary>
    public event Action<DwgEntity, Vec2, bool>? RadialDimRequested;

    /// <summary>Esc 退出时抛出。</summary>
    public event Action? RadialDimCancelled;

    /// <summary>半径/直径标注模式开关。关闭时清空目标与光标点。</summary>
    public bool RadialActive
    {
        get => _radialActive;
        set
        {
            if (_radialActive == value) return;
            _radialActive = value;
            _radialTarget = null;
            _radialCursor = null;
            _radialHover = null;
            ApplyCanvasCursor();
            Invalidate();
        }
    }

    /// <summary>本次是直径（true）还是半径（false）。在 Begin 时由主窗体设定。</summary>
    public bool RadialDiametric
    {
        get => _radialDiametric;
        set => _radialDiametric = value;
    }

    /// <summary>目标是否可标：圆与圆弧有确定圆心与半径；其它族一律不接。</summary>
    public static bool CanDimensionRadial(DwgEntity entity) => entity.Kind is
        DwgEntityType.Circle or DwgEntityType.Arc;

    private bool RadialHandleMouseDown(MouseEventArgs e)
    {
        if (!_radialActive || e.Button != MouseButtons.Left || _scene == null) return false;

        Vec2? world = WorldPoint(e.X, e.Y);
        if (world is not { } w) return false;

        if (_radialTarget is null)
        {
            double tol = PickTolerancePx / Math.Max(_view.Scale, 1e-9);
            var hit = EntityHitTest.Pick(_scene, w.X, w.Y, tol);
            if (hit is null) return true;                       // 点空白：消费事件，保持等目标
            if (!CanDimensionRadial(hit)) return true;           // 选了不可标的族：不做半成品
            _radialTarget = hit;
            _radialCursor = w;
            Invalidate();
            return true;
        }

        RadialDimRequested?.Invoke(_radialTarget, w, _radialDiametric);
        _radialTarget = null;                                    // 模式保持，可继续标下一个
        _radialCursor = w;
        Invalidate();
        return true;
    }

    private void RadialHandleMouseMove(MouseEventArgs e)
    {
        if (!_radialActive || _scene == null)
        {
            _radialCursor = null;
            _radialHover = null;
            return;
        }

        Vec2? world = WorldPoint(e.X, e.Y);
        _radialCursor = world;
        _radialHover = null;
        if (world is { } w)
        {
            double tol = PickTolerancePx / Math.Max(_view.Scale, 1e-9);
            _radialHover = EntityHitTest.Pick(_scene, w.X, w.Y, tol);
        }
        Invalidate();
    }

    private bool RadialHandleEscape()
    {
        if (!_radialActive) return false;
        _radialActive = false;
        _radialTarget = null;
        _radialCursor = null;
        _radialHover = null;
        ApplyCanvasCursor();
        Invalidate();
        RadialDimCancelled?.Invoke();
        return true;
    }

    /// <summary>
    /// 尺寸线方向：取点相对圆心的方位；圆弧目标把方位夹到实际扫角内
    /// （只夹圆弧，圆全周都成立）。
    /// </summary>
    internal static Vec2 RadialDirection(DwgEntity target, Vec2 pick)
    {
        double dx = pick.X - target.Center.X;
        double dy = pick.Y - target.Center.Y;
        double len = Math.Sqrt(dx * dx + dy * dy);
        if (len < 1e-9) return new Vec2(1, 0);
        var unit = new Vec2(dx / len, dy / len);
        if (target.Kind != DwgEntityType.Arc) return unit;

        double ang = Math.Atan2(dy, dx);
        double start = target.StartAngle;
        double sweep = Norm(target.EndAngle - start);
        double rel = Norm(ang - start);
        if (rel <= sweep + 1e-9) return unit;

        // 弧外：夹到最近端点（rel 与 sweep 都在 [0,2π)，取绕行距离较短的一侧）
        double toStart = Math.Min(rel, Norm(-rel));
        double toEnd = Math.Min(Norm(rel - sweep), Norm(sweep - rel));
        double a = toStart <= toEnd ? start : start + sweep;
        return new Vec2(Math.Cos(a), Math.Sin(a));
    }

    private static double Norm(double a)
    {
        const double t = Math.PI * 2;
        a %= t;
        return a < 0 ? a + t : a;
    }

    private void DrawRadialOverlay(Graphics g)
    {
        if (!_radialActive) return;
        if (_radialCursor is not { } cur) return;

        var s = ScreenOf(cur);
        DrawPointMarker(g, s.X, s.Y);

        string cmd = _radialDiametric ? "DIMDIAMETER" : "DIMRADIUS";
        var target = _radialTarget;

        if (target is null)
        {
            var hover = _radialHover;
            string hint = hover is { } h && CanDimensionRadial(h)
                ? $"{cmd}  点击选中该{(h.Kind == DwgEntityType.Circle ? "圆" : "圆弧")}"
                : hover is null
                    ? $"{cmd}  请点击圆或圆弧"
                    : $"{cmd}  {hover.Kind} 不能标半径";
            using var box = new Pen(Color.FromArgb(200, 130, 190, 255), 1f) { DashStyle = DashStyle.Dot };
            g.DrawRectangle(box, s.X - 6, s.Y - 6, 12, 12);
            DrawLabel(g, s.X + 12, s.Y - 26, hint);
            return;
        }

        // 目标已选：高亮目标圆/弧，并按真实构建 + 真实渲染预览
        using (var hi = new Pen(Color.FromArgb(180, 255, 200, 120), 2f) { DashStyle = DashStyle.Dash })
        {
            float rPx = (float)(target.Radius * _view.Scale);
            if (rPx > 0.5f)
            {
                var c = ScreenOf(target.Center);
                g.DrawEllipse(hi, c.X - rPx, c.Y - rPx, rPx * 2, rPx * 2);
            }
        }

        var dir = RadialDirection(target, cur);
        var at = new Vec2(target.Center.X + dir.X * target.Radius,
                          target.Center.Y + dir.Y * target.Radius);
        if (!DimensionRadialBuilder.TryBuild(target.Center, target.Radius, at, _radialDiametric,
                out var dim, out _) || dim is null) return;
        if (DimensionRenderer.Plan(dim) is not { } shape) return;

        using var pen = new Pen(Color.FromArgb(210, 150, 210, 255), 1f) { DashStyle = DashStyle.Dash };
        foreach (var (a, b) in shape.Lines) g.DrawLine(pen, ScreenOf(a), ScreenOf(b));
        DrawLabel(g, s.X + 10, s.Y - 24, shape.Text);
    }
}