// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 拉伸（AutoCAD STRETCH 的几何部分）：用一个矩形窗口圈住要动的部位，指定位移，
/// **窗内的关键点跟着走、窗外的留住**——这是 STRETCH 与 MOVE 的根本差别，
/// 也是它在「改图」里不可替代的原因：加长一段墙、把一个角拉出去、调节点位置，
/// 用 MOVE 会把整条线搬走。
///
/// 关键点直接复用 <see cref="EntityGrip.Collect"/> 的夹点定义（直线两端、多段线各顶点、
/// 圆/弧/椭圆为圆心、文字/块为插入点、SOLID 为角点），写回也复用
/// <see cref="EntityGrip.TryDrag"/>：夹点拖动与拉伸在「把一个点挪到新位置」这件事上是同一件事，
/// 两条路径共用同一写回语义，才不会出现「拖得动、拉不动」的不一致。
///
/// 窗内没有夹点、但实体本身穿过窗口时（横穿窗口的直线、只压到边缘的圆）按**整体移动**处理：
/// 这类对象没有「一端在内一端在外」的区分，CAD 也是整条搬走。判「穿过」用实体与矩形边界的
/// 真实相交，而不是包围盒相交——包围盒会把斜线外侧的一大片误判成穿过。
/// </summary>
internal static class EntityStretch
{
    private const double Eps = 1e-9;

    /// <summary>窗口矩形（已规范化：Min 是左下、Max 是右上）。</summary>
    public readonly record struct StretchBox(Vec2 Min, Vec2 Max)
    {
        public static StretchBox From(Vec2 a, Vec2 b) => new(
            new Vec2(Math.Min(a.X, b.X), Math.Min(a.Y, b.Y)),
            new Vec2(Math.Max(a.X, b.X), Math.Max(a.Y, b.Y)));

        public bool Contains(Vec2 p) => p.X >= Min.X - Eps && p.X <= Max.X + Eps
                                    && p.Y >= Min.Y - Eps && p.Y <= Max.Y + Eps;

        /// <summary>线段与矩形是否相交（端点在内部，或与四条边之一真正相交）。</summary>
        public bool IntersectsSegment(Vec2 a, Vec2 b)
        {
            if (Contains(a) || Contains(b)) return true;

            var p1 = new Vec2(Min.X, Min.Y);
            var p2 = new Vec2(Max.X, Min.Y);
            var p3 = new Vec2(Max.X, Max.Y);
            var p4 = new Vec2(Min.X, Max.Y);
            return Crosses(a, b, p1, p2) || Crosses(a, b, p2, p3)
                || Crosses(a, b, p3, p4) || Crosses(a, b, p4, p1);
        }
    }

    /// <summary>窗内夹点的一次位移。</summary>
    public readonly record struct GripMove(DwgEntity Entity, int GripIndex, Vec2 OldPoint, Vec2 NewPoint);

    /// <summary>
    /// 生成拉伸方案：<paramref name="grips"/> 是窗内夹点的逐个位移，
    /// <paramref name="moves"/> 是「穿过窗口但没有窗内夹点」需整体平移的实体。
    /// 两者互斥——同一实体先命中夹点就不再整体移动，否则会位移两次。
    /// </summary>
    public static void BuildPlan(
        IReadOnlyList<DwgEntity> candidates, StretchBox box, Vec2 delta,
        List<GripMove> grips, List<DwgEntity> moves)
    {
        grips.Clear();
        moves.Clear();

        var segs = new List<(Vec2 A, Vec2 B)>(16);
        foreach (var entity in candidates)
        {
            bool anyGripInside = false;
            if (EntityGrip.Supports(entity))
            {
                foreach (var grip in EntityGrip.Collect(entity))
                {
                    if (!box.Contains(grip.Point)) continue;
                    anyGripInside = true;
                    grips.Add(new GripMove(
                        entity, grip.Index, grip.Point,
                        new Vec2(grip.Point.X + delta.X, grip.Point.Y + delta.Y)));
                }
            }

            if (anyGripInside) continue;

            if (!TouchesBox(entity, box, segs)) continue;
            moves.Add(entity);
        }
    }

    /// <summary>实体是否与窗口相交。可折线化的族按真实线段判定，其余退到关键点判定。</summary>
    private static bool TouchesBox(DwgEntity entity, StretchBox box, List<(Vec2 A, Vec2 B)> segs)
    {
        segs.Clear();
        EntityTrim.AppendSegments(entity, segs);
        if (segs.Count > 0)
        {
            foreach (var (a, b) in segs)
                if (box.IntersectsSegment(a, b)) return true;
            return false;
        }

        // 文字/块/点/SOLID 等没有可折线化的几何：用关键点（插入点、角点）判定
        if (box.Contains(entity.Start)) return true;
        foreach (var corner in entity.Corners)
            if (box.Contains(corner)) return true;

        if (entity.Kind is DwgEntityType.Circle or DwgEntityType.Arc or DwgEntityType.Ellipse)
            return CircleTouchesBox(entity.Center, Math.Abs(entity.Radius), box);

        return false;
    }

    /// <summary>圆与矩形的最近距离判定（矩形到圆心最近点距离 ≤ 半径即相交）。</summary>
    private static bool CircleTouchesBox(Vec2 center, double radius, StretchBox box)
    {
        if (!double.IsFinite(radius) || radius < 0) return false;

        double dx = center.X < box.Min.X ? box.Min.X - center.X
                  : center.X > box.Max.X ? center.X - box.Max.X
                  : 0;
        double dy = center.Y < box.Min.Y ? box.Min.Y - center.Y
                  : center.Y > box.Max.Y ? center.Y - box.Max.Y
                  : 0;

        return dx * dx + dy * dy <= radius * radius + Eps;
    }

    /// <summary>线段 ab 与 cd 是否真正相交（不含端点重叠的退化情形也按相交处理）。</summary>
    private static bool Crosses(Vec2 a, Vec2 b, Vec2 c, Vec2 d)
    {
        double rx = b.X - a.X, ry = b.Y - a.Y;
        double sx = d.X - c.X, sy = d.Y - c.Y;

        double denom = rx * sy - ry * sx;
        if (Math.Abs(denom) <= Eps * Math.Max(1, Math.Abs(rx) + Math.Abs(ry) + Math.Abs(sx) + Math.Abs(sy)))
            return false; // 平行：交点只可能落在端点，已由 Contains 覆盖

        double ex = c.X - a.X, ey = c.Y - a.Y;
        double t = (ex * sy - ey * sx) / denom;
        double u = (ex * ry - ey * rx) / denom;
        return t >= -Eps && t <= 1 + Eps && u >= -Eps && u <= 1 + Eps;
    }
}