// AI生成
using System.Drawing.Drawing2D;
using System.Globalization;
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 画布上的夹点交互（AutoCAD Grip）：选中对象后在关键点画蓝方块，按下某个方块即进入拉伸，
/// 拖动时实时写回几何（所见即所得），松手抛 <see cref="GripRequested"/> 由主窗体入撤销栈，
/// Esc 把夹点还原到起点并抛 <see cref="GripCancelled"/>。
///
/// 与 MOVE/COPY 的两点取点互斥：那两个模式下鼠标左键属于取点，不能再被夹点抢走。
/// </summary>
internal sealed partial class DwgCanvas
{
    private const int GripHalfPx = 4;
    private const int GripPickPx = 6;
    /// <summary>选择集过大时不画夹点：上千个方块既看不清，收集成本也白花。</summary>
    private const int MaxGripEntities = 50;

    private bool _gripsEnabled = true;
    private bool _gripDragging;
    private DwgEntity? _gripEntity;
    private int _gripIndex;
    private Vec2 _gripOrigin;
    private Vec2 _gripCurrent;

    /// <summary>夹点松手后抛出（实体、夹点索引、起点、终点），由主窗体构造撤销单元。</summary>
    public event Action<DwgEntity, int, Vec2, Vec2>? GripRequested;

    /// <summary>Esc 还原后抛出，主窗体只需回显。</summary>
    public event Action? GripCancelled;

    /// <summary>夹点显示开关（AutoCAD GRIPS 的等价物）。</summary>
    public bool GripsEnabled
    {
        get => _gripsEnabled;
        set
        {
            if (_gripsEnabled == value) return;
            _gripsEnabled = value;
            Invalidate();
        }
    }

    /// <summary>正在拖夹点时画布需要持续重绘（橡皮筋与实时几何）。</summary>
    private bool GripDragging => _gripDragging;

    private List<(DwgEntity Entity, EntityGrip.Grip Grip)> CollectGrips()
    {
        var list = new List<(DwgEntity, EntityGrip.Grip)>();
        if (!_gripsEnabled || _selected.Count is 0 or > MaxGripEntities) return list;

        foreach (var e in _selected)
        {
            if (!EntityGrip.Supports(e)) continue;
            foreach (var g in EntityGrip.Collect(e))
                list.Add((e, g));
        }
        return list;
    }

    private void DrawGripOverlay(Graphics g)
    {
        var grips = CollectGrips();
        if (grips.Count == 0) return;

        using var fill = new SolidBrush(Color.FromArgb(255, 90, 160, 255));
        using var activeFill = new SolidBrush(Color.FromArgb(255, 255, 165, 60));
        using var edge = new Pen(Color.FromArgb(230, 240, 250, 255), 1f);

        foreach (var (entity, grip) in grips)
        {
            bool active = _gripDragging && ReferenceEquals(entity, _gripEntity) && grip.Index == _gripIndex;
            float x = (float)_view.ScreenX(grip.Point.X);
            float y = (float)_view.ScreenY(grip.Point.Y);
            if (x < -GripHalfPx || y < -GripHalfPx
                || x > ClientSize.Width + GripHalfPx || y > ClientSize.Height + GripHalfPx) continue;

            var rect = new RectangleF(x - GripHalfPx, y - GripHalfPx, GripHalfPx * 2, GripHalfPx * 2);
            g.FillRectangle(active ? activeFill : fill, rect);
            g.DrawRectangle(edge, rect.X, rect.Y, rect.Width, rect.Height);
        }

        if (!_gripDragging || _gripEntity is null) return;

        // 拖动中补一根橡皮筋 + 位移读数，便于判断落点是否准确
        float x0 = (float)_view.ScreenX(_gripOrigin.X), y0 = (float)_view.ScreenY(_gripOrigin.Y);
        float x1 = (float)_view.ScreenX(_gripCurrent.X), y1 = (float)_view.ScreenY(_gripCurrent.Y);
        using var dash = new Pen(Color.FromArgb(200, 255, 200, 120), 1f) { DashStyle = DashStyle.Dash };
        g.DrawLine(dash, x0, y0, x1, y1);

        using var font = new Font(Font.FontFamily, 8f);
        using var back = new SolidBrush(Color.FromArgb(170, 0, 0, 0));
        using var text = new SolidBrush(Color.FromArgb(255, 235, 190));
        string label = string.Format(CultureInfo.InvariantCulture, "ΔX = {0:0.###}  ΔY = {1:0.###}",
            _gripCurrent.X - _gripOrigin.X, _gripCurrent.Y - _gripOrigin.Y);
        var size = g.MeasureString(label, font);
        g.FillRectangle(back, x1 + 8, y1 - 24, size.Width + 4, size.Height);
        g.DrawString(label, font, text, x1 + 10, y1 - 22);
    }

    /// <summary>左键按下：命中夹点则进入拖动并吃掉事件。返回 true 表示已消费。</summary>
    private bool GripHandleMouseDown(MouseEventArgs e)
    {
        if (!_gripsEnabled || e.Button != MouseButtons.Left || _scene == null) return false;
        if (_moveActive || _measureActive) return false; // 取点模式优先

        var grips = CollectGrips();
        if (grips.Count == 0) return false;

        (DwgEntity Entity, EntityGrip.Grip Grip)? hit = null;
        double best = GripPickPx;
        foreach (var item in grips)
        {
            double sx = _view.ScreenX(item.Grip.Point.X);
            double sy = _view.ScreenY(item.Grip.Point.Y);
            double dx = sx - e.X, dy = sy - e.Y;
            double d = Math.Sqrt(dx * dx + dy * dy);
            if (d > best) continue;
            best = d;
            hit = item;
        }

        if (hit is not { } h) return false;

        _gripDragging = true;
        _gripEntity = h.Entity;
        _gripIndex = h.Grip.Index;
        _gripOrigin = h.Grip.Point;
        _gripCurrent = h.Grip.Point;
        ApplyCanvasCursor();
        Invalidate();
        return true;
    }

    private void GripHandleMouseMove(MouseEventArgs e)
    {
        if (!_gripDragging || _gripEntity is not { } entity) return;
        if (WorldPoint(e.X, e.Y) is not { } world) return;

        Vec2 target = world;
        if (_snapEnabled && _scene != null)
        {
            double tol = SnapPixelTolerance / Math.Max(_view.Scale, 1e-9);
            if (SnapEngine.Find(_scene, world.X, world.Y, tol, _gripOrigin) is { } snap)
                target = snap.Point;
        }

        _gripCurrent = target;
        EntityGrip.TryDrag(entity, _gripIndex, target);
        InvalidateRender(); // 几何已改，位图要重画
    }

    /// <summary>左键抬起：提交或还原。返回 true 表示本次抬起属于夹点拖动。</summary>
    private bool GripHandleMouseUp(MouseEventArgs e)
    {
        if (!_gripDragging) return false;

        var entity = _gripEntity;
        int index = _gripIndex;
        Vec2 origin = _gripOrigin;
        Vec2 current = _gripCurrent;

        _gripDragging = false;
        _gripEntity = null;
        ApplyCanvasCursor();
        Invalidate();

        if (entity is not null)
        {
            if (current != origin) GripRequested?.Invoke(entity, index, origin, current);
            else EntityGrip.TryDrag(entity, index, origin); // 原地放下：明确还原，避免浮点抖动
        }

        return true;
    }

    /// <summary>Esc：把夹点还原到起点并退出拖动。</summary>
    private bool GripHandleEscape()
    {
        if (!_gripDragging) return false;

        if (_gripEntity is { } entity) EntityGrip.TryDrag(entity, _gripIndex, _gripOrigin);

        _gripDragging = false;
        _gripEntity = null;
        ApplyCanvasCursor();
        InvalidateRender();
        GripCancelled?.Invoke();
        return true;
    }
}