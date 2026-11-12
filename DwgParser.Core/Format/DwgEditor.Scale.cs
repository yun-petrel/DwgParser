// AI生成
using System;
using System.Collections.Generic;
using System.Linq;
using DwgParser.Core.Objects;

namespace DwgParser.Core.Format;

/// <summary>
/// 几何变换类算子（等比缩放）：与 rotateEntity / moveEntity 同一条「几何段整段重编码」通路。
/// 位置量（端点/圆心/顶点）乘 k、长度量（半径/常数宽/顶点起止宽）乘 k；
/// 角度量（弧起止方位角、多段线凸度）是无量纲形状参数，等比缩放后原样不动。
/// Z 向高程与厚度本轮也不动：只做世界系 XY 面内的等比。
/// </summary>
public static partial class DwgEditor
{
    /// <summary>以基点为准等比缩放一个点。</summary>
    private static (double X, double Y) ScalePoint(double x, double y, double bx, double by, double k)
        => (bx + (x - bx) * k, by + (y - by) * k);

    /// <summary>
    /// 绕基点等比缩放一枚既有实体：直线端点、圆心、多段线顶点乘 k；半径、常数宽、顶点起止宽乘 k；
    /// 弧起止角与多段线凸度原样。比例 ≤0 或折算为 1 一律在入口拒。
    /// </summary>
    private static string? RegisterScaleEntity(DwgObjectReader.WalkResult walk, ScaleEntityOp op,
        Dictionary<ulong, ShapeExpect> expected, Dictionary<ulong, PolyExpect> expectedPoly)
    {
        if (!double.IsFinite(op.BaseX) || !double.IsFinite(op.BaseY) || !double.IsFinite(op.K))
            return "射程外：scaleEntity 的基点与比例须为有限值。";
        if (op.K <= 0)
            return "射程外：等比比例须为正（负比例等价于镜像，请走镜像命令）。";
        if (Math.Abs(op.K - 1.0) <= 1e-12)
            return "射程外：比例折算为 1，几何不变，不落盘。";

        var e = walk.Entities.Find(x => x.Handle == op.Handle && !x.IsErased);
        if (e is null) return $"射程外：h={op.Handle:X} 不是本图里的存活实体。";
        if (!walk.Records.Any(r => r.Handle == op.Handle))
            return $"射程外：h={op.Handle:X} 在对象流里没有对应记录（写侧无重编码面）。";
        if (Math.Abs(e.ExtrusionZ - 1.0) > 1e-9)
            return "射程外：该枚的拉伸方向 Z 非 1（OCS 非默认），几何重编码只按世界系口径写，会改朝向。";

        double k = op.K;

        switch (e.Kind)
        {
            case DwgEntityType.Line:
            {
                var (sx, sy) = ScalePoint(e.Start.X, e.Start.Y, op.BaseX, op.BaseY, k);
                var (ex, ey) = ScalePoint(e.End.X, e.End.Y, op.BaseX, op.BaseY, k);
                var ln = new SyntheticLine
                {
                    StartX = sx, StartY = sy, StartZ = e.StartZ,
                    EndX = ex, EndY = ey, EndZ = e.EndZ,
                };
                WriteSideEdits.MarkGeometryEdited(op.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.Line, ln, null, null));
                expected[op.Handle] = new ShapeExpect(DwgEntityType.Line, sx, sy, ex, ey);
                return null;
            }
            case DwgEntityType.Circle:
            {
                var (cx, cy) = ScalePoint(e.Center.X, e.Center.Y, op.BaseX, op.BaseY, k);
                var ci = new SyntheticCircle
                {
                    CenterX = cx, CenterY = cy, CenterZ = e.Elevation,
                    Radius = e.Radius * k, Thickness = e.Thickness,
                };
                WriteSideEdits.MarkGeometryEdited(op.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.Circle, null, ci, null));
                expected[op.Handle] = new ShapeExpect(DwgEntityType.Circle, cx, cy, e.Radius * k);
                return null;
            }
            case DwgEntityType.Arc:
            {
                var (cx, cy) = ScalePoint(e.Center.X, e.Center.Y, op.BaseX, op.BaseY, k);
                var ar = new SyntheticArc
                {
                    CenterX = cx, CenterY = cy, CenterZ = e.Elevation,
                    Radius = e.Radius * k, Thickness = e.Thickness,
                    StartAngle = e.StartAngle, EndAngle = e.EndAngle,
                };
                WriteSideEdits.MarkGeometryEdited(op.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.Arc, null, null, ar));
                expected[op.Handle] = new ShapeExpect(DwgEntityType.Arc, cx, cy, e.Radius * k);
                return null;
            }
            case DwgEntityType.LwPolyline:
            {
                int n = e.Points.Count;
                if (n < 2) return "射程外：该多段线顶点不足两枚，无从缩放。";
                var xs = new double[n];
                var ys = new double[n];
                for (int i = 0; i < n; i++)
                {
                    var (x, y) = ScalePoint(e.Points[i].X, e.Points[i].Y, op.BaseX, op.BaseY, k);
                    xs[i] = x;
                    ys[i] = y;
                }
                double[]? sw = e.VertexStartWidths.Count > 0
                    ? e.VertexStartWidths.Select(w => w * k).ToArray() : null;
                double[]? ew = e.VertexEndWidths.Count > 0
                    ? e.VertexEndWidths.Select(w => w * k).ToArray() : null;
                var poly = BuildSyntheticPolyline(e, xs, ys, null, sw, ew, e.ConstantWidth * k);
                WriteSideEdits.MarkGeometryEdited(op.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.LwPolyline, null, null, null, poly));
                expectedPoly[op.Handle] = new PolyExpect(n, xs[0], ys[0], e.Closed,
                    Bulges: poly.Bulges);
                return null;
            }
            default:
                return $"射程外：scaleEntity 本轮只实证 Line/Circle/Arc/LwPolyline（该枚是 {e.Kind}）。";
        }
    }
}