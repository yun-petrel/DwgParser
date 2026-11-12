// AI生成
using System;
using System.Collections.Generic;
using System.Linq;
using DwgParser.Core.Objects;

namespace DwgParser.Core.Format;

/// <summary>
/// 几何变换类算子的统一决议源：平移/旋转/缩放/镜像都化成一个二维仿射，
/// 同一句柄在单内出现多条时按出现顺序叠乘（先出现的先作用），只在最后合成一次
/// 「几何段整段重编码」。这样「同一枚实体先挪再转」这类真实编辑序列不再是后者覆盖前者。
///
/// 字段分类（四类量各归其位，是这一格的真正内容）：
/// - 位置量（线端点、圆心、多段线顶点）按仿射 M·p + T 搬动；
/// - 长度量（半径、常数宽、顶点起止宽）乘 |det|^0.5；
/// - 角度量（弧起止方位角）按仿射的保向/反手性分解映射；
/// - 手性量（多段线凸度符号）在 det&lt;0 时逐段取反。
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

    /// <summary>两点是否重合到 1e-12：几何不变判据只看值，不看字节。</summary>
    private static bool SamePoint(double x1, double y1, double x2, double y2)
        => Math.Abs(x1 - x2) <= 1e-12 && Math.Abs(y1 - y2) <= 1e-12;

    /// <summary>二维仿射：p' = M·p + T。四类几何变换的共同表示。</summary>
    private readonly record struct Affine(double M00, double M01, double M10, double M11,
        double Tx, double Ty)
    {
        public static Affine Identity => new(1.0, 0.0, 0.0, 1.0, 0.0, 0.0);

        public static Affine Translate(double dx, double dy) => new(1.0, 0.0, 0.0, 1.0, dx, dy);

        /// <summary>绕基点转 θ：线性部分 R(θ)，平移分量取 B − R·B（保证基点自身不动）。</summary>
        public static Affine Rotate(double bx, double by, double cos, double sin) =>
            new(cos, -sin, sin, cos,
                bx - bx * cos + by * sin, by - bx * sin - by * cos);

        /// <summary>以基点等比缩放 k：线性部分 kI，平移分量取 B − k·B。</summary>
        public static Affine Scale(double bx, double by, double k) =>
            new(k, 0.0, 0.0, k, bx * (1.0 - k), by * (1.0 - k));

        /// <summary>关于过基点、方位角 α 的直线反射：线性部分 [[cos2α, sin2α], [sin2α, −cos2α]]。</summary>
        public static Affine Mirror(double bx, double by, double cos2a, double sin2a) =>
            new(cos2a, sin2a, sin2a, -cos2a,
                bx - bx * cos2a - by * sin2a, by - bx * sin2a + by * cos2a);

        public double Det => M00 * M11 - M01 * M10;

        /// <summary>先做 this、再做 outer（右乘语义：返回值作用于 this 的输出）。</summary>
        public Affine Then(Affine outer) => new(
            outer.M00 * M00 + outer.M01 * M10, outer.M00 * M01 + outer.M01 * M11,
            outer.M10 * M00 + outer.M11 * M10, outer.M10 * M01 + outer.M11 * M11,
            outer.M00 * Tx + outer.M01 * Ty + outer.Tx,
            outer.M10 * Tx + outer.M11 * Ty + outer.Ty);

        public (double X, double Y) Map(double x, double y) =>
            (M00 * x + M01 * y + Tx, M10 * x + M11 * y + Ty);

        /// <summary>长度量折算因子：det = ±k²，故 |det|^0.5 = k（旋转与镜像都给 1）。</summary>
        public double LengthFactor => Math.Sqrt(Math.Abs(Det));

        /// <summary>手性是否反转：镜像奇数次为 true，旋转与缩放在此恒为 false。</summary>
        public bool Mirrored => Det < 0;

        /// <summary>
        /// 方位角映射。保向时 M = s·R(θ)，角加 θ；
        /// 反手性时 M = s·R(θ)·Refl_α = s·[[cosβ, sinβ], [sinβ, −cosβ]]（β = θ + 2α），角映射 φ ↦ β − φ。
        /// 两种情况都能直接从 M 的头两列读出，无需外部再传 α/θ，故合成多次变换后仍然成立。
        /// </summary>
        public double MapAngle(double phi) => Mirrored
            ? NormAngle(Math.Atan2(M01, M00) - phi)
            : NormAngle(phi + Math.Atan2(M10, M00));

        /// <summary>手性量：反手性下逐段取反；保向时原样。</summary>
        public double MapBulge(double bulge) => Mirrored ? -bulge : bulge;
    }

    private const string UnchangedMsg = "射程外：变换后几何与原几何等价，不落盘。";

    private static string? GuardMove(MoveEntityOp op)
    {
        if (!double.IsFinite(op.Dx) || !double.IsFinite(op.Dy))
            return "射程外：moveEntity 的位移须为有限值。";
        return op.Dx == 0 && op.Dy == 0 ? "射程外：位移为零，几何不变，不落盘。" : null;
    }

    private static string? GuardRotate(RotateEntityOp op)
    {
        if (!double.IsFinite(op.BaseX) || !double.IsFinite(op.BaseY)
            || !double.IsFinite(op.AngleDeg))
            return "射程外：rotateEntity 的基点与角度须为有限值。";
        double deg = ((op.AngleDeg % 360.0) + 360.0) % 360.0;
        return deg < 1e-12 || 360.0 - deg < 1e-12
            ? "射程外：旋转角折算为整圈，几何不变，不落盘。" : null;
    }

    private static string? GuardScale(ScaleEntityOp op)
    {
        if (!double.IsFinite(op.BaseX) || !double.IsFinite(op.BaseY) || !double.IsFinite(op.K))
            return "射程外：scaleEntity 的基点与比例须为有限值。";
        if (op.K <= 0) return "射程外：等比比例须为正（负比例等价于镜像，请走镜像命令）。";
        return Math.Abs(op.K - 1.0) <= 1e-12 ? "射程外：比例折算为 1，几何不变，不落盘。" : null;
    }

    private static string? GuardMirror(MirrorEntityOp op)
        => !double.IsFinite(op.BaseX) || !double.IsFinite(op.BaseY) || !double.IsFinite(op.AxisAngleDeg)
            ? "射程外：mirrorEntity 的基点与轴方位角须为有限值。" : null;

    /// <summary>
    /// 变换类算子与改参类算子（setRadius/setEndpoint/movePolylineVertex）在同一句柄上混用时，
    /// 两者的先后次序会决定结果而本轮未实证，故双向都拒，不交出一个「看起来成功」的产物。
    /// </summary>
    private static string? MixGuard(ulong handle, bool isXform,
        Dictionary<ulong, Affine> xform, HashSet<ulong> paramEdited)
        => isXform
            ? (paramEdited.Contains(handle)
                ? "射程外：同一句柄在单内先有改参算子（setRadius/setEndpoint/movePolylineVertex），"
                  + "与几何变换混用的作用次序本轮未实证，不落盘。"
                : null)
            : (xform.ContainsKey(handle)
                ? "射程外：同一句柄在单内先有几何变换算子（move/rotate/scale/mirror），"
                  + "与改参算子混用的作用次序本轮未实证，不落盘。"
                : null);

    /// <summary>
    /// 把一笔变换叠到该句柄的累积仿射上，并按合成结果重建一次几何。
    /// 同一句柄出现多条变换算子时，累积表保证「先出现的先作用、最后只写一次」。
    /// </summary>
    private static string? ApplyGeomXform(DwgObjectReader.WalkResult walk, ulong handle, Affine delta,
        Dictionary<ulong, Affine> xform,
        Dictionary<ulong, ShapeExpect> expectedShape, Dictionary<ulong, PolyExpect> expectedPoly)
    {
        var e = walk.Entities.Find(x => x.Handle == handle && !x.IsErased);
        if (e is null) return $"射程外：h={handle:X} 不是本图里的存活实体。";
        if (walk.Records.Find(r => r.Handle == handle) is null)
            return $"射程外：h={handle:X} 在对象流里没有对应记录（写侧无重编码面）。";
        if (Math.Abs(e.ExtrusionZ - 1.0) > 1e-9)
            return "射程外：该枚的拉伸方向 Z 非 1（OCS 非默认），几何重编码只按世界系口径写，会改朝向。";

        var cur = xform.TryGetValue(handle, out var prev) ? prev : Affine.Identity;
        var next = cur.Then(delta);
        var why = RebuildGeometry(e, next, expectedShape, expectedPoly);
        if (why is not null) return why;
        xform[handle] = next;
        return null;
    }

    /// <summary>
    /// 按累积仿射重建一枚实体的合成几何并登记回读期望。
    /// 变换后与原几何逐项等价（1e-12 内）判「几何不变，不落盘」——
    /// 一条判据同时覆盖零位移、整圈旋转、比例 1、镜像轴过关键点四种退化，
    /// 也比看矩阵是否恒等更准：镜像轴过圆心时矩阵并不恒等，但圆确实没动。
    /// </summary>
    private static string? RebuildGeometry(DwgEntity e, Affine a,
        Dictionary<ulong, ShapeExpect> expectedShape, Dictionary<ulong, PolyExpect> expectedPoly)
    {
        switch (e.Kind)
        {
            case DwgEntityType.Line:
            {
                var (sx, sy) = a.Map(e.Start.X, e.Start.Y);
                var (ex, ey) = a.Map(e.End.X, e.End.Y);
                if (SamePoint(sx, sy, e.Start.X, e.Start.Y) && SamePoint(ex, ey, e.End.X, e.End.Y))
                    return UnchangedMsg;
                var ln = new SyntheticLine
                {
                    StartX = sx, StartY = sy, StartZ = e.StartZ,
                    EndX = ex, EndY = ey, EndZ = e.EndZ,
                };
                WriteSideEdits.MarkGeometryEdited(e.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.Line, ln, null, null));
                expectedShape[e.Handle] = new ShapeExpect(DwgEntityType.Line, sx, sy, ex, ey);
                return null;
            }
            case DwgEntityType.Circle:
            {
                var (cx, cy) = a.Map(e.Center.X, e.Center.Y);
                double r = e.Radius * a.LengthFactor;
                if (SamePoint(cx, cy, e.Center.X, e.Center.Y) && Math.Abs(r - e.Radius) <= 1e-12)
                    return UnchangedMsg;
                var ci = new SyntheticCircle
                {
                    CenterX = cx, CenterY = cy, CenterZ = e.Elevation,
                    Radius = r, Thickness = e.Thickness,
                };
                WriteSideEdits.MarkGeometryEdited(e.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.Circle, null, ci, null));
                expectedShape[e.Handle] = new ShapeExpect(DwgEntityType.Circle, cx, cy, r);
                return null;
            }
            case DwgEntityType.Arc:
            {
                var (cx, cy) = a.Map(e.Center.X, e.Center.Y);
                double r = e.Radius * a.LengthFactor;
                // 反手性下走向反转：原弧的终点成为新弧的起点，故 start/end 对调后再映射。
                double ns = a.Mirrored ? a.MapAngle(e.EndAngle) : a.MapAngle(e.StartAngle);
                double ne = a.Mirrored ? a.MapAngle(e.StartAngle) : a.MapAngle(e.EndAngle);
                if (SamePoint(cx, cy, e.Center.X, e.Center.Y) && Math.Abs(r - e.Radius) <= 1e-12
                    && Math.Abs(ns - e.StartAngle) <= 1e-12 && Math.Abs(ne - e.EndAngle) <= 1e-12)
                    return UnchangedMsg;
                var ar = new SyntheticArc
                {
                    CenterX = cx, CenterY = cy, CenterZ = e.Elevation,
                    Radius = r, Thickness = e.Thickness,
                    StartAngle = ns, EndAngle = ne,
                };
                WriteSideEdits.MarkGeometryEdited(e.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.Arc, null, null, ar));
                expectedShape[e.Handle] = new ShapeExpect(DwgEntityType.Arc, cx, cy, r);
                return null;
            }
            case DwgEntityType.LwPolyline:
            {
                int n = e.Points.Count;
                if (n < 2) return "射程外：该多段线顶点不足两枚，无从变换。";
                var xs = new double[n];
                var ys = new double[n];
                bool moved = false;
                for (int i = 0; i < n; i++)
                {
                    var (x, y) = a.Map(e.Points[i].X, e.Points[i].Y);
                    xs[i] = x;
                    ys[i] = y;
                    if (!SamePoint(x, y, e.Points[i].X, e.Points[i].Y)) moved = true;
                }
                double k = a.LengthFactor;
                double[]? bulges = e.Bulges.Count > 0
                    ? e.Bulges.Select(a.MapBulge).ToArray() : null;
                bool handChanged = bulges is not null
                    && bulges.Where((b, i) => Math.Abs(b - e.Bulges[i]) > 1e-12).Any();
                if (!moved && !handChanged && Math.Abs(k - 1.0) <= 1e-12)
                    return UnchangedMsg;

                double[]? sw = e.VertexStartWidths.Count > 0
                    ? e.VertexStartWidths.Select(w => w * k).ToArray() : null;
                double[]? ew = e.VertexEndWidths.Count > 0
                    ? e.VertexEndWidths.Select(w => w * k).ToArray() : null;
                var poly = BuildSyntheticPolyline(e, xs, ys, bulges, sw, ew, e.ConstantWidth * k);
                WriteSideEdits.MarkGeometryEdited(e.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.LwPolyline, null, null, null, poly));
                expectedPoly[e.Handle] = new PolyExpect(n, xs[0], ys[0], e.Closed, Bulges: poly.Bulges);
                return null;
            }
            default:
                return $"射程外：几何变换本轮只实证 Line/Circle/Arc/LwPolyline（该枚是 {e.Kind}）。";
        }
    }
}