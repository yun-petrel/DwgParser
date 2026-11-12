// AI生成
using System;
using System.Collections.Generic;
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
}