// AI生成
using DwgParser.Core.Objects;
using DwgParser.Core.Render;

namespace DwgParser.WinForms;

/// <summary>
/// 绘图命令（LINE / CIRCLE / ARC / RECTANG / PLINE）。分工与 MOVE/COPY 一致：画布只管鼠标取点与预览，
/// 主窗体负责把点变成实体、入场景、入撤销栈、刷新选择与列表——画布不碰图纸状态（当前图层等）。
/// </summary>
internal sealed partial class MainForm
{
    /// <summary>画布编辑类事件订阅。从 MainForm.cs 挪到这里：那边已经贴着 G5 的 800 行天花板。</summary>
    private void WireCanvasEditEvents()
    {
        _canvas.MeasureReport += (_, text) => _statusCursor.Text = text;
        _canvas.MoveRequested += CompleteTransform;
        _canvas.MoveCancelled += CancelTransform;
        _canvas.BreakRequested += CompleteBreak;
        _canvas.BreakCancelled += CancelBreak;
        _canvas.ExtendPicked += CompleteExtend;
        _canvas.ExtendCancelled += CancelExtend;
        _canvas.StretchRequested += CompleteStretch;
        _canvas.StretchCancelled += CancelStretch;
        _canvas.TrimPicked += CompleteTrim;
        _canvas.TrimCancelled += CancelTrim;
        _canvas.RotateRequested += CompleteRotate;
        _canvas.RotateCancelled += CancelRotate;
        _canvas.ScaleRequested += CompleteScale;
        _canvas.ScaleCancelled += CancelScale;
        _canvas.OffsetPointPicked += CompleteOffset;
        _canvas.OffsetCancelled += CancelOffset;
        _canvas.MirrorRequested += CompleteMirror;
        _canvas.MirrorCancelled += CancelMirror;
        _canvas.GripRequested += OnGripCommitted;
        _canvas.GripCancelled += OnGripCancelled;
        _canvas.DrawCompleted += OnDrawCompleted;
        _canvas.DrawCancelled += OnDrawCancelled;
        _canvas.RadialDimRequested += CompleteRadialDim;
        _canvas.RadialDimCancelled += CancelRadialDim;
        _canvas.ChainDimBuilt += OnChainDimBuilt;
        _canvas.ChainDimFinished += FinishChainDim;
    }

    private void BeginDraw(DrawKind kind)
    {
        if (_scene == null)
        {
            _statusCursor.Text = $"{KindName(kind)}：当前没有打开的图纸";
            return;
        }

        _btnMeasure.Checked = false; // 取点语义互斥：绘制与测距不能同时吃左键
        _canvas.MoveActive = false;   // 平移/旋转的取点也必须让位，否则左键先被它们吃掉
        _canvas.RotateActive = false;
        _canvas.ScaleActive = false;
        _canvas.OffsetActive = false;
        _canvas.MirrorActive = false;
        _canvas.RadialActive = false;
        _canvas.ChainActive = false;
        _canvas.BeginDraw(kind);
        _statusCursor.Text = kind switch
        {
            DrawKind.Line => "LINE：指定第一点（Enter / Esc / 右键结束）",
            DrawKind.Circle => "CIRCLE：指定圆心（Esc 取消）",
            DrawKind.Rect => "RECTANG：指定第一个角点（Esc 取消）",
            DrawKind.Pline => "PLINE：指定起点（Enter / Esc / 右键结束）",
            DrawKind.DimLinear => "DIMLINEAR：指定第一条延伸线原点（Esc 取消）",
            DrawKind.DimAligned => "DIMALIGNED：指定第一条延伸线原点（Esc 取消）",
            DrawKind.DimAngular => "DIMANGULAR：指定角的顶点（顶点 → 第一边端点 → 第二边端点 → 标注弧位置）",
            DrawKind.DimOrdinate => "DIMORDINATE：指定基准点（基准点 → 被标点 → 引线端点）",
            DrawKind.DimAngular2 => "DIMANGULAR2：指定第一条线第一点（各线两个端点）",
            _ => "ARC：指定起点（三点弧：起点 → 弧上一点 → 终点）"
        };
    }

    /// <summary>画布取点完成后建实体并入栈。几何无效（零长度/零半径/三点共线）时只提示，不建半成品。</summary>
    private void OnDrawCompleted(DrawKind kind, IReadOnlyList<Vec2> points)
    {
        if (_scene == null) return;

        var entity = BuildDrawnEntity(kind, points);
        if (entity is null)
        {
            _statusCursor.Text = kind switch
            {
                DrawKind.DimLinear or DrawKind.DimAligned
                    => $"{KindName(kind)}：两点重合或标注方向没有间距，未创建",
                DrawKind.DimAngular
                    => $"{KindName(kind)}：两边共线或标注弧位置与顶点重合，未创建",
                DrawKind.DimOrdinate
                    => $"{KindName(kind)}：引线端点与被标点重合，或基准点与被标点该轴坐标相同，未创建",
                DrawKind.DimAngular2
                    => $"{KindName(kind)}：两条线平行/共线或线端点重合，未创建",
                _ => $"{KindName(kind)}：取点无效（零长度、零半径或三点共线），已忽略"
            };
            return;
        }

        var unit = new AppendEditUnit(KindName(kind));
        unit.Record(_scene.AllEntities.Count, entity);
        unit.Apply(_scene, undo: false);
        _editHistory.Push(unit);

        // 新对象即当前选择：画完能立刻改属性/继续夹点调整，符合 CAD 手感
        _canvas.SelectEntities(new List<DwgEntity> { entity }, false);
        RefreshEntityList();
        _canvas.InvalidateRender();
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        _statusCursor.Text = $"{KindName(kind)}：已创建 1 个实体（Ctrl+Z 可撤销）"
            + (kind is DrawKind.Line or DrawKind.Pline ? "；继续指定下一点，Enter / Esc 结束" : "");
    }

    private void OnDrawCancelled(DrawKind kind)
    {
        _statusCursor.Text = $"{KindName(kind)}：已结束";
    }

    private static string KindName(DrawKind kind) => kind switch
    {
        DrawKind.Line => "LINE",
        DrawKind.Circle => "CIRCLE",
        DrawKind.Rect => "RECTANG",
        DrawKind.Pline => "PLINE",
        DrawKind.DimLinear => "DIMLINEAR",
        DrawKind.DimAligned => "DIMALIGNED",
        DrawKind.DimAngular => "DIMANGULAR",
        DrawKind.DimOrdinate => "DIMORDINATE",
        DrawKind.DimAngular2 => "DIMANGULAR2",
        _ => "ARC"
    };

    private DwgEntity? BuildDrawnEntity(DrawKind kind, IReadOnlyList<Vec2> points)
    {
        var e = new DwgEntity
        {
            ColorIndex = 256,                   // ByLayer：新对象随层，与 CAD 默认一致
            LayerHandle = DefaultLayerHandle()
        };

        switch (kind)
        {
            case DrawKind.Line:
            {
                if (points.Count < 2 || points[0] == points[1]) return null;
                e.Kind = DwgEntityType.Line;
                e.Start = points[0];
                e.End = points[1];
                return e;
            }

            case DrawKind.Circle:
            {
                if (points.Count < 2) return null;
                double r = Distance(points[0], points[1]);
                if (!double.IsFinite(r) || r <= 0) return null;
                e.Kind = DwgEntityType.Circle;
                e.Center = points[0];
                e.Radius = r;
                return e;
            }

            case DrawKind.Rect:
            {
                if (points.Count < 2) return null;
                var p0 = points[0];
                var p2 = points[1];
                if (p0.X == p2.X || p0.Y == p2.Y) return null; // 宽或高为零：退化矩形不建
                e.Kind = DwgEntityType.LwPolyline;
                e.Closed = true;
                e.Points.Add(p0);
                e.Points.Add(new Vec2(p2.X, p0.Y));
                e.Points.Add(p2);
                e.Points.Add(new Vec2(p0.X, p2.Y));
                return e;
            }

            case DrawKind.Pline:
            {
                if (points.Count < 2) return null;
                bool anySegment = false;
                for (int i = 1; i < points.Count; i++)
                    if (points[i] != points[i - 1]) { anySegment = true; break; }
                if (!anySegment) return null; // 所有点重合：零长度多段线不建
                e.Kind = DwgEntityType.LwPolyline;
                foreach (var p in points) e.Points.Add(p);
                return e;
            }

            case DrawKind.DimLinear:
            case DrawKind.DimAligned:
            {
                if (points.Count < 3) return null;
                DwgEntity? dim;
                if (kind == DrawKind.DimLinear)
                {
                    if (!DimensionLinearBuilder.TryBuild(points[0], points[1], points[2],
                            out dim, out _, out _)) return null;
                }
                else
                {
                    if (!DimensionLinearBuilder.TryBuildAligned(points[0], points[1], points[2],
                            out dim, out _)) return null;
                }
                if (dim is null) return null;
                dim.ColorIndex = e.ColorIndex;      // 跟随层色，与其它绘图命令一致
                dim.LayerHandle = e.LayerHandle;
                return dim;
            }

            case DrawKind.DimAngular:
            {
                if (points.Count < 4) return null;
                if (!DimensionAngularBuilder.TryBuild(points[0], points[1], points[2], points[3],
                        out var angDim, out _) || angDim is null) return null;
                angDim.ColorIndex = e.ColorIndex;
                angDim.LayerHandle = e.LayerHandle;
                return angDim;
            }

            case DrawKind.DimOrdinate:
            {
                if (points.Count < 3) return null;
                if (!DimensionOrdinateBuilder.TryBuild(points[0], points[1], points[2],
                        out var ordDim, out _, out _) || ordDim is null) return null;
                ordDim.ColorIndex = e.ColorIndex;
                ordDim.LayerHandle = e.LayerHandle;
                return ordDim;
            }

            case DrawKind.DimAngular2:
            {
                if (points.Count < 4) return null;
                if (!DimensionAngular2LineBuilder.TryBuild(points[0], points[1], points[2], points[3],
                        out var lnDim, out _) || lnDim is null) return null;
                lnDim.ColorIndex = e.ColorIndex;
                lnDim.LayerHandle = e.LayerHandle;
                return lnDim;
            }

            default:
            {
                if (points.Count < 3) return null;
                if (ArcMath.TrySolve(points[0], points[1], points[2]) is not { } arc) return null;
                e.Kind = DwgEntityType.Arc;
                e.Center = new Vec2(arc.Cx, arc.Cy);
                e.Radius = arc.Radius;
                e.StartAngle = arc.StartAngle;
                e.EndAngle = arc.EndAngle;
                return e;
            }
        }
    }

    /// <summary>
    /// 新对象的默认图层：优先跟当前选中对象同层（用户视线在哪就画在哪），
    /// 否则落到图纸的 "0" 层，再不行取层表第一个——总比 LayerHandle=0 这种悬空值强。
    /// </summary>
    private ulong DefaultLayerHandle()
    {
        if (_canvas.Selected is { } selected) return selected.LayerHandle;
        if (_scene == null) return 0;

        ulong first = 0;
        bool hasFirst = false;
        foreach (var layer in _scene.Layers)
        {
            if (!hasFirst)
            {
                first = layer.Handle;
                hasFirst = true;
            }
            if (layer.Name == "0") return layer.Handle;
        }
        return hasFirst ? first : 0;
    }

    private static double Distance(Vec2 a, Vec2 b)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        return Math.Sqrt(dx * dx + dy * dy);
    }
}