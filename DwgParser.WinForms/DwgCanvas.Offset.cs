// AI生成
using System.Globalization;
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 画布上的偏移取点（OFFSET）：只需一次左键——取「通过点」。距离与侧由这一个点同时给出，
/// 不必先输距离再点方向。点下去后保持模式，可连续偏移（与 AutoCAD 一致），Esc 结束。
/// 预览画光标标记与「到源对象的最近距离」读数，不画偏移结果本身：
/// 结果朝向随光标侧切换，画出来反而容易看花，读数更直接。
/// </summary>
internal sealed partial class DwgCanvas
{
    private bool _offsetActive;
    private Vec2? _offsetCursor;

    /// <summary>通过点取定后抛出，由主窗体生成偏移副本。</summary>
    public event Action<Vec2>? OffsetPointPicked;

    /// <summary>Esc 退出偏移模式时抛出。</summary>
    public event Action? OffsetCancelled;

    /// <summary>当前偏移的源对象，仅用于预览读数。</summary>
    public DwgEntity? OffsetSource { get; set; }

    /// <summary>偏移模式开关。关闭时清空光标点与源对象引用。</summary>
    public bool OffsetActive
    {
        get => _offsetActive;
        set
        {
            if (_offsetActive == value) return;
            _offsetActive = value;
            _offsetCursor = null;
            if (!value) OffsetSource = null;
            ApplyCanvasCursor();
            Invalidate();
        }
    }

    private bool OffsetHandleMouseDown(MouseEventArgs e)
    {
        if (!_offsetActive || e.Button != MouseButtons.Left || _scene == null) return false;

        Vec2? p = WorldPoint(e.X, e.Y);
        if (p is not { } pt) return false;

        OffsetPointPicked?.Invoke(pt); // 保持模式：下一个左键继续偏移同源对象
        return true;
    }

    private void OffsetHandleMouseMove(MouseEventArgs e)
    {
        if (!_offsetActive)
        {
            _offsetCursor = null;
            return;
        }

        _offsetCursor = WorldPoint(e.X, e.Y);
        Invalidate();
    }

    /// <summary>Esc：退出偏移模式。返回 true 表示事件已消费。</summary>
    private bool OffsetHandleEscape()
    {
        if (!_offsetActive) return false;
        OffsetActive = false;
        OffsetCancelled?.Invoke();
        return true;
    }

    private void DrawOffsetOverlay(Graphics g)
    {
        if (!_offsetActive || _offsetCursor is not { } cur) return;

        var s = ScreenOf(cur);
        DrawPointMarker(g, s.X, s.Y);

        if (OffsetSource is { } src && EntityOffset.DistanceTo(src, cur) is { } d)
            DrawLabel(g, s.X + 10, s.Y - 26,
                string.Format(CultureInfo.InvariantCulture, "OFFSET  d = {0:0.###}", d));
    }
}