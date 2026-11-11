// AI生成
using System.Drawing.Drawing2D;
using System.Globalization;
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 画布上的拉伸四点交互（STRETCH）：两点点出窗口矩形（交叉语义，压到就参与），
/// 再两点给位移（基点 + 目标），四点齐了才抛一次事件。
///
/// 与 MOVE 的两点取点相比多了「窗口」这一层，所以这里不是沿用 MoveActive 而是单独一套状态：
/// 窗口还没定完时不能收位移点，两类点的含义完全不同，混在一个计数器里最容易出错。
/// 窗口阶段画出虚线矩形（画完全程可见，方便边点边确认圈住了哪些部位），
/// 位移阶段沿用 MOVE 的「基点标记 + 橡皮筋 + Δ 读数」。
/// </summary>
internal sealed partial class DwgCanvas
{
    private bool _stretchActive;
    private readonly List<Vec2> _stretchPoints = new(4);
    private Vec2? _stretchCursor;
    private SnapHit? _stretchSnapHit;

    /// <summary>四点齐后抛出：窗口两点 + 基点 + 位移目标，由主窗体执行拉伸。</summary>
    public event Action<Vec2, Vec2, Vec2, Vec2>? StretchRequested;

    /// <summary>Esc 退出拉伸模式时抛出。</summary>
    public event Action? StretchCancelled;

    /// <summary>拉伸模式开关。关闭时清空已取点。</summary>
    public bool StretchActive
    {
        get => _stretchActive;
        set
        {
            if (_stretchActive == value) return;
            _stretchActive = value;
            _stretchPoints.Clear();
            _stretchCursor = null;
            _stretchSnapHit = null;
            ApplyCanvasCursor();
            Invalidate();
        }
    }

    /// <summary>当前进行到第几步（0 窗口首点、1 窗口对角、2 基点、3 位移目标），供主窗体写提示。</summary>
    public int StretchStep => _stretchPoints.Count;

    private bool StretchHandleMouseDown(MouseEventArgs e)
    {
        if (!_stretchActive || e.Button != MouseButtons.Left || _scene == null) return false;

        Vec2? p = _stretchSnapHit?.Point ?? WorldPoint(e.X, e.Y);
        if (p is null) return false;

        var point = p.Value;
        if (_stretchPoints.Count > 0 && point == _stretchPoints[^1]) return true; // 同点重复点击：不收

        _stretchPoints.Add(point);
        _stretchCursor = point;
        _stretchSnapHit = null;

        if (_stretchPoints.Count < 4)
        {
            Invalidate();
            return true;
        }

        var w0 = _stretchPoints[0];
        var w1 = _stretchPoints[1];
        var basePoint = _stretchPoints[2];
        var target = _stretchPoints[3];
        ResetStretchState();
        StretchRequested?.Invoke(w0, w1, basePoint, target);
        return true;
    }

    private void StretchHandleMouseMove(MouseEventArgs e)
    {
        if (!_stretchActive || _scene == null)
        {
            _stretchSnapHit = null;
            _stretchCursor = null;
            return;
        }

        Vec2? world = WorldPoint(e.X, e.Y);
        _stretchSnapHit = null;
        if (_snapEnabled && world is { } w)
        {
            double tol = SnapPixelTolerance / Math.Max(_view.Scale, 1e-9);
            Vec2? reference = _stretchPoints.Count > 0 ? _stretchPoints[^1] : null;
            _stretchSnapHit = SnapEngine.Find(_scene, w.X, w.Y, tol, reference);
        }
        _stretchCursor = _stretchSnapHit?.Point ?? world;
        Invalidate();
    }

    /// <summary>Esc：退出拉伸模式。返回 true 表示事件已消费。</summary>
    private bool StretchHandleEscape()
    {
        if (!_stretchActive) return false;
        ResetStretchState();
        StretchCancelled?.Invoke();
        return true;
    }

    private void ResetStretchState()
    {
        _stretchActive = false;
        _stretchPoints.Clear();
        _stretchCursor = null;
        _stretchSnapHit = null;
        ApplyCanvasCursor();
        Invalidate();
    }

    private void DrawStretchOverlay(Graphics g)
    {
        if (!_stretchActive) return;
        if (_stretchSnapHit is { } snap) DrawSnapMarker(g, snap);

        // 窗口：两个角点定了才画；第三、四点期间保持可见，便于确认圈住的范围
        if (_stretchPoints.Count >= 2)
        {
            var a = ScreenOf(_stretchPoints[0]);
            var b = ScreenOf(_stretchPoints[1]);
            int x0 = Math.Min(a.X, b.X), y0 = Math.Min(a.Y, b.Y);
            int w = Math.Abs(a.X - b.X), h = Math.Abs(a.Y - b.Y);
            using var box = new Pen(Color.FromArgb(180, 255, 200, 120), 1f) { DashStyle = DashStyle.Dash };
            g.DrawRectangle(box, x0, y0, w, h);
        }
        else if (_stretchPoints.Count == 1 && _stretchCursor is { } c0)
        {
            var a = ScreenOf(_stretchPoints[0]);
            var b = ScreenOf(c0);
            using var box = new Pen(Color.FromArgb(120, 255, 200, 120), 1f) { DashStyle = DashStyle.Dot };
            g.DrawRectangle(box, Math.Min(a.X, b.X), Math.Min(a.Y, b.Y),
                Math.Abs(a.X - b.X), Math.Abs(a.Y - b.Y));
        }

        if (_stretchPoints.Count < 3) return;

        var basePoint = _stretchPoints[2];
        var s0 = ScreenOf(basePoint);
        DrawPointMarker(g, s0.X, s0.Y);

        if (_stretchCursor is not { } cur) return;
        var s1 = ScreenOf(cur);
        using var dash = new Pen(Color.FromArgb(200, 255, 160, 120), 1f) { DashStyle = DashStyle.Dash };
        g.DrawLine(dash, s0, s1);
        DrawLabel(g, s1.X + 10, s1.Y - 26, string.Format(CultureInfo.InvariantCulture,
            "STRETCH  ΔX = {0:0.###}  ΔY = {1:0.###}", cur.X - basePoint.X, cur.Y - basePoint.Y));
    }
}