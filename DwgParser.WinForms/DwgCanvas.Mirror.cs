// AI生成
using System.Drawing.Drawing2D;
using System.Globalization;
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 画布上的镜像取线（MIRROR）：两次左键取镜像线上的两点，第二点落定后抛出镜像请求。
/// 预览画「延长到画布边缘的镜像线」+「选中集包围盒按镜像线反射后的虚线框」，
/// 不重投影整套几何（理由同 ROTATE/SCALE：重算字形与线宽的代价远高于收益）。
/// </summary>
internal sealed partial class DwgCanvas
{
    private bool _mirrorActive;
    private Vec2? _mirrorP1;
    private Vec2? _mirrorP2;
    private SnapHit? _mirrorSnapHit;

    /// <summary>镜像线两点取齐后抛出（线起点、线终点），由主窗体执行反射。</summary>
    public event Action<Vec2, Vec2>? MirrorRequested;

    /// <summary>Esc 退出镜像模式时抛出，主窗体据此清掉待镜像集合。</summary>
    public event Action? MirrorCancelled;

    /// <summary>镜像模式开关。关闭时清空镜像线两点。</summary>
    public bool MirrorActive
    {
        get => _mirrorActive;
        set
        {
            if (_mirrorActive == value) return;
            _mirrorActive = value;
            _mirrorP1 = null;
            _mirrorP2 = null;
            _mirrorSnapHit = null;
            ApplyCanvasCursor();
            Invalidate();
        }
    }

    private bool MirrorHandleMouseDown(MouseEventArgs e)
    {
        if (!_mirrorActive || e.Button != MouseButtons.Left || _scene == null) return false;

        Vec2? p = _mirrorSnapHit?.Point ?? WorldPoint(e.X, e.Y);
        if (p is null) return false;

        if (_mirrorP1 is null)
        {
            _mirrorP1 = p;
            _mirrorP2 = p;
            _mirrorSnapHit = null;
            Invalidate();
            return true;
        }

        var lineStart = _mirrorP1.Value;
        var lineEnd = p.Value;
        ResetMirrorState();

        // 两点重合的镜像线没有方向：忽略这次落点，让用户重新取第二点
        double dx = lineEnd.X - lineStart.X, dy = lineEnd.Y - lineStart.Y;
        if (dx * dx + dy * dy <= 1e-18) return true;
        MirrorRequested?.Invoke(lineStart, lineEnd);
        return true;
    }

    private void MirrorHandleMouseMove(MouseEventArgs e)
    {
        if (!_mirrorActive || _scene == null)
        {
            _mirrorSnapHit = null;
            _mirrorP2 = null;
            return;
        }

        Vec2? world = WorldPoint(e.X, e.Y);
        _mirrorSnapHit = null;
        if (_snapEnabled && world is { } w)
        {
            double tol = SnapPixelTolerance / Math.Max(_view.Scale, 1e-9);
            _mirrorSnapHit = SnapEngine.Find(_scene, w.X, w.Y, tol, _mirrorP1);
        }
        _mirrorP2 = _mirrorSnapHit?.Point ?? world;
        Invalidate();
    }

    /// <summary>Esc：退出镜像模式。返回 true 表示事件已消费。</summary>
    private bool MirrorHandleEscape()
    {
        if (!_mirrorActive) return false;
        ResetMirrorState();
        MirrorCancelled?.Invoke();
        return true;
    }

    private void ResetMirrorState()
    {
        _mirrorActive = false;
        _mirrorP1 = null;
        _mirrorP2 = null;
        _mirrorSnapHit = null;
        ApplyCanvasCursor();
        Invalidate();
    }

    private void DrawMirrorOverlay(Graphics g)
    {
        if (!_mirrorActive) return;
        if (_mirrorSnapHit is { } snap) DrawSnapMarker(g, snap);
        if (_mirrorP1 is not { } p1) return;

        var s0 = ScreenOf(p1);
        DrawPointMarker(g, s0.X, s0.Y);

        if (_mirrorP2 is not { } p2) return;
        var s1 = ScreenOf(p2);

        double dx = p2.X - p1.X, dy = p2.Y - p1.Y;
        double len = Math.Sqrt(dx * dx + dy * dy);
        if (len <= 1e-18) return;

        // 镜像线延长到画布外：镜像的对象在线的另一侧，短线预览看不出整体效果
        double span = ClientSize.Width + ClientSize.Height;
        var far = new PointF(
            (float)(s0.X - dx / len * span),
            (float)(s0.Y + dy / len * span));
        var near = new PointF(
            (float)(s0.X + dx / len * span),
            (float)(s0.Y - dy / len * span));

        using var axis = new Pen(Color.FromArgb(220, 120, 200, 255), 1f) { DashStyle = DashStyle.Dash };
        g.DrawLine(axis, near, far);

        // 包围盒四角按镜像线反射，画出「镜像去了哪里」的轮廓
        if (SelectionWorldBounds() is { } box)
        {
            var pts = new Point[4];
            pts[0] = ScreenOf(MirrorPoint(box.MinX, box.MinY, p1, p2, len));
            pts[1] = ScreenOf(MirrorPoint(box.MaxX, box.MinY, p1, p2, len));
            pts[2] = ScreenOf(MirrorPoint(box.MaxX, box.MaxY, p1, p2, len));
            pts[3] = ScreenOf(MirrorPoint(box.MinX, box.MaxY, p1, p2, len));
            g.DrawPolygon(axis, pts);
        }

        double phi = Math.Atan2(dy, dx) * 180.0 / Math.PI;
        DrawLabel(g, s1.X + 10, s1.Y - 26, string.Format(CultureInfo.InvariantCulture,
            "MIRROR  轴线 {0:0.##} 度", phi));
    }

    /// <summary>单点关于镜像线的反射，预览与提交走同一套公式，避免预览画的和落点不一致。</summary>
    private static Vec2 MirrorPoint(double x, double y, Vec2 a, Vec2 b, double len)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        double ux = dx / len, uy = dy / len;
        double vx = x - a.X, vy = y - a.Y;

        // 沿轴向的投影分量保留，法向分量取反
        double along = vx * ux + vy * uy;
        double across = -vx * uy + vy * ux;

        return new Vec2(a.X + along * ux - across * uy, a.Y + along * uy + across * ux);
    }
}