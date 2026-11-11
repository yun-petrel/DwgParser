// AI生成
using System.Drawing.Drawing2D;
using System.Globalization;
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 画布上的两点取点交互（BREAK）：两次左键各取一个打断点，第一点落定后显示标记与橡皮筋，
/// 第二点落定即抛出。与 MOVE 的区别是两点地位对等——没有「基点/目标点」之分，
/// 所以不画位移读数，只提示当前处于打断取点状态。
/// 捕捉沿用 SnapEngine，打断点通常正好落在端点/交点上，这也是打断能干净切开的前提。
/// </summary>
internal sealed partial class DwgCanvas
{
    private bool _breakActive;
    private Vec2? _breakFirst;
    private Vec2? _breakCursor;
    private SnapHit? _breakSnapHit;

    /// <summary>两个打断点取齐后抛出，由主窗体执行打断。</summary>
    public event Action<Vec2, Vec2>? BreakRequested;

    /// <summary>Esc 退出打断模式时抛出，主窗体据此清掉待打断对象。</summary>
    public event Action? BreakCancelled;

    /// <summary>打断取点模式开关。关闭时清空已取点。</summary>
    public bool BreakActive
    {
        get => _breakActive;
        set
        {
            if (_breakActive == value) return;
            _breakActive = value;
            _breakFirst = null;
            _breakCursor = null;
            _breakSnapHit = null;
            ApplyCanvasCursor();
            Invalidate();
        }
    }

    private bool BreakHandleMouseDown(MouseEventArgs e)
    {
        if (!_breakActive || e.Button != MouseButtons.Left || _scene == null) return false;

        Vec2? p = _breakSnapHit?.Point ?? WorldPoint(e.X, e.Y);
        if (p is null) return false;

        if (_breakFirst is null)
        {
            _breakFirst = p;
            _breakCursor = p;
            _breakSnapHit = null;
            Invalidate();
            return true;
        }

        var first = _breakFirst.Value;
        var second = p.Value;
        ResetBreakState();
        if (second != first) BreakRequested?.Invoke(first, second);
        return true;
    }

    private void BreakHandleMouseMove(MouseEventArgs e)
    {
        if (!_breakActive || _scene == null)
        {
            _breakSnapHit = null;
            _breakCursor = null;
            return;
        }

        Vec2? world = WorldPoint(e.X, e.Y);
        _breakSnapHit = null;
        if (_snapEnabled && world is { } w)
        {
            double tol = SnapPixelTolerance / Math.Max(_view.Scale, 1e-9);
            _breakSnapHit = SnapEngine.Find(_scene, w.X, w.Y, tol, _breakFirst);
        }
        _breakCursor = _breakSnapHit?.Point ?? world;
        Invalidate();
    }

    /// <summary>Esc：退出打断模式。返回 true 表示事件已消费。</summary>
    private bool BreakHandleEscape()
    {
        if (!_breakActive) return false;
        ResetBreakState();
        BreakCancelled?.Invoke();
        return true;
    }

    private void ResetBreakState()
    {
        _breakActive = false;
        _breakFirst = null;
        _breakCursor = null;
        _breakSnapHit = null;
        ApplyCanvasCursor();
        Invalidate();
    }

    private void DrawBreakOverlay(Graphics g)
    {
        if (!_breakActive) return;
        if (_breakSnapHit is { } snap) DrawSnapMarker(g, snap);
        if (_breakFirst is not { } first) return;

        var s0 = ScreenOf(first);
        DrawPointMarker(g, s0.X, s0.Y);

        if (_breakCursor is not { } cur) return;
        var s1 = ScreenOf(cur);
        using var dash = new Pen(Color.FromArgb(200, 255, 160, 120), 1f) { DashStyle = DashStyle.Dash };
        g.DrawLine(dash, s0, s1);
        DrawLabel(g, s1.X + 10, s1.Y - 26, string.Format(CultureInfo.InvariantCulture,
            "BREAK  长度 = {0:0.###}", Distance(first, cur)));
    }
}