// AI生成
using System.Drawing.Drawing2D;
using System.Globalization;
using DwgParser.Core.Objects;
using DwgParser.Core.Render;

namespace DwgParser.WinForms;

internal enum DrawKind { Line, Circle, Arc, Rect, Pline, DimLinear, DimAligned, DimAngular, DimOrdinate, DimAngular2 }

/// <summary>
/// 三点弧的几何解算。绘图与拖动预览共用同一套解算，避免"预览画出来的弧"与"落点建出来的弧"不一致。
/// </summary>
internal static class ArcMath
{
    internal readonly record struct Arc3(double Cx, double Cy, double Radius, double StartAngle, double EndAngle);

    /// <summary>
    /// 三点定圆（两条垂直平分线求交），并按 CCW 从起点经中点走到终点。
    /// DWG 的弧一律逆时针存储，若中点落在反向路径上就把起止角互换。
    /// 三点共线（分母趋零）返回 null——没有唯一圆。
    /// </summary>
    public static Arc3? TrySolve(Vec2 p0, Vec2 p1, Vec2 p2)
    {
        double ax = p0.X, ay = p0.Y, bx = p1.X, by = p1.Y, cx = p2.X, cy = p2.Y;
        double d = 2 * (ax * (by - cy) + bx * (cy - ay) + cx * (ay - by));
        if (Math.Abs(d) < 1e-9) return null;

        double a2 = ax * ax + ay * ay, b2 = bx * bx + by * by, c2 = cx * cx + cy * cy;
        double ux = (a2 * (by - cy) + b2 * (cy - ay) + c2 * (ay - by)) / d;
        double uy = (a2 * (cx - bx) + b2 * (ax - cx) + c2 * (bx - ax)) / d;
        double r = Math.Sqrt((ax - ux) * (ax - ux) + (ay - uy) * (ay - uy));
        if (!double.IsFinite(r) || r <= 0) return null;

        double a0 = Math.Atan2(p0.Y - uy, p0.X - ux);
        double am = Math.Atan2(p1.Y - uy, p1.X - ux);
        double ae = Math.Atan2(p2.Y - uy, p2.X - ux);

        if (Norm(am - a0) > Norm(ae - a0)) (a0, ae) = (ae, a0); // 中点不在正向路径上 → 反向取弧

        double start = Norm(a0);
        double end = Norm(ae);
        if (end <= start) end += Math.PI * 2;
        return new Arc3(ux, uy, r, start, end);
    }

    private static double Norm(double a)
    {
        const double t = Math.PI * 2;
        a %= t;
        return a < 0 ? a + t : a;
    }
}

/// <summary>
/// 画布上的绘图交互（LINE / CIRCLE / ARC）。取点 → 预览 → 落点抛 <see cref="DrawCompleted"/>，
/// 由主窗体构造实体、入场景、入撤销栈——画布不持有"当前图层"之类的图纸状态，只管取点。
///
/// LINE 与另外两种的差别：画完一段不退出，把终点当作下一段起点继续（AutoCAD 行为），
/// Enter / Esc / 右键才结束；CIRCLE、ARC 一次成型即退出。
/// </summary>
internal sealed partial class DwgCanvas
{
    private DrawKind? _drawKind;
    private readonly List<Vec2> _drawPoints = new();
    private Vec2? _drawCursor;
    private SnapHit? _drawSnap;

    /// <summary>一次取点完成后抛出（模式、点列），由主窗体建实体。</summary>
    public event Action<DrawKind, IReadOnlyList<Vec2>>? DrawCompleted;

    /// <summary>Esc/Enter 退出绘制模式时抛出。</summary>
    public event Action<DrawKind>? DrawCancelled;

    public bool DrawActive => _drawKind is not null;

    public DrawKind? ActiveDrawKind => _drawKind;

    public void BeginDraw(DrawKind kind)
    {
        _drawKind = kind;
        _drawPoints.Clear();
        _drawCursor = null;
        _drawSnap = null;
        ApplyCanvasCursor();
        Invalidate();
    }

    /// <summary>无条件退出绘制模式（换图、改走其它命令时用，不抛事件）。</summary>
    public void EndDraw()
    {
        if (_drawKind is null) return;
        _drawKind = null;
        _drawPoints.Clear();
        _drawCursor = null;
        _drawSnap = null;
        ApplyCanvasCursor();
        Invalidate();
    }

    private int DrawPointsNeeded => _drawKind switch
    {
        DrawKind.Line or DrawKind.Circle or DrawKind.Rect => 2,
        DrawKind.Arc or DrawKind.DimLinear or DrawKind.DimAligned => 3,
        // 坐标标注三点：基准点 → 被标点 → 引线端点
        DrawKind.DimOrdinate => 3,
        // 角度标注四点：顶点 → 第一条边端点 → 第二条边端点 → 标注弧位置
        DrawKind.DimAngular => 4,
        // 两线式角度四点：第一条线的两端点 → 第二条线的两端点
        DrawKind.DimAngular2 => 4,
        _ => 0 // PLINE 点数不设上限，靠 Enter / Esc / 右键收尾
    };

    /// <summary>左键取点。返回 true 表示本次按下已由绘制模式消费。</summary>
    private bool DrawHandleMouseDown(MouseEventArgs e)
    {
        if (_drawKind is not { } kind || e.Button != MouseButtons.Left || _scene == null) return false;

        Vec2? pick = _drawSnap?.Point ?? WorldPoint(e.X, e.Y);
        if (pick is not { } p) return false;

        _drawPoints.Add(p);

        if (_drawPoints.Count < DrawPointsNeeded)
        {
            Invalidate();
            return true;
        }

        if (kind == DrawKind.Line)
        {
            var seg = new Vec2[] { _drawPoints[0], _drawPoints[1] };
            _drawPoints.Clear();
            _drawPoints.Add(seg[1]); // 连续画：上一段终点就是下一段起点
            _drawSnap = null;
            DrawCompleted?.Invoke(kind, seg);
            Invalidate();
            return true;
        }

        if (kind == DrawKind.Pline)
        {
            _drawSnap = null; // 多点连续取点：收尾时一次性建一条多段线，而不是每点建一个实体
            Invalidate();
            return true;
        }

        var all = _drawPoints.ToArray();
        _drawKind = null; // 圆/弧一次成型，落点即退出
        _drawPoints.Clear();
        _drawSnap = null;
        ApplyCanvasCursor();
        DrawCompleted?.Invoke(kind, all);
        Invalidate();
        return true;
    }

    private void DrawHandleMouseMove(MouseEventArgs e)
    {
        if (_drawKind is null) return;

        Vec2? world = WorldPoint(e.X, e.Y);
        _drawSnap = null;
        if (_snapEnabled && _scene != null && world is { } w)
        {
            double tol = SnapPixelTolerance / Math.Max(_view.Scale, 1e-9);
            Vec2? reference = _drawPoints.Count > 0 ? _drawPoints[^1] : null;
            _drawSnap = SnapEngine.Find(_scene, w.X, w.Y, tol, reference);
        }

        _drawCursor = _drawSnap?.Point ?? world;
        if (_drawKind is not null) Invalidate();
    }

    /// <summary>Esc：退出绘制模式。LINE 已画的段保留；PLINE 点数够就先落成多段线（与 AutoCAD 一致）。</summary>
    private bool DrawHandleEscape()
    {
        if (_drawKind is not { } kind) return false;
        FinishDrawMode(kind);
        return true;
    }

    /// <summary>Enter / 右键：结束当前绘制模式（LINE 连续段、PLINE 多点收尾）。</summary>
    private bool DrawHandleFinish()
    {
        if (_drawKind is not { } kind) return false;
        FinishDrawMode(kind);
        return true;
    }

    /// <summary>
    /// 收尾。PLINE 攒够两点一次性抛出去建一条多段线——若每点建一个实体，撤销一次只回退一段，
    /// 与"一条多段线"的直觉不符；不足两点则只算取消。
    /// </summary>
    private void FinishDrawMode(DrawKind kind)
    {
        var points = _drawPoints.ToArray();
        EndDraw();
        if (kind == DrawKind.Pline && points.Length >= 2) DrawCompleted?.Invoke(kind, points);
        else DrawCancelled?.Invoke(kind);
    }

    private void DrawDrawOverlay(Graphics g)
    {
        if (_drawKind is not { } kind) return;

        foreach (var p in _drawPoints)
        {
            var s = ScreenOf(p);
            DrawPointMarker(g, s.X, s.Y);
        }

        if (_drawCursor is not { } cur) return;
        var cs = ScreenOf(cur);

        using var pen = new Pen(Color.FromArgb(210, 150, 210, 255), 1f) { DashStyle = DashStyle.Dash };

        switch (kind)
        {
            case DrawKind.Line:
                if (_drawPoints.Count == 0) break;
                g.DrawLine(pen, ScreenOf(_drawPoints[^1]), cs);
                DrawLabel(g, cs.X + 10, cs.Y - 24, LengthLabel(Distance(_drawPoints[^1], cur)));
                break;

            case DrawKind.Circle:
            {
                if (_drawPoints.Count == 0) break;
                var c = ScreenOf(_drawPoints[0]);
                double rWorld = Distance(_drawPoints[0], cur);
                float rPx = (float)(rWorld * _view.Scale);
                if (rPx > 0.5f)
                    g.DrawEllipse(pen, c.X - rPx, c.Y - rPx, rPx * 2, rPx * 2);
                g.DrawLine(pen, c, cs);
                DrawLabel(g, cs.X + 10, cs.Y - 24, "R = " + LengthLabel(rWorld));
                break;
            }

            case DrawKind.Rect:
            {
                if (_drawPoints.Count == 0) break;
                var origin = _drawPoints[0];
                var a = ScreenOf(origin);
                g.DrawRectangle(pen, Math.Min(a.X, cs.X), Math.Min(a.Y, cs.Y),
                    Math.Abs(cs.X - a.X), Math.Abs(cs.Y - a.Y));
                DrawLabel(g, cs.X + 10, cs.Y - 24,
                    SizeLabel(Math.Abs(cur.X - origin.X), Math.Abs(cur.Y - origin.Y)));
                break;
            }

            case DrawKind.Pline:
            {
                if (_drawPoints.Count == 0) break;
                if (_drawPoints.Count > 1)
                {
                    var pts = new Point[_drawPoints.Count];
                    for (int i = 0; i < _drawPoints.Count; i++) pts[i] = ScreenOf(_drawPoints[i]);
                    g.DrawLines(pen, pts);
                }
                g.DrawLine(pen, ScreenOf(_drawPoints[^1]), cs);
                DrawLabel(g, cs.X + 10, cs.Y - 24, LengthLabel(Distance(_drawPoints[^1], cur)));
                break;
            }

            case DrawKind.DimLinear:
            case DrawKind.DimAligned:
            {
                if (_drawPoints.Count == 1)
                {
                    g.DrawLine(pen, ScreenOf(_drawPoints[0]), cs); // 第一条延伸线方向感
                    break;
                }
                if (_drawPoints.Count != 2) break;
                // 预览直接走真实构建 + 真实渲染：所见即所得，避免预览与落点建出来的标注不一致
                var built = kind == DrawKind.DimLinear
                    ? DimensionLinearBuilder.TryBuild(_drawPoints[0], _drawPoints[1], cur, out var dim, out _, out _)
                    : DimensionLinearBuilder.TryBuildAligned(_drawPoints[0], _drawPoints[1], cur, out dim, out _);
                if (!built || dim is null) break;
                if (DimensionRenderer.Plan(dim) is not { } dimShape) break;
                foreach (var (a, b) in dimShape.Lines) g.DrawLine(pen, ScreenOf(a), ScreenOf(b));
                DrawLabel(g, cs.X + 10, cs.Y - 24, dimShape.Text);
                break;
            }

            case DrawKind.DimAngular:
            {
                if (_drawPoints.Count == 0) break;
                var vertex = ScreenOf(_drawPoints[0]);
                // 顶点到已取各边端点的连线：让用户看清角的两条边落在哪
                for (int i = 1; i < _drawPoints.Count; i++) g.DrawLine(pen, vertex, ScreenOf(_drawPoints[i]));
                if (_drawPoints.Count < 3)
                {
                    g.DrawLine(pen, vertex, cs);
                    break;
                }
                // 三点齐了：按光标位置预览真实角度标注，选哪一侧的角所见即所得
                if (!DimensionAngularBuilder.TryBuild(_drawPoints[0], _drawPoints[1], _drawPoints[2], cur,
                        out var angDim, out _) || angDim is null) break;
                if (DimensionRenderer.Plan(angDim) is not { } angShape) break;
                foreach (var (a, b) in angShape.Lines) g.DrawLine(pen, ScreenOf(a), ScreenOf(b));
                DrawLabel(g, cs.X + 10, cs.Y - 24, angShape.Text);
                break;
            }

            case DrawKind.DimOrdinate:
            {
                if (_drawPoints.Count == 0) break;
                if (_drawPoints.Count == 1)
                {
                    g.DrawLine(pen, ScreenOf(_drawPoints[0]), cs); // 基准点到被标点的方向感
                    break;
                }
                // 基准点与被标点已定：光标决定引线方向（也就决定了量 X 还是量 Y）
                if (!DimensionOrdinateBuilder.TryBuild(_drawPoints[0], _drawPoints[1], cur,
                        out var ordDim, out _, out _) || ordDim is null) break;
                if (DimensionRenderer.Plan(ordDim) is not { } ordShape) break;
                foreach (var (a, b) in ordShape.Lines) g.DrawLine(pen, ScreenOf(a), ScreenOf(b));
                DrawLabel(g, cs.X + 10, cs.Y - 24, ordShape.Text);
                break;
            }

            case DrawKind.DimAngular2:
            {
                if (_drawPoints.Count == 0) break;
                // 第一条线先成段，第二条线随取点跟上：让用户看清四条边分别落在哪
                for (int i = 1; i < _drawPoints.Count; i++)
                    g.DrawLine(pen, ScreenOf(_drawPoints[i - 1]), ScreenOf(_drawPoints[i]));
                if (_drawPoints.Count < 4)
                {
                    g.DrawLine(pen, ScreenOf(_drawPoints[^1]), cs);
                    break;
                }
                // 四点齐了：按真实构建 + 真实渲染预览（平行/共线会在此显式失败，不再画误导性的弧）
                if (!DimensionAngular2LineBuilder.TryBuild(_drawPoints[0], _drawPoints[1],
                        _drawPoints[2], _drawPoints[3], out var lnDim, out _) || lnDim is null) break;
                if (DimensionRenderer.Plan(lnDim) is not { } lnShape) break;
                foreach (var (a, b) in lnShape.Lines) g.DrawLine(pen, ScreenOf(a), ScreenOf(b));
                DrawLabel(g, cs.X + 10, cs.Y - 24, lnShape.Text);
                break;
            }

            case DrawKind.Arc:
                if (_drawPoints.Count == 1)
                {
                    g.DrawLine(pen, ScreenOf(_drawPoints[0]), cs);
                }
                else if (_drawPoints.Count == 2 && ArcMath.TrySolve(_drawPoints[0], _drawPoints[1], cur) is { } arc)
                {
                    // 用折线画预览：省掉 GDI 弧的角度/方向换算，世界坐标直接投影，方向天然正确
                    const int steps = 36;
                    Point prev = default;
                    for (int i = 0; i <= steps; i++)
                    {
                        double a = arc.StartAngle + (arc.EndAngle - arc.StartAngle) * i / steps;
                        var wp = new Vec2(arc.Cx + arc.Radius * Math.Cos(a), arc.Cy + arc.Radius * Math.Sin(a));
                        var sp = ScreenOf(wp);
                        if (i > 0) g.DrawLine(pen, prev, sp);
                        prev = sp;
                    }
                }
                break;
        }
    }

    private static double Distance(Vec2 a, Vec2 b)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        return Math.Sqrt(dx * dx + dy * dy);
    }

    private static string LengthLabel(double value)
        => string.Format(CultureInfo.InvariantCulture, "{0:0.###}", value);

    private static string SizeLabel(double w, double h)
        => string.Format(CultureInfo.InvariantCulture, "{0:0.###} x {1:0.###}", w, h);
}