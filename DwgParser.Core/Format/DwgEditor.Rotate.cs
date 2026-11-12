// AI生成
using System;
using System.Collections.Generic;
using DwgParser.Core.Objects;

namespace DwgParser.Core.Format;

/// <summary>
/// 几何变换类算子（旋转）：与 moveEntity 同一条「几何段整段重编码」通路，
/// 只把变换后的几何交给合成 writer 重写，帧内其它位（own handle / EED / 公共实体数据）原样搬运。
/// </summary>
public static partial class DwgEditor
{
    private const double TwoPi = Math.PI * 2.0;

    /// <summary>把弧度归一化到 [0, 2π)：圆弧是绝对方位角，模 2π 等价，归一化后渲染与夹点都不必再猜。</summary>
    private static double NormAngle(double radians)
    {
        double a = radians % TwoPi;
        return a < 0 ? a + TwoPi : a;
    }

    /// <summary>绕基点旋转一个点。</summary>
    private static (double X, double Y) RotatePoint(double x, double y, double bx, double by,
        double cos, double sin)
        => (bx + (x - bx) * cos - (y - by) * sin,
            by + (x - bx) * sin + (y - by) * cos);

    /// <summary>
    /// 绕基点旋转一枚既有实体：直线两端点、圆心、多段线顶点表全体旋转；圆弧起止方位角各加 θ
    /// （归一化到 [0,2π)）；半径、凸度、顶点宽度、厚度、高程一律原样。
    /// </summary>
    private static string? RegisterRotateEntity(DwgObjectReader.WalkResult walk, RotateEntityOp op,
        Dictionary<ulong, ShapeExpect> expected, Dictionary<ulong, PolyExpect> expectedPoly)
    {
        if (!double.IsFinite(op.BaseX) || !double.IsFinite(op.BaseY) || !double.IsFinite(op.AngleDeg))
            return "射程外：rotateEntity 的基点与角度须为有限值。";
        double deg = ((op.AngleDeg % 360.0) + 360.0) % 360.0;
        if (deg < 1e-12 || 360.0 - deg < 1e-12)
            return "射程外：旋转角折算为整圈，几何不变，不落盘。";

        var e = walk.Entities.Find(x => x.Handle == op.Handle && !x.IsErased);
        if (e is null) return $"射程外：h={op.Handle:X} 不是本图里的存活实体。";
        if (walk.Records.Find(r => r.Handle == op.Handle) is null)
            return $"射程外：h={op.Handle:X} 在对象流里没有对应记录（写侧无重编码面）。";
        if (Math.Abs(e.ExtrusionZ - 1.0) > 1e-9)
            return "射程外：该枚的拉伸方向 Z 非 1（OCS 非默认），几何重编码只按世界系口径写，会改朝向。";

        double theta = deg * Math.PI / 180.0;
        double cos = Math.Cos(theta), sin = Math.Sin(theta);

        switch (e.Kind)
        {
            case DwgEntityType.Line:
            {
                var (sx, sy) = RotatePoint(e.Start.X, e.Start.Y, op.BaseX, op.BaseY, cos, sin);
                var (ex, ey) = RotatePoint(e.End.X, e.End.Y, op.BaseX, op.BaseY, cos, sin);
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
                var (cx, cy) = RotatePoint(e.Center.X, e.Center.Y, op.BaseX, op.BaseY, cos, sin);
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
                var (cx, cy) = RotatePoint(e.Center.X, e.Center.Y, op.BaseX, op.BaseY, cos, sin);
                var ar = new SyntheticArc
                {
                    CenterX = cx, CenterY = cy, CenterZ = e.Elevation,
                    Radius = e.Radius, Thickness = e.Thickness,
                    StartAngle = NormAngle(e.StartAngle + theta),
                    EndAngle = NormAngle(e.EndAngle + theta),
                };
                WriteSideEdits.MarkGeometryEdited(op.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.Arc, null, null, ar));
                expected[op.Handle] = new ShapeExpect(DwgEntityType.Arc, cx, cy, e.Radius);
                return null;
            }
            case DwgEntityType.LwPolyline:
            {
                int n = e.Points.Count;
                if (n < 2) return "射程外：该多段线顶点不足两枚，无从旋转。";
                var xs = new double[n];
                var ys = new double[n];
                for (int i = 0; i < n; i++)
                {
                    var (x, y) = RotatePoint(e.Points[i].X, e.Points[i].Y, op.BaseX, op.BaseY,
                        cos, sin);
                    xs[i] = x;
                    ys[i] = y;
                }
                var poly = BuildSyntheticPolyline(e, xs, ys);
                WriteSideEdits.MarkGeometryEdited(op.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.LwPolyline, null, null, null, poly));
                expectedPoly[op.Handle] = new PolyExpect(n, xs[0], ys[0], e.Closed,
                    Bulges: poly.Bulges);
                return null;
            }
            default:
                return $"射程外：rotateEntity 本轮只实证 Line/Circle/Arc/LwPolyline（该枚是 {e.Kind}）。";
        }
    }
}