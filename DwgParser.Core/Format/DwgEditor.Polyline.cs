// AI生成
using System;
using System.Collections.Generic;
using System.Linq;
using DwgParser.Core.Objects;

namespace DwgParser.Core.Format;

public static partial class DwgEditor
{
    /// <summary>
    /// 把读侧 LWPOLYLINE 拼成合成几何：顶点用给定表（改过的），其余字段一律按读侧值原样带走。
    /// 凸度/顶点宽度/厚度/常数宽/拉伸按「值非默认才置位」，默认即不写该流。
    /// 给了 <paramref name="constantWidth"/> 时用它取代读侧常数宽（等比缩放要乘 k）。
    /// </summary>
    private static SyntheticPolyline BuildSyntheticPolyline(DwgEntity ent, double[] xs, double[] ys,
        double[]? bulges = null, double[]? startWidths = null, double[]? endWidths = null,
        double? constantWidth = null)
    {
        double cw = constantWidth ?? ent.ConstantWidth;
        return new()
        {
            X = xs,
            Y = ys,
            Closed = ent.Closed,
            PlineGen = ent.PlineGen,
            Bulges = bulges ?? (ent.Bulges.Count > 0 ? ent.Bulges.ToArray() : null),
            StartWidths = startWidths
                          ?? (ent.VertexStartWidths.Count > 0 ? ent.VertexStartWidths.ToArray() : null),
            EndWidths = endWidths
                        ?? (ent.VertexEndWidths.Count > 0 ? ent.VertexEndWidths.ToArray() : null),
            HasConstantWidth = cw != 0,
            ConstantWidth = cw,
            HasElevation = ent.Elevation != 0,
            Elevation = ent.Elevation,
            HasThickness = ent.Thickness != 0,
            Thickness = ent.Thickness,
            HasExtrusion = Math.Abs(ent.ExtrusionZ - 1.0) > 1e-12,
            ExtrusionX = 0,
            ExtrusionY = 0,
            ExtrusionZ = ent.ExtrusionZ,
        };
    }

    /// <summary>
    /// 改既有 LWPOLYLINE 的一枚顶点：只换顶点表里的一个数对，其余字段（凸度、顶点起止宽、
    /// 常数宽、厚度、拉伸、高程、闭合、多段线生成标志）原样交给写侧重写。
    /// 登记的首点/顶点数/闭合与顶点序号四条自证合起来 ≈ 「除该顶点外整枚未走样」。
    /// </summary>
    private static string? RegisterMovePolylineVertex(DwgObjectReader.WalkResult walk,
        MovePolylineVertexOp op, Dictionary<ulong, PolyExpect> expected)
    {
        var ent = walk.Entities.Find(e => e.Handle == op.Handle && !e.IsErased);
        if (ent is null) return $"射程外：h={op.Handle:X} 不是本图里的存活实体。";
        if (ent.Kind != DwgEntityType.LwPolyline)
            return $"射程外：movePolylineVertex 只接 LWPOLYLINE，本枚是 {ent.Kind}。";
        int count = ent.Points.Count;
        if (count == 0) return $"射程外：h={op.Handle:X} 的顶点表为空。";
        if (op.Index < 0 || op.Index >= count)
            return $"射程外：顶点序号 {op.Index} 越界（本枚 {count} 个顶点，合法 0..{count - 1}）。";
        if (!walk.Records.Any(r => r.Handle == op.Handle))
            return $"射程外：h={op.Handle:X} 在对象流里没有对应记录（写侧无搬运面）。";
        var cur = ent.Points[op.Index];
        if (Math.Abs(cur.X - op.X) <= 1e-12 && Math.Abs(cur.Y - op.Y) <= 1e-12)
            return "射程外：给定坐标与原顶点一致，几何不变，不落盘。";

        var xs = new double[count];
        var ys = new double[count];
        for (int i = 0; i < count; i++) { xs[i] = ent.Points[i].X; ys[i] = ent.Points[i].Y; }
        xs[op.Index] = op.X;
        ys[op.Index] = op.Y;

        var poly = BuildSyntheticPolyline(ent, xs, ys);
        WriteSideEdits.MarkGeometryEdited(op.Handle,
            new WriteSideEdits.GeometryEdit(SynthEntityKind.LwPolyline, null, null, null, poly));
        expected[op.Handle] = new PolyExpect(count, xs[0], ys[0], ent.Closed,
            op.Index, op.X, op.Y, poly.Bulges);
        return null;
    }

    /// <summary>
    /// 删掉既有 LWPOLYLINE 的一枚顶点：顶点表删一格，凸度流与顶点起止宽同步删同一格，
    /// 常数宽/厚度/拉伸/高程/闭合/多段线生成标志原样带走。
    /// 删后顶点不足两枚直接拒（多段线不成立）。
    /// </summary>
    private static string? RegisterRemovePolylineVertex(DwgObjectReader.WalkResult walk,
        RemovePolylineVertexOp op, Dictionary<ulong, PolyExpect> expected)
    {
        var ent = walk.Entities.Find(e => e.Handle == op.Handle && !e.IsErased);
        if (ent is null) return $"射程外：h={op.Handle:X} 不是本图里的存活实体。";
        if (ent.Kind != DwgEntityType.LwPolyline)
            return $"射程外：removePolylineVertex 只接 LWPOLYLINE，本枚是 {ent.Kind}。";
        int count = ent.Points.Count;
        if (count <= 2)
            return $"射程外：删后只剩 {count - 1} 个顶点（多段线至少两枚），不落盘。";
        if (op.Index < 0 || op.Index >= count)
            return $"射程外：顶点序号 {op.Index} 越界（本枚 {count} 个顶点，合法 0..{count - 1}）。";
        if (!walk.Records.Any(r => r.Handle == op.Handle))
            return $"射程外：h={op.Handle:X} 在对象流里没有对应记录（写侧无搬运面）。";

        var xs = new double[count - 1];
        var ys = new double[count - 1];
        for (int i = 0, j = 0; i < count; i++)
        {
            if (i == op.Index) continue;
            xs[j] = ent.Points[i].X;
            ys[j] = ent.Points[i].Y;
            j++;
        }
        double[]? bulges = null;
        if (ent.Bulges.Count > 0)
        {
            var nb = new List<double>(count - 1);
            for (int i = 0; i < ent.Bulges.Count; i++)
                if (i != op.Index) nb.Add(ent.Bulges[i]);
            bulges = nb.ToArray();
        }
        double[]? startWidths = null;
        double[]? endWidths = null;
        if (ent.VertexStartWidths.Count > 0)
        {
            var sw = new List<double>(count - 1);
            for (int i = 0; i < ent.VertexStartWidths.Count; i++)
                if (i != op.Index) sw.Add(ent.VertexStartWidths[i]);
            startWidths = sw.ToArray();
        }
        if (ent.VertexEndWidths.Count > 0)
        {
            var ew = new List<double>(count - 1);
            for (int i = 0; i < ent.VertexEndWidths.Count; i++)
                if (i != op.Index) ew.Add(ent.VertexEndWidths[i]);
            endWidths = ew.ToArray();
        }

        var poly = BuildSyntheticPolyline(ent, xs, ys, bulges, startWidths, endWidths);
        WriteSideEdits.MarkGeometryEdited(op.Handle,
            new WriteSideEdits.GeometryEdit(SynthEntityKind.LwPolyline, null, null, null, poly));
        expected[op.Handle] = new PolyExpect(count - 1, xs[0], ys[0], ent.Closed, Bulges: bulges);
        return null;
    }

}
