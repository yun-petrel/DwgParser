// AI生成
using System.Drawing.Drawing2D;
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 画布上的延伸取点模式（EXTEND）：单击一条可延伸的对象，点在哪一头就往哪一头长，
/// 一直长到最近的边界为止。
///
/// 与 TRIM 是同一套「单击即生效、可连续点」的交互（清杂线/接线往往成片，不必每段都重敲命令），
/// 因此这里是 Trim 分片的平行实现而不是复用：两者只有提示文案与可操作族不同，
/// 复用一个状态机会让「当前到底是剪还是伸」变成隐式状态，提示一旦写错，用户会误删。
/// </summary>
internal sealed partial class DwgCanvas
{
    private bool _extendActive;
    private Vec2? _extendCursor;
    private DwgEntity? _extendHover;

    /// <summary>单击命中一个实体时抛出（目标实体、点击的世界坐标），由主窗体执行延伸。</summary>
    public event Action<DwgEntity, Vec2>? ExtendPicked;

    /// <summary>Esc 退出延伸模式时抛出。</summary>
    public event Action? ExtendCancelled;

    /// <summary>延伸取点模式开关。关闭时清空悬停与光标点。</summary>
    public bool ExtendActive
    {
        get => _extendActive;
        set
        {
            if (_extendActive == value) return;
            _extendActive = value;
            _extendCursor = null;
            _extendHover = null;
            ApplyCanvasCursor();
            Invalidate();
        }
    }

    private bool ExtendHandleMouseDown(MouseEventArgs e)
    {
        if (!_extendActive || e.Button != MouseButtons.Left || _scene == null) return false;

        Vec2? world = WorldPoint(e.X, e.Y);
        if (world is not { } w) return false;

        double tol = PickTolerancePx / Math.Max(_view.Scale, 1e-9);
        var hit = EntityHitTest.Pick(_scene, w.X, w.Y, tol);
        if (hit is null) return true; // 点在空白处：消费事件但不做事，避免落成框选

        ExtendPicked?.Invoke(hit, w);
        return true;
    }

    private void ExtendHandleMouseMove(MouseEventArgs e)
    {
        if (!_extendActive || _scene == null)
        {
            _extendCursor = null;
            _extendHover = null;
            return;
        }

        Vec2? world = WorldPoint(e.X, e.Y);
        _extendCursor = world;
        _extendHover = null;
        if (world is { } w)
        {
            double tol = PickTolerancePx / Math.Max(_view.Scale, 1e-9);
            _extendHover = EntityHitTest.Pick(_scene, w.X, w.Y, tol);
        }
        Invalidate();
    }

    /// <summary>Esc：退出延伸模式。返回 true 表示事件已消费。</summary>
    private bool ExtendHandleEscape()
    {
        if (!_extendActive) return false;
        _extendActive = false;
        _extendCursor = null;
        _extendHover = null;
        ApplyCanvasCursor();
        Invalidate();
        ExtendCancelled?.Invoke();
        return true;
    }

    private void DrawExtendOverlay(Graphics g)
    {
        if (!_extendActive) return;
        if (_extendCursor is not { } cur) return;

        var s = ScreenOf(cur);
        DrawPointMarker(g, s.X, s.Y);

        var hover = _extendHover;
        string hint = hover is { } h && EntityExtend.CanExtend(h)
            ? "EXTEND  点击这一端延伸到边界"
            : hover is null
                ? "EXTEND  请点击要延伸的对象"
                : $"EXTEND  {hover.Kind} 不可延伸";

        using var box = new Pen(Color.FromArgb(200, 130, 190, 255), 1f) { DashStyle = DashStyle.Dot };
        g.DrawRectangle(box, s.X - 6, s.Y - 6, 12, 12);
        DrawLabel(g, s.X + 12, s.Y - 26, hint);
    }
}