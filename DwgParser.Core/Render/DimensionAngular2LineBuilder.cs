// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.Core.Render;

/// <summary>
/// 两线式角度标注（DIMANGULAR 的「选两条直线」形态，子类型 Ang2ln）的字段构建器。
///
/// 与 <see cref="DimensionRenderer.PlanAng2ln"/> 成对：那边按 Points[0..3] 取两条线的四个端点，
/// 求交点后各自取「离交点较远的那端」当角边，再按 DimTextMid（缺省为两端点中点）选一侧的角。
/// 因此这里原样装填四个端点，并把量值算成同一段跨度——选角规则直接复用
/// <see cref="DimensionRenderer.AngularSpan"/>，不另写一套（那正是最易长漂移的地方）。
///
/// 退化一律拒绝：两线平行/共线无交点、某条线两点重合、交点到两个远端点都几乎为零（画不出弧）。
/// </summary>
public static class DimensionAngular2LineBuilder
{
    private const double Tol = 1e-9;

    /// <summary>
    /// 构建一枚 Ang2ln 角度标注。<paramref name="a"/>/<paramref name="b"/> 为第一条线的两个端点，
    /// <paramref name="c"/>/<paramref name="d"/> 为第二条线；成功返回 true 并给出实体。
    /// </summary>
    public static bool TryBuild(Vec2 a, Vec2 b, Vec2 c, Vec2 d,
        out DwgEntity? entity, out string reason)
    {
        entity = null;
        reason = "";

        if (!IsFinite(a) || !IsFinite(b) || !IsFinite(c) || !IsFinite(d))
        {
            reason = "取点坐标不是有限值";
            return false;
        }
        if (Dist(a, b) < Tol)
        {
            reason = "第一条线的两点重合，定不出方向";
            return false;
        }
        if (Dist(c, d) < Tol)
        {
            reason = "第二条线的两点重合，定不出方向";
            return false;
        }

        if (Intersect(a, b, c, d) is not { } v)
        {
            reason = "两条线平行或共线，没有夹角可标";
            return false;
        }

        // 与渲染器同一条规则：每条线取离交点较远的那端当角边端点
        Vec2 x1 = Dist(a, v) > Dist(b, v) ? a : b;
        Vec2 x2 = Dist(c, v) > Dist(d, v) ? c : d;
        if (Dist(x1, v) < Tol || Dist(x2, v) < Tol)
        {
            reason = "交点与线的端点重合，画不出角度弧";
            return false;
        }

        var def = new Vec2((x1.X + x2.X) / 2, (x1.Y + x2.Y) / 2);
        var (lo, hi) = DimensionRenderer.AngularSpan(v, x1, x2, def);
        if (!DimensionRenderer.IsSpanValid(lo, hi))
        {
            reason = "两条线方向重合，没有可标注的角";
            return false;
        }

        var e = new DwgEntity
        {
            Kind = DwgEntityType.Dimension,
            DimSubtype = "Ang2ln",
            Measurement = hi - lo,
        };
        e.Points.Add(a);
        e.Points.Add(b);
        e.Points.Add(c);
        e.Points.Add(d);
        entity = e;
        return true;
    }

    /// <summary>两直线求交；平行/共线返回 null（与渲染器同一判式）。</summary>
    private static Vec2? Intersect(Vec2 a, Vec2 b, Vec2 c, Vec2 d)
    {
        double d1x = b.X - a.X, d1y = b.Y - a.Y;
        double d2x = d.X - c.X, d2y = d.Y - c.Y;
        double den = d1x * d2y - d1y * d2x;
        if (Math.Abs(den) < 1e-12) return null;
        double t = ((c.X - a.X) * d2y - (c.Y - a.Y) * d2x) / den;
        var v = new Vec2(a.X + d1x * t, a.Y + d1y * t);
        return IsFinite(v) ? v : null;
    }

    private static double Dist(Vec2 p, Vec2 q)
    {
        double dx = q.X - p.X, dy = q.Y - p.Y;
        return Math.Sqrt(dx * dx + dy * dy);
    }

    private static bool IsFinite(Vec2 p) => double.IsFinite(p.X) && double.IsFinite(p.Y);
}