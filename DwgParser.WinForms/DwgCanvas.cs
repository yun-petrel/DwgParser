// AI生成
using System.Drawing.Drawing2D;
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

internal sealed partial class DwgCanvas : Control
{
    private const int ClickSlopPx = 4;
    private const int PickTolerancePx = 6;
    private const int HistoryDepth = 20;
    private const int WheelMergeMs = 700;

    private readonly ViewTransform _view = new();
    private readonly RenderSurface _surface = new();
    private readonly List<DwgEntity> _selected = new();
    private readonly List<ViewTransform.ViewState> _history = new();

    private DwgScene? _scene;
    private Bitmap? _bitmap;
    private string _bitmapKey = "";
    private bool _bitmapDirty = true;
    private string? _renderError;

    // 平移：中键拖动（与 AutoCAD 一致），左键不再平移
    private bool _dragging;
    private bool _dragMoved;
    private Point _dragOrigin;
    private Point _dragLast;

    // 框选：左键拖动。右向 = 窗口选择（完全包含），左向 = 交叉选择（相交）
    private bool _marqueePending;
    private bool _marqueeActive;
    private bool _marqueeCrossing;
    private Point _marqueeStart;
    private Point _marqueeCurrent;

    private DateTime _lastWheelUtc = DateTime.MinValue;

    // 十字光标：AutoCAD 式全屏十字线 + 拾取靶框；系统光标用 Cursors.Cross 与之重合
    private bool _crosshair = true;
    private bool _mouseInside;
    private Point _mousePos;

    public DwgCanvas()
    {
        SetStyle(ControlStyles.AllPaintingInWmPaint
                 | ControlStyles.OptimizedDoubleBuffer
                 | ControlStyles.UserPaint
                 | ControlStyles.ResizeRedraw, true);
        BackColor = Color.FromArgb(32, 32, 32);
        TabStop = true;
    }

    /// <summary>主选（最后一次加入选择集的实体），供属性面板单值编辑使用。</summary>
    public DwgEntity? Selected => _selected.Count > 0 ? _selected[^1] : null;

    public IReadOnlyList<DwgEntity> SelectedEntities => _selected;

    public int SelectionCount => _selected.Count;

    public bool CanZoomPrevious => _history.Count > 0;

    public event EventHandler? SelectionChanged;

    public event EventHandler<(double X, double Y)>? CursorMoved;

    public event EventHandler? ViewChanged;

    public ViewTransform View => _view;
    public RenderSurface Surface => _surface;

    public bool DarkBackground
    {
        get => _surface.DarkBackground;
        set
        {
            if (_surface.DarkBackground == value) return;
            _surface.DarkBackground = value;
            InvalidateRender();
        }
    }

    /// <summary>十字光标开关（AutoCAD CROSSHAIR 的等价物），关闭后回落为系统小十字。</summary>
    public bool CrosshairEnabled
    {
        get => _crosshair;
        set
        {
            if (_crosshair == value) return;
            _crosshair = value;
            ApplyCanvasCursor();
            Invalidate();
        }
    }

    public void SetScene(DwgScene? scene)
    {
        _scene = scene;
        _selected.Clear();
        _history.Clear();
        _marqueePending = false;
        _marqueeActive = false;
        MeasureReset();
        _bitmapDirty = true;
        if (scene != null)
        {
            var b = scene.VisibleBounds();
            _view.Fit(b.MinX, b.MinY, b.MaxX, b.MaxY, ClientSize.Width, ClientSize.Height);
        }
        SelectionChanged?.Invoke(this, EventArgs.Empty);
        ViewChanged?.Invoke(this, EventArgs.Empty);
        Invalidate();
    }

    public void InvalidateRender()
    {
        _bitmapDirty = true;
        Invalidate();
    }

    public void FitToDrawing()
    {
        if (_scene == null) return;
        var b = _scene.VisibleBounds();
        PushViewSnapshot();
        _view.Fit(b.MinX, b.MinY, b.MaxX, b.MaxY, ClientSize.Width, ClientSize.Height);
        OnViewChanged();
    }

    public void ZoomToSelection()
    {
        if (_scene == null) return;
        if (_selected.Count == 0)
        {
            FitToDrawing();
            return;
        }

        double minX = double.MaxValue, minY = double.MaxValue;
        double maxX = double.MinValue, maxY = double.MinValue;
        bool any = false;
        foreach (var e in _selected)
        {
            var b = _scene.BoundsOf(e);
            if (!b.IsFinite) continue;
            any = true;
            minX = Math.Min(minX, b.MinX);
            minY = Math.Min(minY, b.MinY);
            maxX = Math.Max(maxX, b.MaxX);
            maxY = Math.Max(maxY, b.MaxY);
        }
        if (!any)
        {
            FitToDrawing();
            return;
        }

        PushViewSnapshot();
        _view.CenterOn(minX, minY, maxX, maxY);
        OnViewChanged();
    }

    public void ZoomBy(double factor)
    {
        if (_scene == null) return;
        PushViewSnapshot();
        _view.ZoomAt(ClientSize.Width / 2.0, ClientSize.Height / 2.0, factor);
        OnViewChanged();
    }

    public void PushViewSnapshot()
    {
        var state = _view.Capture();
        if (!double.IsFinite(state.Scale) || state.Scale <= 0) return;
        if (_history.Count > 0)
        {
            var last = _history[^1];
            if (last.MinX == state.MinX && last.MinY == state.MinY && last.Scale == state.Scale)
                return;
        }
        _history.Add(state);
        if (_history.Count > HistoryDepth) _history.RemoveAt(0);
    }

    /// <summary>滚轮连续滚动合并为一次历史记录，避免每格步进都占一格 ZOOM P。</summary>
    private void PushViewSnapshotThrottled()
    {
        var now = DateTime.UtcNow;
        if ((now - _lastWheelUtc).TotalMilliseconds < WheelMergeMs) return;
        _lastWheelUtc = now;
        PushViewSnapshot();
    }

    public void ZoomPrevious()
    {
        if (_history.Count == 0) return;
        var state = _history[^1];
        _history.RemoveAt(_history.Count - 1);
        _view.Restore(state);
        OnViewChanged();
    }

    public void SelectEntity(DwgEntity? entity)
    {
        if (entity == null)
        {
            ClearSelection();
            return;
        }
        ApplySelection(new List<DwgEntity>(1) { entity });
    }

    public void SelectEntities(IReadOnlyList<DwgEntity> entities, bool additive)
    {
        var next = additive ? new List<DwgEntity>(_selected) : new List<DwgEntity>();
        foreach (var e in entities)
            if (!next.Contains(e))
                next.Add(e);
        ApplySelection(next);
    }

    public void ClearSelection() => ApplySelection(new List<DwgEntity>());

    private void ApplySelection(List<DwgEntity> next)
    {
        if (next.Count == _selected.Count)
        {
            bool same = true;
            for (int i = 0; i < next.Count; i++)
            {
                if (!ReferenceEquals(next[i], _selected[i]))
                {
                    same = false;
                    break;
                }
            }
            if (same) return;
        }

        _selected.Clear();
        _selected.AddRange(next);
        SelectionChanged?.Invoke(this, EventArgs.Empty);
        Invalidate();
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.Clear(BackColor);

        if (_scene == null)
        {
            DrawHint(g, "用「文件 → 打开图纸…」载入 DWG（也可把 .dwg 拖到窗口上）", Color.Gainsboro);
            return;
        }

        EnsureBitmap();
        if (_bitmap != null) g.DrawImageUnscaled(_bitmap, 0, 0);
        if (_renderError != null) DrawHint(g, "渲染失败：" + _renderError, Color.Salmon);

        DrawSelection(g);
        DrawMarquee(g);
        DrawMeasureOverlay(g);
        DrawRadialOverlay(g);
        DrawChainOverlay(g);
        DrawMoveOverlay(g);
        DrawBreakOverlay(g);
        DrawTrimOverlay(g);
        DrawExtendOverlay(g);
        DrawStretchOverlay(g);
        DrawRotateOverlay(g);
        DrawScaleOverlay(g);
        DrawOffsetOverlay(g);
        DrawMirrorOverlay(g);
        DrawGripOverlay(g);
        DrawDrawOverlay(g);
        DrawCrosshair(g);
    }

    /// <summary>
    /// 自绘 CAD 十字光标：贯通全宽/全高的细线 + 中心拾取靶框
    /// （AutoCAD APERTURE 的等价物，边长 2×PickTolerancePx）。
    /// </summary>
    private void DrawCrosshair(Graphics g)
    {
        if (!_crosshair || !_mouseInside || _scene == null) return;

        int x = _mousePos.X, y = _mousePos.Y;
        if (x < 0 || y < 0 || x > ClientSize.Width || y > ClientSize.Height) return;

        using var line = new Pen(Color.FromArgb(90, 210, 210, 210), 1f);
        g.DrawLine(line, 0, y, ClientSize.Width, y);
        g.DrawLine(line, x, 0, x, ClientSize.Height);

        int half = PickTolerancePx;
        using var box = new Pen(Color.FromArgb(230, 255, 190, 90), 1f);
        g.DrawRectangle(box, x - half, y - half, half * 2, half * 2);
    }

    /// <summary>
    /// 依交互状态决定光标：拖动=SizeAll、框选中=Cross、
    /// 空闲且开十字=None（由自绘十字代替系统光标）。
    /// </summary>
    private void ApplyCanvasCursor()
    {
        if (!_mouseInside) { Cursor = Cursors.Default; return; }
        if (_dragging) { Cursor = Cursors.SizeAll; return; }
        if (_gripDragging) { Cursor = Cursors.SizeAll; return; }
        if (_drawKind is not null) { Cursor = Cursors.Cross; return; }
        if (_marqueeActive) { Cursor = Cursors.Cross; return; }
        if (_moveActive) { Cursor = Cursors.Cross; return; }
        if (_rotateActive) { Cursor = Cursors.Cross; return; }
        if (_scaleActive) { Cursor = Cursors.Cross; return; }
        if (_mirrorActive) { Cursor = Cursors.Cross; return; }
        if (_trimActive) { Cursor = Cursors.Cross; return; }
        Cursor = _crosshair ? Cursors.Cross : Cursors.Default;
    }

    protected override void OnMouseEnter(EventArgs e)
    {
        base.OnMouseEnter(e);
        _mouseInside = true;
        ApplyCanvasCursor();
        Invalidate();
    }

    protected override void OnMouseLeave(EventArgs e)
    {
        base.OnMouseLeave(e);
        _mouseInside = false;
        ApplyCanvasCursor();
        Invalidate();
    }

    private void DrawHint(Graphics g, string text, Color color)
    {
        using var font = new Font(Font.FontFamily, 10f);
        using var brush = new SolidBrush(color);
        g.DrawString(text, font, brush, 16, 16);
    }

    private void EnsureBitmap()
    {
        if (_scene == null) return;
        int w = Math.Max(1, ClientSize.Width), h = Math.Max(1, ClientSize.Height);
        string key = string.Join('|',
            _view.MinX.ToString("R"), _view.MinY.ToString("R"), _view.Scale.ToString("R"),
            w.ToString(), h.ToString(), _surface.LineThickness.ToString(),
            _surface.DarkBackground.ToString());

        if (!_bitmapDirty && key == _bitmapKey && _bitmap is not null) return;

        var old = _bitmap;
        _bitmap = null;
        _renderError = null;
        try
        {
            _bitmap = _surface.Render(_scene, _view);
            _bitmapKey = key;
            _bitmapDirty = false;
        }
        catch (Exception ex)
        {
            _renderError = ex.Message;
            _bitmapKey = "";
        }
        finally
        {
            old?.Dispose();
        }
    }

    private void DrawSelection(Graphics g)
    {
        if (_scene == null || _selected.Count == 0) return;

        using var primaryPen = new Pen(Color.FromArgb(255, 140, 0), 1.5f)
        {
            DashStyle = DashStyle.Custom,
            DashPattern = new[] { 5f, 3f }
        };
        using var secondaryPen = new Pen(Color.FromArgb(120, 210, 255), 1f)
        {
            DashStyle = DashStyle.Dot
        };
        using var font = new Font(Font.FontFamily, 8f);
        using var textBrush = new SolidBrush(Color.FromArgb(255, 200, 120));
        using var backBrush = new SolidBrush(Color.FromArgb(170, 0, 0, 0));

        for (int i = 0; i < _selected.Count; i++)
        {
            var entity = _selected[i];
            var b = _scene.BoundsOf(entity);
            if (!b.IsFinite) continue;

            float x0 = (float)_view.ScreenX(b.MinX), x1 = (float)_view.ScreenX(b.MaxX);
            float y0 = (float)_view.ScreenY(b.MaxY), y1 = (float)_view.ScreenY(b.MinY);
            if (x1 < x0) (x0, x1) = (x1, x0);
            if (y1 < y0) (y0, y1) = (y1, y0);

            bool primary = i == _selected.Count - 1;
            var rect = RectangleF.FromLTRB(x0 - 3, y0 - 3, x1 + 3, y1 + 3);
            g.DrawRectangle(primary ? primaryPen : secondaryPen,
                            rect.X, rect.Y, rect.Width, rect.Height);

            if (!primary) continue;

            string label = $"{entity.Kind} 0x{entity.Handle:X}";
            if (_selected.Count > 1) label += $"  (+{_selected.Count - 1})";
            var size = g.MeasureString(label, font);
            float ly = rect.Y - size.Height - 2;
            if (ly < 0) ly = rect.Bottom + 2;
            g.FillRectangle(backBrush, rect.X, ly, size.Width + 4, size.Height);
            g.DrawString(label, font, textBrush, rect.X + 2, ly);
        }
    }

    private void DrawMarquee(Graphics g)
    {
        if (!_marqueeActive) return;

        int x0 = Math.Min(_marqueeStart.X, _marqueeCurrent.X);
        int y0 = Math.Min(_marqueeStart.Y, _marqueeCurrent.Y);
        int w = Math.Abs(_marqueeCurrent.X - _marqueeStart.X);
        int h = Math.Abs(_marqueeCurrent.Y - _marqueeStart.Y);
        if (w < 1 || h < 1) return;

        // AutoCAD 约定：窗口选择（右向）实线蓝，交叉选择（左向）虚线绿
        Color line = _marqueeCrossing
            ? Color.FromArgb(140, 220, 140)
            : Color.FromArgb(130, 175, 255);

        using var pen = new Pen(line, 1f)
        {
            DashStyle = _marqueeCrossing ? DashStyle.Dash : DashStyle.Solid
        };
        using var fill = new SolidBrush(Color.FromArgb(28, line));
        g.FillRectangle(fill, x0, y0, w, h);
        g.DrawRectangle(pen, x0, y0, w, h);
    }

    protected override void OnMouseWheel(MouseEventArgs e)
    {
        base.OnMouseWheel(e);
        if (_scene == null) return;
        PushViewSnapshotThrottled();
        _view.ZoomAt(e.X, e.Y, e.Delta > 0 ? 1.2 : 1 / 1.2);
        OnViewChanged();
    }

    protected override void OnMouseDown(MouseEventArgs e)
    {
        base.OnMouseDown(e);
        Focus();
        if (_scene == null) return;

        if (e.Button == MouseButtons.Middle)
        {
            // AutoCAD：双击滚轮 = 缩放到图幅（Zoom Extents）
            if (e.Clicks >= 2)
            {
                FitToDrawing();
                return;
            }
            _dragging = true;
            _dragMoved = false;
            _dragOrigin = e.Location;
            _dragLast = e.Location;
            ApplyCanvasCursor();
            return;
        }

        if (e.Button == MouseButtons.Left)
        {
            if (DrawHandleMouseDown(e)) return;
            if (GripHandleMouseDown(e)) return;
            if (MoveHandleMouseDown(e)) return;
            if (BreakHandleMouseDown(e)) return;
            if (TrimHandleMouseDown(e)) return;
            if (ExtendHandleMouseDown(e)) return;
            if (StretchHandleMouseDown(e)) return;
            if (RotateHandleMouseDown(e)) return;
            if (ScaleHandleMouseDown(e)) return;
            if (OffsetHandleMouseDown(e)) return;
            if (MirrorHandleMouseDown(e)) return;
            if (MeasureHandleMouseDown(e)) return;
            if (RadialHandleMouseDown(e)) return;
            if (ChainHandleMouseDown(e)) return;
            _marqueePending = true;
            _marqueeActive = false;
            _marqueeStart = e.Location;
            _marqueeCurrent = e.Location;
        }
    }

    protected override void OnMouseMove(MouseEventArgs e)
    {
        base.OnMouseMove(e);

        _mousePos = e.Location;
        DrawHandleMouseMove(e);
        GripHandleMouseMove(e);
        MoveHandleMouseMove(e);
        BreakHandleMouseMove(e);
        RotateHandleMouseMove(e);
        ScaleHandleMouseMove(e);
        OffsetHandleMouseMove(e);
        MirrorHandleMouseMove(e);
        TrimHandleMouseMove(e);
        ExtendHandleMouseMove(e);
        StretchHandleMouseMove(e);
        MeasureHandleMouseMove(e);
        RadialHandleMouseMove(e);
        ChainHandleMouseMove(e);
        if ((_crosshair || _measureActive || _moveActive || _rotateActive || _scaleActive
             || _offsetActive || _mirrorActive || _trimActive || _radialActive || _chainActive
             || _gripDragging || _drawKind is not null) && _mouseInside) Invalidate();

        if (_scene != null)
        {
            var (wx, wy) = _view.ToWorld(e.X, e.Y);
            CursorMoved?.Invoke(this, (wx, wy));
        }

        if (_dragging)
        {
            int dx = e.X - _dragLast.X, dy = e.Y - _dragLast.Y;
            _dragLast = e.Location;

            if (!_dragMoved
                && Math.Abs(e.X - _dragOrigin.X) + Math.Abs(e.Y - _dragOrigin.Y) >= ClickSlopPx)
            {
                _dragMoved = true;
                dx = e.X - _dragOrigin.X;
                dy = e.Y - _dragOrigin.Y;
            }

            if (_dragMoved && (dx != 0 || dy != 0))
            {
                _view.PanPixels(dx, dy);
                OnViewChanged();
            }
            return;
        }

        if (!_marqueePending) return;

        _marqueeCurrent = e.Location;
        if (!_marqueeActive
            && Math.Abs(e.X - _marqueeStart.X) + Math.Abs(e.Y - _marqueeStart.Y) >= ClickSlopPx)
        {
            _marqueeActive = true;
            _marqueeCrossing = e.X < _marqueeStart.X;
            ApplyCanvasCursor();
        }
        if (_marqueeActive) Invalidate();
    }

    protected override void OnMouseUp(MouseEventArgs e)
    {
        base.OnMouseUp(e);

        if (e.Button == MouseButtons.Middle)
        {
            if (_dragging)
            {
                _dragging = false;
                _dragMoved = false;
            }
            ApplyCanvasCursor();
            return;
        }

        if (e.Button == MouseButtons.Right && ChainHandleFinish()) return;
        if (e.Button == MouseButtons.Right && DrawHandleFinish()) return;

        if (e.Button != MouseButtons.Left) return;

        if (GripHandleMouseUp(e)) return;

        bool wasPending = _marqueePending;
        bool wasActive = _marqueeActive;
        _marqueePending = false;
        _marqueeActive = false;
        ApplyCanvasCursor();

        bool additive = (ModifierKeys & (Keys.Shift | Keys.Control)) != 0;

        if (wasActive)
        {
            CommitMarquee(additive);
            Invalidate();
            return;
        }

        if (wasPending) PickAt(e.X, e.Y, additive);
    }

    private void CommitMarquee(bool additive)
    {
        if (_scene == null) return;

        int x0 = Math.Min(_marqueeStart.X, _marqueeCurrent.X);
        int x1 = Math.Max(_marqueeStart.X, _marqueeCurrent.X);
        int y0 = Math.Min(_marqueeStart.Y, _marqueeCurrent.Y);
        int y1 = Math.Max(_marqueeStart.Y, _marqueeCurrent.Y);
        if (x1 - x0 < 1 || y1 - y0 < 1) return;

        // 屏幕 Y 向下，世界 Y 向上，故上下角点要互换
        var (wxA, wyA) = _view.ToWorld(x0, y0);
        var (wxB, wyB) = _view.ToWorld(x1, y1);
        var rect = new Bounds2(Math.Min(wxA, wxB), Math.Min(wyA, wyB),
                               Math.Max(wxA, wxB), Math.Max(wyA, wyB));

        var hits = EntityHitTest.PickWindow(_scene, rect, _marqueeCrossing);
        SelectEntities(hits, additive);
    }

    public void PickAt(int screenX, int screenY, bool additive = false)
    {
        if (_scene == null) return;
        var (wx, wy) = _view.ToWorld(screenX, screenY);
        double tolerance = PickTolerancePx / Math.Max(_view.Scale, 1e-9);
        var hit = EntityHitTest.Pick(_scene, wx, wy, tolerance);
        if (hit == null)
        {
            if (!additive) ClearSelection();
            return;
        }
        SelectEntities(new List<DwgEntity>(1) { hit }, additive);
    }

    protected override bool ProcessCmdKey(ref Message msg, Keys keyData)
    {
        if (keyData == Keys.Enter && ChainHandleFinish()) return true;
        if (keyData == Keys.Enter && DrawHandleFinish()) return true;

        if (keyData == Keys.Escape)
        {
            if (DrawHandleEscape()) return true;
            if (GripHandleEscape()) return true;
            if (MoveHandleEscape()) return true;
            if (BreakHandleEscape()) return true;
            if (TrimHandleEscape()) return true;
            if (ExtendHandleEscape()) return true;
            if (StretchHandleEscape()) return true;
            if (RotateHandleEscape()) return true;
            if (ScaleHandleEscape()) return true;
            if (OffsetHandleEscape()) return true;
            if (MirrorHandleEscape()) return true;
            if (MeasureHandleEscape()) return true;
            if (RadialHandleEscape()) return true;
            if (ChainHandleEscape()) return true;
            if (_marqueeActive || _marqueePending)
            {
                _marqueeActive = false;
                _marqueePending = false;
                ApplyCanvasCursor();
                Invalidate();
                return true;
            }
            if (_selected.Count > 0)
            {
                ClearSelection();
                return true;
            }
        }
        return base.ProcessCmdKey(ref msg, keyData);
    }

    protected override void OnResize(EventArgs e)
    {
        base.OnResize(e);
        _view.Resize(ClientSize.Width, ClientSize.Height);
        _bitmapDirty = true;
        ViewChanged?.Invoke(this, EventArgs.Empty);
    }

    private void OnViewChanged()
    {
        _bitmapDirty = true;
        ViewChanged?.Invoke(this, EventArgs.Empty);
        Invalidate();
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            _bitmap?.Dispose();
            _bitmap = null;
        }
        base.Dispose(disposing);
    }
}