// AI生成
using System.Drawing.Drawing2D;
using System.Globalization;
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 画布上的缩放取点（SCALE）：第一次左键定基点，第二次左键定比例参照点。
/// 比例 = 基点 → 光标距离 / ScaleReference。ScaleReference 由主窗体在进入命令时设为
/// 「选中集包围盒半对角线」，这样光标落在包围盒角点时 k 恰好为 1，手感接近 CAD：
/// 往外拖放大、往里拖缩小。
/// 预览画缩放后的包围盒虚线框与比例读数，不重投影整套几何（理由同 ROTATE）。
/// </summary>
internal sealed partial class DwgCanvas
{
    private bool _scaleActive;
    private Vec2? _scaleBase;
    private Vec2? _scaleCursor;
    private SnapHit? _scaleSnapHit;

    /// <summary>两点取齐后抛出（基点、比例因子 k），由主窗体执行缩放。</summary>
    public event Action<Vec2, double>? ScaleRequested;

    /// <summary>Esc 退出缩放模式时抛出，主窗体据此清掉待缩放集合。</summary>
    public event Action? ScaleCancelled;

    /// <summary>比例参照长度（图纸单位）。进入命令时由主窗体按选中集尺寸设定。</summary>
    public double ScaleReference { get; set; } = 1.0;

    /// <summary>缩放模式开关。关闭时清空基点与光标点。</summary>
    public bool ScaleActive
    {
        get => _scaleActive;
        set
        {
            if (_scaleActive == value) return;
            _scaleActive = value;
            _scaleBase = null;
            _scaleCursor = null;
            _scaleSnapHit = null;
            ApplyCanvasCursor();
            Invalidate();
        }
    }

    /// <summary>是否已取到基点：命令行输入比例时要有基准点。</summary>
    public bool ScaleHasBase => _scaleBase is not null;

    /// <summary>
    /// 用命令行输入的比例因子代替第二点。k 必须为正，与 EntityScale 的拒绝判据一致——
    /// 这里先拦一道，免得事件抛出后主窗体再报一次「未做改动」。
    /// </summary>
    public bool FinishScaleWithFactor(double k)
    {
        if (!_scaleActive || _scaleBase is not { } basePoint) return false;
        if (!double.IsFinite(k) || k <= 0) return false;

        ResetScaleState();
        if (Math.Abs(k - 1) > 1e-12) ScaleRequested?.Invoke(basePoint, k);
        return true;
    }

    private bool ScaleHandleMouseDown(MouseEventArgs e)
    {
        if (!_scaleActive || e.Button != MouseButtons.Left || _scene == null) return false;

        Vec2? p = _scaleSnapHit?.Point ?? WorldPoint(e.X, e.Y);
        if (p is null) return false;

        if (_scaleBase is null)
        {
            _scaleBase = p;
            _scaleCursor = p;
            _scaleSnapHit = null;
            Invalidate();
            return true;
        }

        var basePoint = _scaleBase.Value;
        var target = p.Value;
        double reference = Math.Max(ScaleReference, 1e-9);
        double k = Distance(basePoint, target) / reference;
        ResetScaleState();
        if (double.IsFinite(k) && k > 0 && Math.Abs(k - 1) > 1e-9)
            ScaleRequested?.Invoke(basePoint, k);
        return true;
    }

    private void ScaleHandleMouseMove(MouseEventArgs e)
    {
        if (!_scaleActive || _scene == null)
        {
            _scaleSnapHit = null;
            _scaleCursor = null;
            return;
        }

        Vec2? world = WorldPoint(e.X, e.Y);
        _scaleSnapHit = null;
        if (_snapEnabled && world is { } w)
        {
            double tol = SnapPixelTolerance / Math.Max(_view.Scale, 1e-9);
            _scaleSnapHit = SnapEngine.Find(_scene, w.X, w.Y, tol, _scaleBase);
        }
        _scaleCursor = _scaleSnapHit?.Point ?? world;
        Invalidate();
    }

    /// <summary>Esc：退出缩放模式。返回 true 表示事件已消费。</summary>
    private bool ScaleHandleEscape()
    {
        if (!_scaleActive) return false;
        ResetScaleState();
        ScaleCancelled?.Invoke();
        return true;
    }

    private void ResetScaleState()
    {
        _scaleActive = false;
        _scaleBase = null;
        _scaleCursor = null;
        _scaleSnapHit = null;
        ApplyCanvasCursor();
        Invalidate();
    }

    private void DrawScaleOverlay(Graphics g)
    {
        if (!_scaleActive) return;
        if (_scaleSnapHit is { } snap) DrawSnapMarker(g, snap);
        if (_scaleBase is not { } basePoint) return;

        var s0 = ScreenOf(basePoint);
        DrawPointMarker(g, s0.X, s0.Y);

        if (_scaleCursor is not { } cur) return;
        var s1 = ScreenOf(cur);
        using var dash = new Pen(Color.FromArgb(200, 120, 200, 255), 1f) { DashStyle = DashStyle.Dash };
        g.DrawLine(dash, s0, s1);

        double reference = Math.Max(ScaleReference, 1e-9);
        double k = Distance(basePoint, cur) / reference;

        if (SelectionWorldBounds() is { } box)
        {
            // 以基点为原点把包围盒四角按 k 缩放，画出缩放后的轮廓
            var pts = new Point[4];
            pts[0] = ScreenOf(Scaled(box.MinX, box.MinY, basePoint, k));
            pts[1] = ScreenOf(Scaled(box.MaxX, box.MinY, basePoint, k));
            pts[2] = ScreenOf(Scaled(box.MaxX, box.MaxY, basePoint, k));
            pts[3] = ScreenOf(Scaled(box.MinX, box.MaxY, basePoint, k));
            g.DrawPolygon(dash, pts);
        }

        DrawLabel(g, s1.X + 10, s1.Y - 26, string.Format(CultureInfo.InvariantCulture,
            "SCALE  k = {0:0.###}", k));
    }

    /// <summary>选中集的联合世界包围盒；没有有效包围盒时返回 null（预览就不画框）。</summary>
    private Bounds2? SelectionWorldBounds()
    {
        if (_scene == null || _selected.Count == 0) return null;

        double minX = double.MaxValue, minY = double.MaxValue;
        double maxX = double.MinValue, maxY = double.MinValue;
        bool any = false;
        foreach (var e in _selected)
        {
            var b = _scene.BoundsOf(e);
            if (!b.IsFinite) continue;
            any = true;
            minX = Math.Min(minX, b.MinX);
            minY = Math.Min(minY, b.MinY);
            maxX = Math.Max(maxX, b.MaxX);
            maxY = Math.Max(maxY, b.MaxY);
        }
        return any ? new Bounds2(minX, minY, maxX, maxY) : null;
    }

    private static Vec2 Scaled(double x, double y, Vec2 b, double k)
        => new(b.X + (x - b.X) * k, b.Y + (y - b.Y) * k);
}