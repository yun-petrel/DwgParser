// AI生成
using DwgParser.Core.Format;
using DwgParser.Core.Objects;
using DwgParser.Core.Objects.Records;
using DwgParser.Core.Render;
using DwgParser.Rendering;

namespace DwgParser.WinForms;

internal readonly record struct Bounds2(double MinX, double MinY, double MaxX, double MaxY)
{
    public double Width => MaxX - MinX;
    public double Height => MaxY - MinY;
    public bool IsFinite => double.IsFinite(MinX) && double.IsFinite(MinY)
                            && double.IsFinite(MaxX) && double.IsFinite(MaxY);
    public bool Contains(double x, double y, double pad = 0)
        => x >= MinX - pad && x <= MaxX + pad && y >= MinY - pad && y <= MaxY + pad;

    public double DistanceTo(double x, double y)
    {
        double dx = x < MinX ? MinX - x : x > MaxX ? x - MaxX : 0;
        double dy = y < MinY ? MinY - y : y > MaxY ? y - MaxY : 0;
        return Math.Sqrt(dx * dx + dy * dy);
    }
}

internal sealed class DwgScene
{
    private readonly List<DwgEntity> _all;
    private readonly List<DwgEntity> _visible = new();
    private readonly HashSet<ulong> _hiddenLayers = new();
    private readonly HashSet<ulong> _frozenLayers = new();
    private readonly HashSet<ulong> _lockedLayers = new();
    private readonly Dictionary<DwgEntity, Bounds2> _bounds = new();

    /// <summary>当前场景内实体集合（O(1) 判存）。撤销/重做后据此剔除已被删除的实体，
    /// 否则重做 ERASE 会把已不在场景里的对象重新选上。</summary>
    private readonly HashSet<DwgEntity> _present = new();
    private Bounds2? _visibleBounds;
    private readonly Dictionary<ulong, string> _layerNames = new();
    private RenderContext? _ctx;
    private IReadOnlyList<ShxFont>? _bypass;

    private DwgScene(DwgDocument document, DwgObjectReader.WalkResult walk,
                     List<DwgEntity> all, Bounds2 bounds)
    {
        Document = document;
        Walk = walk;
        _all = all;
        _present.UnionWith(all);
        Bounds = bounds;
        SeedLayerStates();
        RefreshVisible();
    }

    /// <summary>
    /// 用 DWG 图层表自带的开关状态初始化运行时集合。
    /// AutoCAD 打开图纸时，图层表里 Off / Frozen 的层就是关/冻的，Locked 的层就是锁的；
    /// 不这么做，前端会把本该看不见的内容全画出来，与 CAD 行为不一致。
    /// 多个标记并存的层同时进多个集合——可见集判断任一命中即排除，重复无害。
    /// </summary>
    private void SeedLayerStates()
    {
        foreach (var layer in Walk.Layers)
        {
            if (layer.Frozen) _frozenLayers.Add(layer.Handle);
            if (layer.Off) _hiddenLayers.Add(layer.Handle);
            if (layer.Locked) _lockedLayers.Add(layer.Handle);
        }
    }

    public DwgDocument Document { get; }
    public DwgObjectReader.WalkResult Walk { get; }
    public string FilePath => Document.FilePath;

    public string DisplayName => Path.GetFileName(FilePath);

    public IReadOnlyList<DwgEntity> AllEntities => _all;

    public IReadOnlyList<DwgEntity> VisibleEntities => _visible;

    public Bounds2 Bounds { get; }

    public int IndexOfEntity(DwgEntity entity) => _all.IndexOf(entity);

    /// <summary>实体是否仍在场景内（删除后为 false，撤销删除后恢复 true）。</summary>
    public bool Contains(DwgEntity entity) => _present.Contains(entity);

    /// <summary>
    /// 批量移除实体（ERASE）。按索引降序删，避免删一个就整体前移、后续索引全部失效；
    /// 一次重算可见集，框选上万实体删除不会逐条刷新。
    /// </summary>
    public void RemoveEntities(IReadOnlyList<DwgEntity> entities)
    {
        var indices = new List<int>(entities.Count);
        foreach (var e in entities)
        {
            int i = _all.IndexOf(e);
            if (i >= 0) indices.Add(i);
        }
        indices.Sort();
        for (int k = indices.Count - 1; k >= 0; k--)
        {
            var removed = _all[indices[k]];
            _bounds.Remove(removed);
            _present.Remove(removed);
            _all.RemoveAt(indices[k]);
        }
        RefreshVisible();
    }

    /// <summary>
    /// 按删除时记录的原始索引把实体插回（撤销 ERASE）。
    /// 升序逐个插入即回到原布局：先插回 idx1 会让后续元素右移一位，idx2 于是重新对齐。
    /// </summary>
    public void RestoreEntities(IReadOnlyList<DwgEntity> entities, IReadOnlyList<int> indices)
    {
        var pairs = new List<(int Index, DwgEntity Entity)>(entities.Count);
        for (int i = 0; i < entities.Count; i++)
            pairs.Add((indices[i], entities[i]));
        pairs.Sort((a, b) => a.Index.CompareTo(b.Index));

        foreach (var (index, entity) in pairs)
        {
            _all.Insert(Math.Clamp(index, 0, _all.Count), entity);
            _present.Add(entity);
        }

        RefreshVisible();
    }

    public static DwgScene Load(string path)
    {
        var doc = DwgDocument.Load(path);
        var walk = doc.GetObjects();
        var all = FrameRenderer.CollectAllEntities(walk);

        var frame = FrameRenderer.DetectFrame(walk, all);
        double minX, minY, maxX, maxY;
        if (frame is { } f)
        {
            (minX, minY, maxX, maxY) = f;
        }
        else
        {
            FrameRenderer.ComputeBounds(all, out minX, out minY, out maxX, out maxY);
            if (FrameRenderer.IsBlankBounds(minX, minY, maxX, maxY))
                (minX, minY, maxX, maxY) = (0, 0, 100, 100);
        }
        return new DwgScene(doc, walk, all, new Bounds2(minX, minY, maxX, maxY));
    }


    public LayerTable Layers => Walk.Layers;

    public string LayerNameOf(ulong handle)
    {
        if (_layerNames.TryGetValue(handle, out var cached)) return cached;
        string name = Walk.Layers.Find(handle)?.Name is { Length: > 0 } n ? n : $"图层:{handle:X}";
        _layerNames[handle] = name;
        return name;
    }

    public bool IsLayerHidden(ulong handle) => _hiddenLayers.Contains(handle);

    public bool IsLayerFrozen(ulong handle) => _frozenLayers.Contains(handle);

    public bool IsLayerLocked(ulong handle) => _lockedLayers.Contains(handle);

    /// <summary>
    /// 当前锁定层句柄集合（只读视图）。渲染器据此决定哪些实体淡显。
    /// 暴露只读接口而非 HashSet，避免调用方绕过 SetLayerLocked 改集合。
    /// </summary>
    public IReadOnlySet<ulong> LockedLayers => _lockedLayers;

    /// <summary>
    /// 锁定/解锁。锁定不改变可见性与可选性，因此不触发 RefreshVisible——
    /// 它限制的只是编辑，不是画面上能看见什么。
    /// </summary>
    public bool SetLayerLocked(ulong handle, bool locked)
        => locked ? _lockedLayers.Add(handle) : _lockedLayers.Remove(handle);

    /// <summary>
    /// 该实体当前是否可编辑。锁定层上的对象在 AutoCAD 里可显示、可选、可捕捉，
    /// 但任何改属性的动作都会被拒（提示 "n was on a locked layer"）。
    /// 这里只回答「能不能改」，跳过与报数由调用方决定。
    /// </summary>
    public bool IsEditable(DwgEntity entity) => !_lockedLayers.Contains(entity.LayerHandle);

    /// <summary>
    /// 把实体移到指定图层。不自动刷新可见集：批量改动后由调用方统一 RefreshVisibility()，
    /// 避免每次改一个实体就整表重扫。
    /// </summary>
    public bool MoveEntityToLayer(DwgEntity entity, ulong layerHandle)
    {
        if (entity.LayerHandle == layerHandle) return false;
        entity.LayerHandle = layerHandle;
        return true;
    }

    /// <summary>
    /// 设置实体的 ACI 颜色（1–255，256 = ByLayer）。
    /// 必须一并清掉 TrueColor：渲染侧只要真彩标志还在，就会走真彩分支，改 ACI 等于没改。
    /// </summary>
    public bool SetEntityColor(DwgEntity entity, short aci)
    {
        if (entity.ColorIndex == aci && !entity.HasTrueColor) return false;
        entity.ColorIndex = aci;
        entity.HasTrueColor = false;
        entity.TrueColor = 0;
        return true;
    }

    /// <summary>改层后重算可见集（落到隐藏层的实体会从 VisibleEntities 移除）。</summary>
    public void RefreshVisibility() => RefreshVisible();

    public bool SetLayerHidden(ulong handle, bool hidden)
    {
        bool changed = hidden ? _hiddenLayers.Add(handle) : _hiddenLayers.Remove(handle);
        if (changed) RefreshVisible();
        return changed;
    }

    /// <summary>
    /// 冻结/解冻。AutoCAD 里冻结与关闭的实质差别是「是否参与重生成」——
    /// 在本项目对应为 VisibleBounds：冻结层不计入 ZOOM Extents 的范围。
    /// </summary>
    public bool SetLayerFrozen(ulong handle, bool frozen)
    {
        bool changed = frozen ? _frozenLayers.Add(handle) : _frozenLayers.Remove(handle);
        if (changed) RefreshVisible();
        return changed;
    }

    public void ShowAllLayers()
    {
        if (_hiddenLayers.Count == 0 && _frozenLayers.Count == 0) return;
        _hiddenLayers.Clear();
        _frozenLayers.Clear();
        RefreshVisible();
    }

    public void ShowOnlyLayer(ulong? handle)
    {
        bool changed = false;
        var seen = new HashSet<ulong>();

        void Apply(ulong h)
        {
            if (!seen.Add(h)) return;
            bool hide = handle is { } only && h != only;
            changed |= hide ? _hiddenLayers.Add(h) : _hiddenLayers.Remove(h);
        }

        foreach (var e in _all) Apply(e.LayerHandle);
        foreach (var layer in Walk.Layers) Apply(layer.Handle);

        if (changed) RefreshVisible();
    }

    private void RefreshVisible()
    {
        _visible.Clear();
        foreach (var e in _all)
            if (!_hiddenLayers.Contains(e.LayerHandle) && !_frozenLayers.Contains(e.LayerHandle))
                _visible.Add(e);
        _visibleBounds = null;
    }

    /// <summary>
    /// 可见实体的包围盒。AutoCAD 的 ZOOM Extents 忽略冻结层与关闭层，这里与之对齐——
    /// 冻结层即使内容远在图幅之外，也不会把视野拉到很远。
    /// 惰性求值 + 缓存，RefreshVisible 时失效；无可见实体时回退整体图幅，
    /// 否则 Fit 到空集会得到退化矩形，视图直接飞掉。
    /// </summary>
    public Bounds2 VisibleBounds()
    {
        if (_visibleBounds is { } cached) return cached;

        double minX = double.MaxValue, minY = double.MaxValue;
        double maxX = double.MinValue, maxY = double.MinValue;
        foreach (var e in _visible)
        {
            var b = BoundsOf(e);
            if (!b.IsFinite) continue;
            if (b.MinX < minX) minX = b.MinX;
            if (b.MinY < minY) minY = b.MinY;
            if (b.MaxX > maxX) maxX = b.MaxX;
            if (b.MaxY > maxY) maxY = b.MaxY;
        }

        var result = minX <= maxX && minY <= maxY
            ? new Bounds2(minX, minY, maxX, maxY)
            : Bounds;
        _visibleBounds = result;
        return result;
    }


    public Bounds2 BoundsOf(DwgEntity entity)
    {
        if (_bounds.TryGetValue(entity, out var b)) return b;
        b = MeasureBounds(entity);
        _bounds[entity] = b;
        return b;
    }

    private Bounds2 MeasureBounds(DwgEntity entity)
    {
        if (TextExtent.IsTextFamily(entity.Kind)
            && TextExtent.BoxOf(entity, Ctx, TextBackends.Current, BypassFonts) is { } tb
            && double.IsFinite(tb.MinX) && double.IsFinite(tb.MinY)
            && double.IsFinite(tb.MaxX) && double.IsFinite(tb.MaxY))
        {
            return new Bounds2(tb.MinX, tb.MinY, tb.MaxX, tb.MaxY);
        }
        var single = new List<DwgEntity>(1) { entity };
        FrameRenderer.ComputeBounds(single, out double minX, out double minY, out double maxX, out double maxY);
        return new Bounds2(minX, minY, maxX, maxY);
    }

    private RenderContext Ctx => _ctx ??= new RenderContext(Walk);

    private IReadOnlyList<ShxFont>? BypassFonts => _bypass ??= ShxFontResolver.BypassFonts(Walk.SourceData);

    public void InvalidateBounds(DwgEntity entity) => _bounds.Remove(entity);

    public void InvalidateAllBounds() => _bounds.Clear();

    public string Describe(DwgEntity e)
        => $"0x{e.Handle:X6}  {e.Kind}  色{e.ColorIndex}  {LayerNameOf(e.LayerHandle)}";
}
