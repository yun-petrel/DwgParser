// AI生成
using System;
using System.Collections.Generic;
using System.Linq;
using DwgParser.Core.Objects;

namespace DwgParser.Core.Format;

/// <summary>
/// 几何变换类算子（镜像）：与 moveEntity / rotateEntity / scaleEntity 同一条「几何段整段重编码」通路。
/// 位置量按反射矩阵搬到轴对侧，长度量（半径、常数宽、顶点起止宽）不动。
/// 与旋转、缩放的唯一分水岭是「手性」：镜像翻转走向，故圆弧起止方位角互换、多段线凸度逐段取反。
/// </summary>
public static partial class DwgEditor
{
    /// <summary>
    /// 把点关于「过基点、方位角 α」的直线做镜像。
    /// 反射矩阵为 [[cos2α, sin2α], [sin2α, −cos2α]]：先平移到基点系，反射后平移回。
    /// </summary>
    private static (double X, double Y) MirrorPoint(double x, double y, double bx, double by,
        double cos2a, double sin2a)
    {
        double vx = x - bx, vy = y - by;
        return (bx + vx * cos2a + vy * sin2a,
                by + vx * sin2a - vy * cos2a);
    }

    /// <summary>两点是否重合到 1e-12：镜像的「几何不变」判据只看值，两个落点都在轴上即无变化。</summary>
    private static bool SamePoint(double x1, double y1, double x2, double y2)
        => Math.Abs(x1 - x2) <= 1e-12 && Math.Abs(y1 - y2) <= 1e-12;

    /// <summary>
    /// 关于「过基点、方位角 AxisAngleDeg 度」的直线镜像一枚既有实体。
    /// 直线两端点、圆心、多段线顶点表全体按反射矩阵搬动；半径、顶点宽度、常数宽、厚度、高程原样。
    /// 圆弧起止方位角互换（镜像反转走向，新的逆时针弧对应原弧的反向），并归一化到 [0,2π)；
    /// 多段线每段凸度取反（弧段甩向轴的另一侧）。
    /// </summary>
    private static string? RegisterMirrorEntity(DwgObjectReader.WalkResult walk, MirrorEntityOp op,
        Dictionary<ulong, ShapeExpect> expected, Dictionary<ulong, PolyExpect> expectedPoly)
    {
        if (!double.IsFinite(op.BaseX) || !double.IsFinite(op.BaseY) || !double.IsFinite(op.AxisAngleDeg))
            return "射程外：mirrorEntity 的基点与轴方位角须为有限值。";

        var e = walk.Entities.Find(x => x.Handle == op.Handle && !x.IsErased);
        if (e is null) return $"射程外：h={op.Handle:X} 不是本图里的存活实体。";
        if (!walk.Records.Any(r => r.Handle == op.Handle))
            return $"射程外：h={op.Handle:X} 在对象流里没有对应记录（写侧无重编码面）。";
        if (Math.Abs(e.ExtrusionZ - 1.0) > 1e-9)
            return "射程外：该枚的拉伸方向 Z 非 1（OCS 非默认），几何重编码只按世界系口径写，会改朝向。";

        double alpha = op.AxisAngleDeg * Math.PI / 180.0;
        double cos2a = Math.Cos(2.0 * alpha), sin2a = Math.Sin(2.0 * alpha);

        switch (e.Kind)
        {
            case DwgEntityType.Line:
            {
                var (sx, sy) = MirrorPoint(e.Start.X, e.Start.Y, op.BaseX, op.BaseY, cos2a, sin2a);
                var (ex, ey) = MirrorPoint(e.End.X, e.End.Y, op.BaseX, op.BaseY, cos2a, sin2a);
                if (SamePoint(sx, sy, e.Start.X, e.Start.Y) && SamePoint(ex, ey, e.End.X, e.End.Y))
                    return "射程外：两端点都落在镜像轴上，几何不变，不落盘。";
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
                var (cx, cy) = MirrorPoint(e.Center.X, e.Center.Y, op.BaseX, op.BaseY, cos2a, sin2a);
                if (SamePoint(cx, cy, e.Center.X, e.Center.Y))
                    return "射程外：圆心落在镜像轴上，几何不变，不落盘。";
                var ci = new SyntheticCircle
                {
                    CenterX = cx, CenterY = cy, CenterZ = e.Elevation,
                    Radius = e.Radius, Thickness = e.Thickness,
                };
                WriteSideEdits.MarkGeometryEdited(op.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.Circle, null, ci, null));
                expected[op.Handle] = new ShapeExpect(DwgEntityType.Circle, cx, cy, e.Radius);
                return null;
            }
            case DwgEntityType.Arc:
            {
                var (cx, cy) = MirrorPoint(e.Center.X, e.Center.Y, op.BaseX, op.BaseY, cos2a, sin2a);
                // 镜像反转走向：原弧的终点变成新弧的起点（方位角 θ ↦ 2α − θ，模 2π）。
                double newStart = NormAngle(2.0 * alpha - e.EndAngle);
                double newEnd = NormAngle(2.0 * alpha - e.StartAngle);
                if (SamePoint(cx, cy, e.Center.X, e.Center.Y)
                    && Math.Abs(newStart - e.StartAngle) <= 1e-12
                    && Math.Abs(newEnd - e.EndAngle) <= 1e-12)
                    return "射程外：该弧关于镜像轴对称，几何不变，不落盘。";
                var ar = new SyntheticArc
                {
                    CenterX = cx, CenterY = cy, CenterZ = e.Elevation,
                    Radius = e.Radius, Thickness = e.Thickness,
                    StartAngle = newStart, EndAngle = newEnd,
                };
                WriteSideEdits.MarkGeometryEdited(op.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.Arc, null, null, ar));
                expected[op.Handle] = new ShapeExpect(DwgEntityType.Arc, cx, cy, e.Radius);
                return null;
            }
            case DwgEntityType.LwPolyline:
            {
                int n = e.Points.Count;
                if (n < 2) return "射程外：该多段线顶点不足两枚，无从镜像。";
                var xs = new double[n];
                var ys = new double[n];
                for (int i = 0; i < n; i++)
                {
                    var (x, y) = MirrorPoint(e.Points[i].X, e.Points[i].Y, op.BaseX, op.BaseY,
                        cos2a, sin2a);
                    xs[i] = x;
                    ys[i] = y;
                }
                // 手性：镜像后每段弧甩向轴对侧，故凸度逐段取反；宽度是长度量，不动。
                double[]? bulges = e.Bulges.Count > 0 ? e.Bulges.Select(b => -b).ToArray() : null;

                bool allOnAxis = true;
                for (int i = 0; i < n; i++)
                    if (!SamePoint(xs[i], ys[i], e.Points[i].X, e.Points[i].Y)) { allOnAxis = false; break; }
                bool bulgesSame = true;
                for (int i = 0; i < e.Bulges.Count; i++)
                    if (Math.Abs(bulges![i] - e.Bulges[i]) > 1e-12) { bulgesSame = false; break; }
                if (allOnAxis && bulgesSame)
                    return "射程外：顶点全部落在镜像轴上且凸度已为 0，几何不变，不落盘。";
                var poly = BuildSyntheticPolyline(e, xs, ys, bulges);
                WriteSideEdits.MarkGeometryEdited(op.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.LwPolyline, null, null, null, poly));
                expectedPoly[op.Handle] = new PolyExpect(n, xs[0], ys[0], e.Closed,
                    Bulges: poly.Bulges);
                return null;
            }
            default:
                return $"射程外：mirrorEntity 本轮只实证 Line/Circle/Arc/LwPolyline（该枚是 {e.Kind}）。";
        }
    }
}