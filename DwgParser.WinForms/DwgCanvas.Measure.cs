// AI生成
using System.Drawing.Drawing2D;
using System.Globalization;
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

internal sealed partial class DwgCanvas
{
    /// <summary>捕捉容差（屏幕像素），对应 AutoCAD 的靶框半边长量级。</summary>
    private const int SnapPixelTolerance = 12;

    private readonly List<Vec2> _measurePoints = new(2);

    private Vec2? _measureCursor;
    private SnapHit? _snapHit;
    private bool _measureActive;
    private bool _snapEnabled = true;
    private string? _measureResult;
    private string? _overlayText;

    /// <summary>测量结果文本（完成两点后由 MeasureReport 抛出同一份）。</summary>
    public event EventHandler<string>? MeasureReport;

    /// <summary>测距模式开关（AutoCAD DIST 的等价入口）。关闭时清空点位与结果。</summary>
    public bool MeasureActive
    {
        get => _measureActive;
        set
        {
            if (_measureActive == value) return;
            _measureActive = value;
            _measurePoints.Clear();
            _measureResult = null;
            _snapHit = null;
            ApplyCanvasCursor();
            Invalidate();
        }
    }

    /// <summary>对象捕捉开关（AutoCAD OSNAP / F3），仅测距模式生效。</summary>
    public bool SnapEnabled
    {
        get => _snapEnabled;
        set
        {
            if (_snapEnabled == value) return;
            _snapEnabled = value;
            if (!value) _snapHit = null;
            Invalidate();
        }
    }

    private void MeasureReset()
    {
        _measurePoints.Clear();
        _measureResult = null;
        _measureCursor = null;
        _snapHit = null;
        _overlayText = null;
    }

    /// <summary>在画布左上角常驻一段度量文本（面积/周长结果），传 null 清除。</summary>
    public void SetOverlayText(string? text)
    {
        _overlayText = text;
        Invalidate();
    }

    /// <summary>测距模式下左键取点；返回 true 表示事件已被测量环节消费。</summary>
    private bool MeasureHandleMouseDown(MouseEventArgs e)
    {
        if (!_measureActive || e.Button != MouseButtons.Left) return false;
        if (_scene == null) return false;

        Vec2? p = _snapHit?.Point ?? WorldPoint(e.X, e.Y);
        if (p is null) return false;

        if (_measurePoints.Count >= 2)
        {
            _measurePoints.Clear();
            _measureResult = null;
        }
        _measurePoints.Add(p.Value);

        if (_measurePoints.Count == 2) CompleteMeasurement();
        Invalidate();
        return true;
    }

    private void CompleteMeasurement()
    {
        var p1 = _measurePoints[0];
        var p2 = _measurePoints[1];
        double dx = p2.X - p1.X, dy = p2.Y - p1.Y;
        double dist = Math.Sqrt(dx * dx + dy * dy);
        double ang = Math.Atan2(dy, dx) * 180.0 / Math.PI;
        if (ang < 0) ang += 360.0;

        _measureResult = string.Format(CultureInfo.InvariantCulture,
            "距离 = {0:0.####}   角度 = {1:0.####}°   ΔX = {2:0.####}   ΔY = {3:0.####}",
            dist, ang, dx, dy);
        MeasureReport?.Invoke(this, _measureResult);
    }

    /// <summary>测距模式下更新光标世界点与捕捉命中（每次鼠标移动调用）。</summary>
    private void MeasureHandleMouseMove(MouseEventArgs e)
    {
        if (!_measureActive || _scene == null)
        {
            _snapHit = null;
            _measureCursor = null;
            return;
        }

        Vec2? world = WorldPoint(e.X, e.Y);
        _snapHit = null;
        if (_snapEnabled && world is { } w)
        {
            double tol = SnapPixelTolerance / Math.Max(_view.Scale, 1e-9);
            // 已取第一个点时把它作为参考点：垂足 / 切点都相对该点求解
            Vec2? reference = _measurePoints.Count > 0 ? (Vec2?)_measurePoints[0] : null;
            _snapHit = SnapEngine.Find(_scene, w.X, w.Y, tol, reference);
        }
        _measureCursor = _snapHit?.Point ?? world;
    }

    /// <summary>Esc：先退点位，再退测距模式。返回 true 表示已消费。</summary>
    private bool MeasureHandleEscape()
    {
        if (!_measureActive) return false;

        if (_measurePoints.Count == 0 && _measureResult == null)
        {
            MeasureActive = false;
            return true;
        }

        _measurePoints.Clear();
        _measureResult = null;
        _snapHit = null;
        Invalidate();
        return true;
    }

    private Vec2? WorldPoint(int screenX, int screenY)
    {
        if (_scene == null) return null;
        var (wx, wy) = _view.ToWorld(screenX, screenY);
        return double.IsFinite(wx) && double.IsFinite(wy) ? new Vec2(wx, wy) : null;
    }

    private Point ScreenOf(Vec2 p)
        => new((int)Math.Round(_view.ScreenX(p.X)), (int)Math.Round(_view.ScreenY(p.Y)));

    private void DrawMeasureOverlay(Graphics g)
    {
        if (_measureActive && _snapHit is { } snap) DrawSnapMarker(g, snap);
        if (!_measureActive)
        {
            if (_overlayText != null) DrawLabel(g, 16, 40, _overlayText);
            return;
        }

        if (_measurePoints.Count >= 1)
        {
            var s0 = ScreenOf(_measurePoints[0]);
            DrawPointMarker(g, s0.X, s0.Y);
        }

        if (_measurePoints.Count == 1 && _measureCursor is { } cur)
        {
            var s0 = ScreenOf(_measurePoints[0]);
            var s1 = ScreenOf(cur);
            using var dash = new Pen(Color.FromArgb(200, 255, 200, 90), 1f) { DashStyle = DashStyle.Dash };
            g.DrawLine(dash, s0, s1);
            DrawLabel(g, s1.X + 10, s1.Y - 26, DistanceText(_measurePoints[0], cur));
            return;
        }

        if (_measurePoints.Count == 2)
        {
            var s0 = ScreenOf(_measurePoints[0]);
            var s1 = ScreenOf(_measurePoints[1]);
            using var solid = new Pen(Color.FromArgb(235, 255, 200, 90), 1.6f);
            g.DrawLine(solid, s0, s1);
            DrawPointMarker(g, s1.X, s1.Y);
            if (_measureResult != null) DrawLabel(g, s1.X + 10, s1.Y - 26, _measureResult);
            return;
        }

        if (_measureResult != null) DrawLabel(g, 16, 40, _measureResult);
    }

    /// <summary>
    /// 捕捉标记形状沿用 AutoCAD 约定：端点=方框、中点=三角、圆心=圆、象限点=菱形。
    /// </summary>
    private void DrawSnapMarker(Graphics g, SnapHit hit)
    {
        var s = ScreenOf(hit.Point);
        using var pen = new Pen(Color.FromArgb(255, 90, 230, 130), 1.6f);
        const int r = 6;

        switch (hit.Kind)
        {
            case SnapKind.Endpoint:
                g.DrawRectangle(pen, s.X - r, s.Y - r, r * 2, r * 2);
                break;
            case SnapKind.Midpoint:
                g.DrawPolygon(pen, new[]
                {
                    new Point(s.X, s.Y - r),
                    new Point(s.X - r, s.Y + r),
                    new Point(s.X + r, s.Y + r)
                });
                break;
            case SnapKind.Center:
                g.DrawEllipse(pen, s.X - r, s.Y - r, r * 2, r * 2);
                break;
            case SnapKind.Intersection:
                g.DrawLine(pen, s.X - r, s.Y - r, s.X + r, s.Y + r);
                g.DrawLine(pen, s.X - r, s.Y + r, s.X + r, s.Y - r);
                break;
            case SnapKind.Perpendicular:
                // 直角符号 ⊥：两边落在左下方 + 角内小方框
                g.DrawLine(pen, s.X - r, s.Y - r, s.X - r, s.Y + r);
                g.DrawLine(pen, s.X - r, s.Y + r, s.X + r, s.Y + r);
                g.DrawRectangle(pen, s.X - r + 2, s.Y + r - 4, 4, 4);
                break;
            case SnapKind.Tangent:
                // 圆 + 切线（AutoCAD 切点标记的简化）
                g.DrawEllipse(pen, s.X - r, s.Y - r, r * 2, r * 2);
                g.DrawLine(pen, s.X - r - 2, s.Y + r, s.X + r, s.Y - r - 2);
                break;
            default:
                g.DrawPolygon(pen, new[]
                {
                    new Point(s.X, s.Y - r),
                    new Point(s.X + r, s.Y),
                    new Point(s.X, s.Y + r),
                    new Point(s.X - r, s.Y)
                });
                break;
        }

        DrawLabel(g, s.X + 12, s.Y + 10, SnapName(hit.Kind));
    }

    private static void DrawPointMarker(Graphics g, int x, int y)
    {
        using var pen = new Pen(Color.FromArgb(240, 255, 200, 90), 1.2f);
        g.DrawLine(pen, x - 5, y, x + 5, y);
        g.DrawLine(pen, x, y - 5, x, y + 5);
    }

    private void DrawLabel(Graphics g, int x, int y, string text)
    {
        using var font = new Font(Font.FontFamily, 8.5f);
        var size = g.MeasureString(text, font);
        int w = (int)Math.Ceiling(size.Width) + 8;
        int h = (int)Math.Ceiling(size.Height) + 4;

        int maxX = Math.Max(2, ClientSize.Width - w - 2);
        int maxY = Math.Max(2, ClientSize.Height - h - 2);
        x = Math.Min(Math.Max(2, x), maxX);
        y = Math.Min(Math.Max(2, y), maxY);

        using var back = new SolidBrush(Color.FromArgb(190, 18, 18, 20));
        using var brush = new SolidBrush(Color.FromArgb(255, 255, 205, 120));
        g.FillRectangle(back, x, y, w, h);
        g.DrawString(text, font, brush, x + 4, y + 2);
    }

    private static string DistanceText(Vec2 a, Vec2 b)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        double d = Math.Sqrt(dx * dx + dy * dy);
        return string.Format(CultureInfo.InvariantCulture, "距离 = {0:0.####}", d);
    }

    private static string SnapName(SnapKind kind) => kind switch
    {
        SnapKind.Endpoint => "端点",
        SnapKind.Intersection => "交点",
        SnapKind.Midpoint => "中点",
        SnapKind.Center => "圆心",
        SnapKind.Quadrant => "象限点",
        SnapKind.Perpendicular => "垂足",
        SnapKind.Tangent => "切点",
        _ => "捕捉"
    };
}