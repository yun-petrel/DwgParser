// AI生成
using DwgParser.Core.IO;

namespace DwgParser.Core.Objects;

internal static class SyntheticDrawingBuilder
{
    public const double RefRectWidth = 13.090303862899901;
    public const double RefTextHeight = 2.5;
    public const double RefExtentsHeight = 3.2960893854748625;
    public const double RefExtentsWidth = 13.090303862899901;
    public const string RefMText = "大家好！";

    public static readonly double[] RefRectX =
        { 9.137087793335148, -0.23353104941371505, -0.23353104941371505, 9.137087793335148 };
    public static readonly double[] RefRectY =
        { 6.0460515508320665, 6.0460515508320665, -0.17242636972395786, -0.17242636972395786 };

    public readonly record struct Result(ulong MTextHandle, ulong PolylineHandle, ulong HostBlockHeader);

    public static Result Append(DwgObjectReader.WalkResult walk,
        bool withMText = true, bool withPolyline = true,
        System.Text.Encoding? legacyEncoding = null)
    {
        if (walk.Records.Count == 0) throw new InvalidOperationException("空遍历结果，无法定位宿主块头。");
        ulong ms = ResolveModelSpace(walk);
        var (layer, style, colorPoly, colorText) = PickStyleAndLayer(walk);
        ulong next = walk.Records.Max(r => r.Handle) + 1;
        ulong hMText = 0, hRect = 0;
        var added = new List<ulong>(2);

        if (withMText)
        {
            hMText = next++;
            walk.Records.Add(NewMTextRecord(hMText, ms, layer, style, colorText,
                walk.Records[0].SourceVersion, 0, 0, RefMText, RefTextHeight, legacyEncoding));
            added.Add(hMText);
        }

        if (withPolyline)
        {
            hRect = next;
            walk.Records.Add(new DwgObjectRecord
            {
                Handle = hRect, TypeCode = 0x4D, LogicalType = 0x4D,
                Kind = DwgObjectRecordKind.Entity, SourceVersion = walk.Records[0].SourceVersion,
                OwnerHandle = ms, LayerHandle = layer, EntMode = 2, ColorIndex = colorPoly,
                HasSyntheticFrame = true,
                Synthetic = new SyntheticFrame
                {
                    Kind = SynthEntityKind.LwPolyline,
                    Polyline = new SyntheticPolyline
                    {
                        Closed = true,
                        X = (double[])RefRectX.Clone(),
                        Y = (double[])RefRectY.Clone(),
                    },
                },
            });
            added.Add(hRect);
        }

        BlockHeaderOwnedSync.AttachToDecodedVectors(walk, added);
        WriteSideEdits.MarkObjectStreamEdited();
        WriteSideEdits.SetEditedWalk(walk);

        return new Result(hMText, hRect, ms);
    }

    public static ulong AppendMText(DwgObjectReader.WalkResult walk, double x, double y,
        string text, double height, System.Text.Encoding? legacyEncoding = null,
        DwgVersion? target = null)
    {
        if (walk.Records.Count == 0) throw new InvalidOperationException("空遍历结果，无法定位宿主块头。");
        ulong ms = ResolveModelSpace(walk);
        var (layer, style, _, colorText) = PickStyleAndLayer(walk);
        ulong h = walk.Records.Max(r => r.Handle) + 1;
        if (target is { } tg && tg.IsR2000())
        {
            var src = walk.SourceData ?? Array.Empty<byte>();
            var btr = walk.Records.FirstOrDefault(r => r.Handle == ms);
            if (btr is null) return 0;
            int headWidth = BlockHeaderOwnedSync.ChainHeadRefWidth(src, btr);
            if (headWidth > 0 && h >> (headWidth * 8) != 0) h = HandleFittingWidth(walk, headWidth);
        }
        if (h == 0) return 0;
        var rec = NewMTextRecord(h, ms, layer, style, colorText,
            walk.Records[0].SourceVersion, x, y, text, height, legacyEncoding, target);
        return FinishAppend(walk, rec, ms, h, DwgEntityType.MText, text, target);
    }

    /// <summary>
    /// 新增一枚多段线（LwPolyline 合成帧）。顶点按给定 X/Y 逐点写入；闭合与否由 closed 定。
    /// 与 <see cref="AppendMText"/> 共用 <see cref="FinishAppend"/>：R2000 须先把宿主链首改成新句柄，
    /// 否则新帧无人认领、回读即失。
    /// </summary>
    public static ulong AppendPolyline(DwgObjectReader.WalkResult walk, double[] x, double[] y,
        bool closed, DwgVersion? target = null)
        => AppendPolylineFrame(walk, new SyntheticPolyline
        {
            Closed = closed,
            X = (double[])x.Clone(),
            Y = (double[])y.Clone(),
        }, target);

    /// <summary>
    /// 按一整枚合成几何新增多段线：凸度/顶点起止宽/常数宽/高程/厚度/拉伸/闭合全部照给的写。
    /// 复制既有实体时要靠这一版——只给顶点表会把弧段（凸度）与带宽丢掉。
    /// <paramref name="layerHandle"/> / <paramref name="colorIndex"/> 为 0 时沿用
    /// <see cref="PickStyleAndLayer"/> 的取法（addPolyline 口径）；非 0 则照抄（copyEntity 要继承原件样式）。
    /// </summary>
    public static ulong AppendPolylineFrame(DwgObjectReader.WalkResult walk, SyntheticPolyline poly,
        DwgVersion? target = null, ulong layerHandle = 0, short colorIndex = 0)
    {
        if (walk.Records.Count == 0) throw new InvalidOperationException("空遍历结果，无法定位宿主块头。");
        if (poly.X.Length != poly.Y.Length || poly.X.Length < 2) return 0;
        ulong ms = ResolveModelSpace(walk);
        var (layer, _, colorPoly, _) = PickStyleAndLayer(walk);
        ulong h = NextHandle(walk, ms, target);
        if (h == 0) return 0;
        var rec = new DwgObjectRecord
        {
            Handle = h, TypeCode = 0x4D, LogicalType = 0x4D,
            Kind = DwgObjectRecordKind.Entity, SourceVersion = walk.Records[0].SourceVersion,
            OwnerHandle = ms, LayerHandle = layerHandle != 0 ? layerHandle : layer, EntMode = 2,
            NoLinks = !(target is { } t2 && t2.IsR2000()),
            ColorIndex = colorIndex != 0 ? colorIndex : colorPoly,
            HasSyntheticFrame = true,
            Synthetic = new SyntheticFrame
            {
                Kind = SynthEntityKind.LwPolyline,
                Polyline = poly,
            },
        };
        return FinishAppend(walk, rec, ms, h, DwgEntityType.LwPolyline, null, target);
    }

    /// <summary>新增一枚直线（LINE 合成帧）。</summary>
    public static ulong AppendLine(DwgObjectReader.WalkResult walk,
        double sx, double sy, double sz, double ex, double ey, double ez, DwgVersion? target = null,
        ulong layerHandle = 0, short colorIndex = 0)
        => AppendEntityFrame(walk, 0x13, DwgEntityType.Line,
            new SyntheticFrame
            {
                Kind = SynthEntityKind.Line,
                Line = new SyntheticLine
                {
                    StartX = sx, StartY = sy, StartZ = sz,
                    EndX = ex, EndY = ey, EndZ = ez,
                },
            }, target, layerHandle, colorIndex);

    /// <summary>新增一枚圆（CIRCLE 合成帧）。</summary>
    public static ulong AppendCircle(DwgObjectReader.WalkResult walk,
        double cx, double cy, double cz, double radius, double thickness, DwgVersion? target = null,
        ulong layerHandle = 0, short colorIndex = 0)
        => AppendEntityFrame(walk, 0x12, DwgEntityType.Circle,
            new SyntheticFrame
            {
                Kind = SynthEntityKind.Circle,
                Circle = new SyntheticCircle
                {
                    CenterX = cx, CenterY = cy, CenterZ = cz,
                    Radius = radius, Thickness = thickness,
                },
            }, target, layerHandle, colorIndex);

    /// <summary>新增一枚圆弧（ARC 合成帧），起止角为弧度。</summary>
    public static ulong AppendArc(DwgObjectReader.WalkResult walk,
        double cx, double cy, double cz, double radius, double startAngle, double endAngle,
        double thickness, DwgVersion? target = null, ulong layerHandle = 0, short colorIndex = 0)
        => AppendEntityFrame(walk, 0x11, DwgEntityType.Arc,
            new SyntheticFrame
            {
                Kind = SynthEntityKind.Arc,
                Arc = new SyntheticArc
                {
                    CenterX = cx, CenterY = cy, CenterZ = cz,
                    Radius = radius, Thickness = thickness,
                    StartAngle = startAngle, EndAngle = endAngle,
                },
            }, target, layerHandle, colorIndex);

    /// <summary>
    /// 新帧的公共外壳：族码、属主（模型空间）、层与颜色、合成几何。
    /// <paramref name="layerHandle"/> / <paramref name="colorIndex"/> 为 0 时沿用
    /// <see cref="PickStyleAndLayer"/> 的取法（新增类算子的既有口径）；非 0 则照抄（复制要继承原件样式）。
    /// </summary>
    private static ulong AppendEntityFrame(DwgObjectReader.WalkResult walk, short typeCode,
        DwgEntityType kind, SyntheticFrame frame, DwgVersion? target,
        ulong layerHandle = 0, short colorIndex = 0)
    {
        if (walk.Records.Count == 0) throw new InvalidOperationException("空遍历结果，无法定位宿主块头。");
        ulong ms = ResolveModelSpace(walk);
        var (layer, _, colorPoly, _) = PickStyleAndLayer(walk);
        ulong h = NextHandle(walk, ms, target);
        if (h == 0) return 0;
        var rec = new DwgObjectRecord
        {
            Handle = h, TypeCode = typeCode, LogicalType = typeCode,
            Kind = DwgObjectRecordKind.Entity, SourceVersion = walk.Records[0].SourceVersion,
            OwnerHandle = ms, LayerHandle = layerHandle != 0 ? layerHandle : layer, EntMode = 2,
            NoLinks = !(target is { } t && t.IsR2000()),
            ColorIndex = colorIndex != 0 ? colorIndex : colorPoly,
            HasSyntheticFrame = true, Synthetic = frame,
        };
        return FinishAppend(walk, rec, ms, h, kind, null, target);
    }

    /// <summary>新帧句柄：现有最大 +1；R2000 目标若链首位宽装不下，退到能装下的最小空闲句柄。</summary>
    private static ulong NextHandle(DwgObjectReader.WalkResult walk, ulong ms, DwgVersion? target)
    {
        ulong h = walk.Records.Max(r => r.Handle) + 1;
        if (target is not { } tg || !tg.IsR2000()) return h;
        var btr = walk.Records.FirstOrDefault(r => r.Handle == ms);
        if (btr is null) return 0;
        int headWidth = BlockHeaderOwnedSync.ChainHeadRefWidth(
            walk.SourceData ?? Array.Empty<byte>(), btr);
        if (headWidth > 0 && h >> (headWidth * 8) != 0) h = HandleFittingWidth(walk, headWidth);
        return h;
    }

    /// <summary>新增帧的统一收尾：链首改指、入列、owned 登记、标脏。</summary>
    private static ulong FinishAppend(DwgObjectReader.WalkResult walk, DwgObjectRecord rec,
        ulong ms, ulong h, DwgEntityType kind, string? text, DwgVersion? target)
    {
        if (target is { } tg && tg.IsR2000())
        {
            var btr = walk.Records.FirstOrDefault(r => r.Handle == ms);
            if (btr is null) return 0;
            ulong? oldFirst = BlockHeaderOwnedSync.TryRetargetChainHead(
                walk.SourceData ?? Array.Empty<byte>(), btr, h);
            if (oldFirst is null) return 0;
            btr.DataRegionRewritten = true;
            rec.NoLinks = false;
            rec.PrevRef = new DwgHandleReference(4, 0);
            rec.NextRef = new DwgHandleReference(4, oldFirst.Value);
        }
        walk.Records.Add(rec);
        if (target is { } tg3 && !tg3.IsR2000()
            && walk.Records.FirstOrDefault(r => r.Handle == ms)?.BlockOwnedHandles is null)
            walk.Entities.Add(new DwgEntity { Handle = h, Kind = kind, OwnerHandle = ms,
                TextValue = text ?? "" });
        BlockHeaderOwnedSync.AttachToDecodedVectors(walk, new[] { h });
        WriteSideEdits.MarkObjectStreamEdited();
        WriteSideEdits.SetEditedWalk(walk);
        return h;
    }

    private static ulong HandleFittingWidth(DwgObjectReader.WalkResult walk, int widthBytes)
    {
        var used = new HashSet<ulong>(walk.Records.Select(r => r.Handle));
        ulong cap = widthBytes >= 8 ? ulong.MaxValue : (1UL << (widthBytes * 8)) - 1;
        for (ulong h = 2; h <= cap; h++)
            if (!used.Contains(h)) return h;
        return 0;
    }

    private static DwgObjectRecord NewMTextRecord(ulong handle, ulong owner, ushort layer,
        ulong style, short color, DwgVersion srcVer, double x, double y, string text,
        double height, System.Text.Encoding? legacyEncoding, DwgVersion? target = null)
        => new()
        {
            Handle = handle, TypeCode = 0x2C, LogicalType = 0x2C,
            Kind = DwgObjectRecordKind.Entity, SourceVersion = srcVer,
            OwnerHandle = owner, LayerHandle = layer,
            EntMode = 2, NoLinks = !(target is { } tg && tg.IsR2000()), ColorIndex = color,
            HasStyleSlot = true, StyleRef = new DwgHandleReference(5, style),
            HasSyntheticFrame = true,
            Synthetic = new SyntheticFrame
            {
                Kind = SynthEntityKind.MText,
                MText = new SyntheticMText
                {
                    InsX = x, InsY = y, InsZ = 0,
                    ExtrusionX = 0, ExtrusionY = 0, ExtrusionZ = 1,
                    XAxisX = 1, XAxisY = 0, XAxisZ = 0,
                    RectWidth = RefRectWidth,
                    TextHeight = height,
                    Attachment = 1,
                    FlowDir = 0,
                    ExtentsHeight = RefExtentsHeight,
                    ExtentsWidth = RefExtentsWidth,
                    Text = text,
                    LegacyEncoding = legacyEncoding,
                },
            },
        };

    private static ulong ResolveModelSpace(DwgObjectReader.WalkResult walk)
    {
        if (walk.ModelSpaceHandle != 0) return walk.ModelSpaceHandle;
        return walk.Entities.Where(e => e.OwnerHandle != 0)
            .GroupBy(e => e.OwnerHandle).OrderByDescending(g => g.Count())
            .FirstOrDefault()?.Key ?? 0;
    }

    private static (ushort Layer, ulong Style, short ColorPoly, short ColorText) PickStyleAndLayer(DwgObjectReader.WalkResult walk)
    {
        var donor = walk.Entities.FirstOrDefault(e => e.TextStyleHandle != 0)
            ?? walk.Entities.FirstOrDefault(e => e.LayerHandle != 0)
            ?? walk.Entities.FirstOrDefault();
        ushort layer = donor is { LayerHandle: not 0 } ? (ushort)donor.LayerHandle : (ushort)0x10;
        ulong style = donor is { TextStyleHandle: not 0 } ? donor.TextStyleHandle : 0x11;
        short Follow(Func<DwgEntity, bool> pred)
        {
            var d = walk.Entities.FirstOrDefault(pred) ?? donor;
            return d is not null && d.ColorIndex is > 0 and < 256 ? d.ColorIndex : (short)256;
        }
        short colorPoly = Follow(e => e.Kind == DwgEntityType.LwPolyline);
        short colorText = Follow(e => e.Kind is DwgEntityType.Text or DwgEntityType.MText);
        return (layer, style, colorPoly, colorText);
    }
}
