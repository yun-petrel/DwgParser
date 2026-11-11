// AI生成
using System.Drawing.Drawing2D;
using System.Globalization;
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 画布上的两点取点交互（MOVE）：第一次左键定基点，第二次左键定目标点，
/// 期间显示基点标记、橡皮筋虚线与位移读数；对象捕捉与测距共用 SnapEngine。
/// 与测距互斥——进入移动模式前由主窗体关掉 MeasureActive。
/// </summary>
internal sealed partial class DwgCanvas
{
    private bool _moveActive;
    private Vec2? _moveBase;
    private Vec2? _moveCursor;
    private SnapHit? _moveSnapHit;

    /// <summary>两点取齐后抛出（基点、目标点），由主窗体执行平移。</summary>
    public event Action<Vec2, Vec2>? MoveRequested;

    /// <summary>Esc 退出移动模式时抛出，主窗体据此清掉待移动集合。</summary>
    public event Action? MoveCancelled;

    /// <summary>移动模式开关。关闭时清空基点与光标点。</summary>
    public bool MoveActive
    {
        get => _moveActive;
        set
        {
            if (_moveActive == value) return;
            _moveActive = value;
            _moveBase = null;
            _moveCursor = null;
            _moveSnapHit = null;
            ApplyCanvasCursor();
            Invalidate();
        }
    }

    /// <summary>
    /// 复制模式标记：COPY 与 MOVE 共用同一套两点取点，只是落点后原对象留下。
    /// 仅影响覆盖层文案（COPY 而不是位移提示的裸读数），不改变交互。
    /// </summary>
    public bool MovePreviewCopy { get; set; }

    /// <summary>是否已取到基点：命令行输入相对位移时要有起点。</summary>
    public bool MoveHasBase => _moveBase is not null;

    /// <summary>
    /// 用命令行输入的相对位移代替第二点（AutoCAD 的 @dx,dy 写法）。
    /// 位移换算成 target = base + (dx, dy)，与两次点选走同一条 MoveRequested 通道。
    /// </summary>
    public bool FinishMoveWithOffset(double dx, double dy)
    {
        if (!_moveActive || _moveBase is not { } basePoint) return false;
        if (!double.IsFinite(dx) || !double.IsFinite(dy)) return false;

        ResetMoveState();
        if (dx != 0 || dy != 0) MoveRequested?.Invoke(basePoint, new Vec2(basePoint.X + dx, basePoint.Y + dy));
        return true;
    }

    private bool MoveHandleMouseDown(MouseEventArgs e)
    {
        if (!_moveActive || e.Button != MouseButtons.Left || _scene == null) return false;

        Vec2? p = _moveSnapHit?.Point ?? WorldPoint(e.X, e.Y);
        if (p is null) return false;

        if (_moveBase is null)
        {
            _moveBase = p;
            _moveCursor = p;
            _moveSnapHit = null;
            Invalidate();
            return true;
        }

        var basePoint = _moveBase.Value;
        var target = p.Value;
        ResetMoveState();
        if (target != basePoint) MoveRequested?.Invoke(basePoint, target);
        return true;
    }

    private void MoveHandleMouseMove(MouseEventArgs e)
    {
        if (!_moveActive || _scene == null)
        {
            _moveSnapHit = null;
            _moveCursor = null;
            return;
        }

        Vec2? world = WorldPoint(e.X, e.Y);
        _moveSnapHit = null;
        if (_snapEnabled && world is { } w)
        {
            double tol = SnapPixelTolerance / Math.Max(_view.Scale, 1e-9);
            _moveSnapHit = SnapEngine.Find(_scene, w.X, w.Y, tol, _moveBase);
        }
        _moveCursor = _moveSnapHit?.Point ?? world;
        Invalidate();
    }

    /// <summary>Esc：退出移动模式。返回 true 表示事件已消费。</summary>
    private bool MoveHandleEscape()
    {
        if (!_moveActive) return false;
        ResetMoveState();
        MoveCancelled?.Invoke();
        return true;
    }

    private void ResetMoveState()
    {
        _moveActive = false;
        _moveBase = null;
        _moveCursor = null;
        _moveSnapHit = null;
        ApplyCanvasCursor();
        Invalidate();
    }

    private void DrawMoveOverlay(Graphics g)
    {
        if (!_moveActive) return;
        if (_moveSnapHit is { } snap) DrawSnapMarker(g, snap);
        if (_moveBase is not { } basePoint) return;

        var s0 = ScreenOf(basePoint);
        DrawPointMarker(g, s0.X, s0.Y);

        if (_moveCursor is not { } cur) return;
        var s1 = ScreenOf(cur);
        using var dash = new Pen(Color.FromArgb(200, 120, 200, 255), 1f) { DashStyle = DashStyle.Dash };
        g.DrawLine(dash, s0, s1);
        DrawLabel(g, s1.X + 10, s1.Y - 26, string.Format(CultureInfo.InvariantCulture,
            "{0}ΔX = {1:0.###}  ΔY = {2:0.###}",
            MovePreviewCopy ? "COPY  " : "", cur.X - basePoint.X, cur.Y - basePoint.Y));
    }
}