// AI生成
using System;
using System.Collections.Generic;
using System.Linq;
using DwgParser.Core.Objects;

namespace DwgParser.Core.Format;

public static partial class DwgEditor
{
    /// <summary>
    /// 把一枚既有实体按 (Dx, Dy) 平移复制一份：源实体**逐位不动**，另起一枚新帧，新句柄由写侧分配。
    /// 除位置外的一切量照抄源实体（半径、起止角、凸度、顶点起止宽、常数宽、厚度、高程、拉伸、闭合），
    /// 层与颜色也照抄源记录——复制与「新增」的口径不同，新增借图内既有层，复制应继承原件样式。
    /// </summary>
    private static string? RegisterCopyEntity(IDwgFile file, DwgVersion target,
        DwgObjectReader.WalkResult walk, CopyEntityOp op,
        Dictionary<ulong, ShapeExpect> expectedShape, Dictionary<ulong, PolyExpect> expectedPoly,
        Dictionary<ulong, Affine> xform, HashSet<ulong> paramEdited, out ulong newHandle)
    {
        newHandle = 0;
        if (!double.IsFinite(op.Dx) || !double.IsFinite(op.Dy))
            return "射程外：copyEntity 的位移须为有限值。";
        if (Math.Abs(op.Dx) <= 1e-12 && Math.Abs(op.Dy) <= 1e-12)
            return "射程外：复制位移为零，新实体与原实体完全重合，不落盘。";
        if (target == DwgVersion.AC1015 && file.Version != DwgVersion.AC1015)
            return "射程外：AC1015 目标的合成帧只在「源同为 AC1015」的链首支上实证过（异档源未验）。";
        var e = walk.Entities.Find(x => x.Handle == op.Handle && !x.IsErased);
        if (e is null) return $"射程外：h={op.Handle:X} 不是本图里的存活实体。";
        var rec = walk.Records.Find(r => r.Handle == op.Handle);
        if (rec is null)
            return $"射程外：h={op.Handle:X} 在对象流里没有对应记录（无层与颜色可照抄，写侧也无搬运面）。";
        if (Math.Abs(e.ExtrusionZ - 1.0) > 1e-9)
            return "射程外：该枚的拉伸方向 Z 非 1（OCS 非默认），新帧只按世界系口径写，会改朝向。";
        // 源的几何此刻还是「源图里的原样」，但同单内若已改过它，复制该基于哪一版就没有客观答案。
        if (xform.ContainsKey(op.Handle))
            return "射程外：同一句柄在本单内先有几何变换算子，复制应基于变换前还是变换后的几何未实证，不落盘。";
        if (paramEdited.Contains(op.Handle))
            return "射程外：同一句柄在本单内先有改参算子，复制与改参的作用次序未实证，不落盘。";

        const string noHandle =
            "射程外：R2000 宿主块头链首那枚引用装不下新句柄（同宽改写落空，不交出一枚无人认领的帧）。";
        switch (e.Kind)
        {
            case DwgEntityType.Line:
            {
                double sx = e.Start.X + op.Dx, sy = e.Start.Y + op.Dy;
                double ex = e.End.X + op.Dx, ey = e.End.Y + op.Dy;
                newHandle = SyntheticDrawingBuilder.AppendLine(walk,
                    sx, sy, e.StartZ, ex, ey, e.EndZ, target, rec.LayerHandle, rec.ColorIndex);
                if (newHandle == 0) return noHandle;
                expectedShape[newHandle] = new ShapeExpect(DwgEntityType.Line, sx, sy, ex, ey);
                return null;
            }
            case DwgEntityType.Circle:
            {
                double cx = e.Center.X + op.Dx, cy = e.Center.Y + op.Dy;
                newHandle = SyntheticDrawingBuilder.AppendCircle(walk,
                    cx, cy, e.Elevation, e.Radius, e.Thickness, target,
                    rec.LayerHandle, rec.ColorIndex);
                if (newHandle == 0) return noHandle;
                expectedShape[newHandle] = new ShapeExpect(DwgEntityType.Circle, cx, cy, e.Radius);
                return null;
            }
            case DwgEntityType.Arc:
            {
                double cx = e.Center.X + op.Dx, cy = e.Center.Y + op.Dy;
                newHandle = SyntheticDrawingBuilder.AppendArc(walk,
                    cx, cy, e.Elevation, e.Radius, e.StartAngle, e.EndAngle, e.Thickness, target,
                    rec.LayerHandle, rec.ColorIndex);
                if (newHandle == 0) return noHandle;
                expectedShape[newHandle] = new ShapeExpect(DwgEntityType.Arc, cx, cy, e.Radius);
                return null;
            }
            case DwgEntityType.LwPolyline:
            {
                int n = e.Points.Count;
                if (n < 2) return "射程外：该多段线顶点不足两枚，无从复制。";
                var xs = new double[n];
                var ys = new double[n];
                for (int i = 0; i < n; i++)
                {
                    xs[i] = e.Points[i].X + op.Dx;
                    ys[i] = e.Points[i].Y + op.Dy;
                }
                // 凸度/顶点起止宽/常数宽/高程/厚度/拉伸/闭合一律照抄源实体（BuildSyntheticPolyline 的默认口径）。
                var poly = BuildSyntheticPolyline(e, xs, ys);
                newHandle = SyntheticDrawingBuilder.AppendPolylineFrame(walk, poly, target,
                    rec.LayerHandle, rec.ColorIndex);
                if (newHandle == 0) return noHandle;
                expectedPoly[newHandle] = new PolyExpect(n, xs[0], ys[0], e.Closed, Bulges: poly.Bulges);
                return null;
            }
            default:
                return $"射程外：复制本轮只实证 Line/Circle/Arc/LwPolyline（该枚是 {e.Kind}）。";
        }
    }

    /// <summary>阵列副本数量上限：与前端 ARRAY / ARRAYPOLAR 的 MaxArrayCopies 同口径。</summary>
    private const int MaxArrayCopyCount = 4000;

    /// <summary>
    /// 阵列类算子的共同守卫：实证边界、源实体与记录、OCS 口径、与「变换/改参」的混用次序。
    /// 通过则回填源实体与源记录（层色要从记录照抄）。
    /// </summary>
    private static string? ArrayGuard(IDwgFile file, DwgVersion target,
        DwgObjectReader.WalkResult walk, ulong handle,
        Dictionary<ulong, Affine> xform, HashSet<ulong> paramEdited,
        out DwgEntity? ent, out DwgObjectRecord? rec)
    {
        ent = null;
        rec = null;
        if (target == DwgVersion.AC1015 && file.Version != DwgVersion.AC1015)
            return "射程外：AC1015 目标的合成帧只在「源同为 AC1015」的链首支上实证过（异档源未验）。";
        var e = walk.Entities.Find(x => x.Handle == handle && !x.IsErased);
        if (e is null) return $"射程外：h={handle:X} 不是本图里的存活实体。";
        var r = walk.Records.Find(x => x.Handle == handle);
        if (r is null)
            return $"射程外：h={handle:X} 在对象流里没有对应记录（无层与颜色可照抄，写侧也无搬运面）。";
        if (Math.Abs(e.ExtrusionZ - 1.0) > 1e-9)
            return "射程外：该枚的拉伸方向 Z 非 1（OCS 非默认），新帧只按世界系口径写，会改朝向。";
        if (xform.ContainsKey(handle))
            return "射程外：同一句柄在本单内先有几何变换算子，阵列应基于变换前还是变换后的几何未实证，不落盘。";
        if (paramEdited.Contains(handle))
            return "射程外：同一句柄在本单内先有改参算子，阵列与改参的作用次序未实证，不落盘。";
        ent = e;
        rec = r;
        return null;
    }

    /// <summary>
    /// 按仿射把源几何搬到一枚**新帧**（阵列副本用）。与 Transform 分片的 RebuildGeometry 分工不同：
    /// 那边改既有记录的几何段，这边追加新记录；几何映射都走同一个 <see cref="Affine"/> 决议源
    /// （位置量 Map、长度量 × LengthFactor、角度量保向 +θ / 反手性 β−φ 且弧起止互换、凸度反手性取反）。
    /// </summary>
    private static string? AppendTransformedCopy(DwgObjectReader.WalkResult walk, DwgEntity e,
        DwgObjectRecord rec, Affine a, DwgVersion target,
        Dictionary<ulong, ShapeExpect> expectedShape, Dictionary<ulong, PolyExpect> expectedPoly,
        out ulong handle)
    {
        handle = 0;
        const string noHandle =
            "射程外：R2000 宿主块头链首那枚引用装不下新句柄（同宽改写落空，不交出一枚无人认领的帧）。";
        switch (e.Kind)
        {
            case DwgEntityType.Line:
            {
                var (sx, sy) = a.Map(e.Start.X, e.Start.Y);
                var (ex, ey) = a.Map(e.End.X, e.End.Y);
                handle = SyntheticDrawingBuilder.AppendLine(walk, sx, sy, e.StartZ, ex, ey, e.EndZ,
                    target, rec.LayerHandle, rec.ColorIndex);
                if (handle == 0) return noHandle;
                expectedShape[handle] = new ShapeExpect(DwgEntityType.Line, sx, sy, ex, ey);
                return null;
            }
            case DwgEntityType.Circle:
            {
                var (cx, cy) = a.Map(e.Center.X, e.Center.Y);
                double r = e.Radius * a.LengthFactor;
                handle = SyntheticDrawingBuilder.AppendCircle(walk, cx, cy, e.Elevation, r,
                    e.Thickness, target, rec.LayerHandle, rec.ColorIndex);
                if (handle == 0) return noHandle;
                expectedShape[handle] = new ShapeExpect(DwgEntityType.Circle, cx, cy, r);
                return null;
            }
            case DwgEntityType.Arc:
            {
                var (cx, cy) = a.Map(e.Center.X, e.Center.Y);
                double r = e.Radius * a.LengthFactor;
                double ns = a.Mirrored ? a.MapAngle(e.EndAngle) : a.MapAngle(e.StartAngle);
                double ne = a.Mirrored ? a.MapAngle(e.StartAngle) : a.MapAngle(e.EndAngle);
                handle = SyntheticDrawingBuilder.AppendArc(walk, cx, cy, e.Elevation, r, ns, ne,
                    e.Thickness, target, rec.LayerHandle, rec.ColorIndex);
                if (handle == 0) return noHandle;
                expectedShape[handle] = new ShapeExpect(DwgEntityType.Arc, cx, cy, r);
                return null;
            }
            case DwgEntityType.LwPolyline:
            {
                int n = e.Points.Count;
                if (n < 2) return "射程外：该多段线顶点不足两枚，无从阵列。";
                var xs = new double[n];
                var ys = new double[n];
                for (int i = 0; i < n; i++)
                {
                    var (x, y) = a.Map(e.Points[i].X, e.Points[i].Y);
                    xs[i] = x;
                    ys[i] = y;
                }
                double k = a.LengthFactor;
                double[]? bulges = e.Bulges.Count > 0
                    ? e.Bulges.Select(a.MapBulge).ToArray() : null;
                double[]? sw = e.VertexStartWidths.Count > 0
                    ? e.VertexStartWidths.Select(w => w * k).ToArray() : null;
                double[]? ew = e.VertexEndWidths.Count > 0
                    ? e.VertexEndWidths.Select(w => w * k).ToArray() : null;
                var poly = BuildSyntheticPolyline(e, xs, ys, bulges, sw, ew, e.ConstantWidth * k);
                handle = SyntheticDrawingBuilder.AppendPolylineFrame(walk, poly, target,
                    rec.LayerHandle, rec.ColorIndex);
                if (handle == 0) return noHandle;
                expectedPoly[handle] = new PolyExpect(n, xs[0], ys[0], e.Closed, Bulges: poly.Bulges);
                return null;
            }
            default:
                return $"射程外：阵列本轮只实证 Line/Circle/Arc/LwPolyline（该枚是 {e.Kind}）。";
        }
    }

    /// <summary>
    /// 矩形阵列复制：源占 (0,0)，其余 (r,c) 格各一枚 = 源平移 (c*Dx, r*Dy)。
    /// 副本数 Rows*Cols-1（1×1 等于源本身，拒）；上限 4000。
    /// </summary>
    private static string? RegisterArrayRect(IDwgFile file, DwgVersion target,
        DwgObjectReader.WalkResult walk, ArrayRectEntityOp op,
        Dictionary<ulong, ShapeExpect> expectedShape, Dictionary<ulong, PolyExpect> expectedPoly,
        Dictionary<ulong, Affine> xform, HashSet<ulong> paramEdited, out int made)
    {
        made = 0;
        if (op.Rows < 1 || op.Cols < 1)
            return $"射程外：行列数须 ≥1（收到 {op.Rows}×{op.Cols}）。";
        long copies = (long)op.Rows * op.Cols - 1;
        if (copies <= 0)
            return "射程外：1 行 1 列等于源对象本身，无副本可生成，不落盘。";
        if (copies > MaxArrayCopyCount)
            return $"射程外：需要 {copies} 个副本，超过上限 {MaxArrayCopyCount}（与前端 ARRAY 同口径）。";
        if (!double.IsFinite(op.Dx) || !double.IsFinite(op.Dy))
            return "射程外：阵列行列间距须为有限值。";
        if (Math.Abs(op.Dx) <= 1e-12 && Math.Abs(op.Dy) <= 1e-12)
            return "射程外：行列间距全为零，副本与源完全重合，不落盘。";
        var why = ArrayGuard(file, target, walk, op.Handle, xform, paramEdited,
            out var e, out var rec);
        if (why is not null) return why;

        for (int r = 0; r < op.Rows; r++)
        {
            for (int c = 0; c < op.Cols; c++)
            {
                if (r == 0 && c == 0) continue; // 这一格由源对象占着
                var a = Affine.Translate(c * op.Dx, r * op.Dy);
                var bad = AppendTransformedCopy(walk, e!, rec!, a, target,
                    expectedShape, expectedPoly, out _);
                if (bad is not null) return bad;
                made++;
            }
        }
        return null;
    }

    /// <summary>
    /// 环形阵列复制：第 i 项（i=1..Count-1）= 源绕 (Bx,By) 旋转 step*i 后追加的新帧。
    /// step 与前端 ARRAYPOLAR 同口径（≥359.9999° → 360/Count，否则 填充角/(Count-1)）。
    /// 副本随角旋转（源几何整体过旋转仿射），与前端「旋转副本」勾选态一致。
    /// </summary>
    private static string? RegisterArrayPolar(IDwgFile file, DwgVersion target,
        DwgObjectReader.WalkResult walk, ArrayPolarEntityOp op,
        Dictionary<ulong, ShapeExpect> expectedShape, Dictionary<ulong, PolyExpect> expectedPoly,
        Dictionary<ulong, Affine> xform, HashSet<ulong> paramEdited, out int made)
    {
        made = 0;
        if (op.Count < 2)
            return $"射程外：项目总数至少为 2（源占第 0 项，收到 {op.Count}）。";
        long copies = op.Count - 1;
        if (copies > MaxArrayCopyCount)
            return $"射程外：需要 {copies} 个副本，超过上限 {MaxArrayCopyCount}（与前端 ARRAYPOLAR 同口径）。";
        if (!double.IsFinite(op.Bx) || !double.IsFinite(op.By) || !double.IsFinite(op.FillAngleDeg))
            return "射程外：阵列基点与填充角须为有限值。";
        double step = op.FillAngleDeg >= 359.9999
            ? 360.0 / op.Count
            : op.FillAngleDeg / Math.Max(op.Count - 1, 1);
        if (!double.IsFinite(step) || Math.Abs(step) < 1e-12)
            return "射程外：填充角与项目总数得到 0 度步距，副本与源重合，不落盘。";
        var why = ArrayGuard(file, target, walk, op.Handle, xform, paramEdited,
            out var e, out var rec);
        if (why is not null) return why;

        for (int i = 1; i < op.Count; i++)
        {
            double rad = step * i * Math.PI / 180.0;
            var a = Affine.Rotate(op.Bx, op.By, Math.Cos(rad), Math.Sin(rad));
            var bad = AppendTransformedCopy(walk, e!, rec!, a, target,
                expectedShape, expectedPoly, out _);
            if (bad is not null) return bad;
            made++;
        }
        return null;
    }
}