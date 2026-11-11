// AI生成
using System.Drawing.Drawing2D;
using System.Globalization;
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 画布上的旋转取点（ROTATE）：第一次左键定基点，第二次左键定方向——
/// 旋转角取「基点 → 光标」的极角，与 AutoCAD 默认行为一致（参照方向视为 0 度）。
/// 预览只画基点到光标的射线与角度读数，不实时重投影整套选中几何：
/// 实时旋转预览要重算每条曲线的字形与线宽，代价远高于收益。
/// </summary>
internal sealed partial class DwgCanvas
{
    private bool _rotateActive;
    private Vec2? _rotateBase;
    private Vec2? _rotateCursor;
    private SnapHit? _rotateSnapHit;

    /// <summary>两点取齐后抛出（基点、旋转角弧度），由主窗体执行旋转。</summary>
    public event Action<Vec2, double>? RotateRequested;

    /// <summary>Esc 退出旋转模式时抛出，主窗体据此清掉待旋转集合。</summary>
    public event Action? RotateCancelled;

    /// <summary>旋转模式开关。关闭时清空基点与光标点。</summary>
    public bool RotateActive
    {
        get => _rotateActive;
        set
        {
            if (_rotateActive == value) return;
            _rotateActive = value;
            _rotateBase = null;
            _rotateCursor = null;
            _rotateSnapHit = null;
            ApplyCanvasCursor();
            Invalidate();
        }
    }

    /// <summary>是否已取到基点：命令行输入角度时要有基点才有旋转中心。</summary>
    public bool RotateHasBase => _rotateBase is not null;

    /// <summary>
    /// 用命令行输入的角度（度）代替第二点。正角逆时针、负角顺时针，与 AutoCAD 的角度约定一致。
    /// 只在已定基点的窗口里生效，返回 true 表示这次输入已被取点模式消费。
    /// </summary>
    public bool FinishRotateWithDegrees(double degrees)
    {
        if (!_rotateActive || _rotateBase is not { } basePoint) return false;
        if (!double.IsFinite(degrees)) return false;

        double angle = degrees * Math.PI / 180.0;
        ResetRotateState();
        if (Math.Abs(angle) > 1e-12) RotateRequested?.Invoke(basePoint, angle);
        return true;
    }

    private bool RotateHandleMouseDown(MouseEventArgs e)
    {
        if (!_rotateActive || e.Button != MouseButtons.Left || _scene == null) return false;

        Vec2? p = _rotateSnapHit?.Point ?? WorldPoint(e.X, e.Y);
        if (p is null) return false;

        if (_rotateBase is null)
        {
            _rotateBase = p;
            _rotateCursor = p;
            _rotateSnapHit = null;
            Invalidate();
            return true;
        }

        var basePoint = _rotateBase.Value;
        var target = p.Value;
        double angle = Math.Atan2(target.Y - basePoint.Y, target.X - basePoint.X);
        ResetRotateState();
        if (Math.Abs(angle) > 1e-12) RotateRequested?.Invoke(basePoint, angle);
        return true;
    }

    private void RotateHandleMouseMove(MouseEventArgs e)
    {
        if (!_rotateActive || _scene == null)
        {
            _rotateSnapHit = null;
            _rotateCursor = null;
            return;
        }

        Vec2? world = WorldPoint(e.X, e.Y);
        _rotateSnapHit = null;
        if (_snapEnabled && world is { } w)
        {
            double tol = SnapPixelTolerance / Math.Max(_view.Scale, 1e-9);
            _rotateSnapHit = SnapEngine.Find(_scene, w.X, w.Y, tol, _rotateBase);
        }
        _rotateCursor = _rotateSnapHit?.Point ?? world;
        Invalidate();
    }

    /// <summary>Esc：退出旋转模式。返回 true 表示事件已消费。</summary>
    private bool RotateHandleEscape()
    {
        if (!_rotateActive) return false;
        ResetRotateState();
        RotateCancelled?.Invoke();
        return true;
    }

    private void ResetRotateState()
    {
        _rotateActive = false;
        _rotateBase = null;
        _rotateCursor = null;
        _rotateSnapHit = null;
        ApplyCanvasCursor();
        Invalidate();
    }

    private void DrawRotateOverlay(Graphics g)
    {
        if (!_rotateActive) return;
        if (_rotateSnapHit is { } snap) DrawSnapMarker(g, snap);
        if (_rotateBase is not { } basePoint) return;

        var s0 = ScreenOf(basePoint);
        DrawPointMarker(g, s0.X, s0.Y);

        if (_rotateCursor is not { } cur) return;
        var s1 = ScreenOf(cur);
        using var dash = new Pen(Color.FromArgb(200, 120, 200, 255), 1f) { DashStyle = DashStyle.Dash };
        g.DrawLine(dash, s0, s1);

        double angle = Math.Atan2(cur.Y - basePoint.Y, cur.X - basePoint.X);
        double radius = Distance(basePoint, cur);
        DrawLabel(g, s1.X + 10, s1.Y - 26, string.Format(CultureInfo.InvariantCulture,
            "ROTATE  {0:0.##} 度  R = {1:0.###}", angle * 180.0 / Math.PI, radius));
    }
}