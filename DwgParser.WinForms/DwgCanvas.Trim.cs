// AI生成
using System.Drawing.Drawing2D;
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 画布上的修剪取点模式（TRIM）：进入后单击一条可修剪的对象，
/// 画布只负责「点在哪、点到谁」，真正删哪一段由主窗体按边界求交决定。
///
/// 与 BREAK 的两点取点不同，修剪是「单击即生效、且可连续点下一个」——
/// 图上要清理的杂线往往成片，每剪一段就退出模式会让人反复敲 TR。
/// 因此这里不做一次性事件：命中就抛，状态保持，直到 Esc 或其它命令切走。
/// </summary>
internal sealed partial class DwgCanvas
{
    private bool _trimActive;
    private Vec2? _trimCursor;
    private DwgEntity? _trimHover;

    /// <summary>单击命中一个实体时抛出（目标实体、点击的世界坐标），由主窗体执行修剪。</summary>
    public event Action<DwgEntity, Vec2>? TrimPicked;

    /// <summary>Esc 退出修剪模式时抛出。</summary>
    public event Action? TrimCancelled;

    /// <summary>修剪取点模式开关。关闭时清空悬停与光标点。</summary>
    public bool TrimActive
    {
        get => _trimActive;
        set
        {
            if (_trimActive == value) return;
            _trimActive = value;
            _trimCursor = null;
            _trimHover = null;
            ApplyCanvasCursor();
            Invalidate();
        }
    }

    private bool TrimHandleMouseDown(MouseEventArgs e)
    {
        if (!_trimActive || e.Button != MouseButtons.Left || _scene == null) return false;

        Vec2? world = WorldPoint(e.X, e.Y);
        if (world is not { } w) return false;

        // 拾取容差与框选一致按「像素 → 世界」换算，缩放后手感不变
        double tol = PickTolerancePx / Math.Max(_view.Scale, 1e-9);
        var hit = EntityHitTest.Pick(_scene, w.X, w.Y, tol);
        if (hit is null) return true; // 点在空白处：消费事件但不做事，避免落成框选

        TrimPicked?.Invoke(hit, w);
        return true;
    }

    private void TrimHandleMouseMove(MouseEventArgs e)
    {
        if (!_trimActive || _scene == null)
        {
            _trimCursor = null;
            _trimHover = null;
            return;
        }

        Vec2? world = WorldPoint(e.X, e.Y);
        _trimCursor = world;
        _trimHover = null;
        if (world is { } w)
        {
            double tol = PickTolerancePx / Math.Max(_view.Scale, 1e-9);
            _trimHover = EntityHitTest.Pick(_scene, w.X, w.Y, tol);
        }
        Invalidate();
    }

    /// <summary>Esc：退出修剪模式。返回 true 表示事件已消费。</summary>
    private bool TrimHandleEscape()
    {
        if (!_trimActive) return false;
        _trimActive = false;
        _trimCursor = null;
        _trimHover = null;
        ApplyCanvasCursor();
        Invalidate();
        TrimCancelled?.Invoke();
        return true;
    }

    private void DrawTrimOverlay(Graphics g)
    {
        if (!_trimActive) return;
        if (_trimCursor is not { } cur) return;

        var s = ScreenOf(cur);
        DrawPointMarker(g, s.X, s.Y);

        // 悬停对象与文案分开取：模式变量 hover 只在指向它的三元分支里定值，
        // 直接写到后面分支会 CS0165（未确定赋值），所以先落到局部变量再判断。
        var hover = _trimHover;
        string hint = hover is { } h && EntityTrim.CanTrim(h)
            ? "TRIM  点击删除该段"
            : hover is null
                ? "TRIM  请点击要删掉的线段"
                : $"TRIM  {hover.Kind} 不可修剪";

        using var box = new Pen(Color.FromArgb(200, 120, 220, 160), 1f) { DashStyle = DashStyle.Dot };
        g.DrawRectangle(box, s.X - 6, s.Y - 6, 12, 12);
        DrawLabel(g, s.X + 12, s.Y - 26, hint);
    }
}