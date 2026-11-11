// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 合并（AutoCAD JOIN 的「直线族」分支）的几何部分：把若干条首尾相接的直线 / 全直线段多段线
/// 串成一条对象。
///
/// 只做直线族：含圆弧段的多段线合并需要处理凸度在拼接处的重组（弧与弧相接时可能合成一条新弧、
/// 也可能退化成直线），那是另一类问题，先明确报「暂不支持」，避免给出看着连上、几何却错的轮廓。
///
/// 结果形态按拓扑决定：一条开放的共线链 -> LINE（CAD 里合并共线线段就该得到一条直线）；
/// 有转折 -> LWPOLYLINE；首尾相接成环 -> 闭合 LWPOLYLINE。
/// 分叉（某端点被三条以上线段共用）不合并：CAD 的 JOIN 也拒绝这种输入，
/// 因为「该往哪边接」没有唯一答案，硬合并只会吞掉用户没选中的那部分拓扑。
/// </summary>
internal static class EntityJoin
{
    /// <summary>判断是否属于可合并的族：直线，或凸度全为 0 的多段线。</summary>
    public static bool IsJoinable(DwgEntity entity)
    {
        if (entity.Kind == DwgEntityType.Line) return true;
        if (entity.Kind is not (DwgEntityType.LwPolyline or DwgEntityType.Polyline2D)) return false;
        if (entity.Points.Count < 2) return false;
        foreach (double b in entity.Bulges)
        {
            if (!double.IsFinite(b) || Math.Abs(b) > 1e-9) return false;
        }
        return true;
    }

    /// <summary>
    /// 合并。失败时 reason 给出具体原因（数量不足、含弧、分叉、断开、多段孤立链、退化）。
    /// 成功时 result 是一条新对象，属性（图层/颜色）取自第一个源，调用方负责替换源对象。
    /// </summary>
    public static bool TryJoin(IReadOnlyList<DwgEntity> sources, out DwgEntity? result, out string reason)
    {
        result = null;
        reason = string.Empty;

        if (sources.Count < 2)
        {
            reason = "至少需要选中两个对象";
            return false;
        }
        foreach (var e in sources)
        {
            if (!IsJoinable(e))
            {
                reason = "合并仅支持直线与全直线段多段线（含圆弧段的多段线暂不支持）";
                return false;
            }
        }

        double tol = ToleranceOf(sources);

        // 1) 拆边 + 端点聚类
        var nodes = new List<Vec2>(8);
        var edges = new List<(int A, int B)>(8);
        foreach (var e in sources)
        {
            if (e.Kind == DwgEntityType.Line)
            {
                int a = NodeOf(nodes, e.Start, tol);
                int b = NodeOf(nodes, e.End, tol);
                if (a == b) continue; // 退化线（长度小于容差）不参与
                edges.Add((a, b));
                continue;
            }

            var pts = e.Points;
            int prev = NodeOf(nodes, pts[0], tol);
            for (int i = 1; i < pts.Count; i++)
            {
                int cur = NodeOf(nodes, pts[i], tol);
                if (cur != prev) edges.Add((prev, cur));
                prev = cur;
            }
            if (e.Closed)
            {
                int first = NodeOf(nodes, pts[0], tol);
                if (first != prev) edges.Add((prev, first));
            }
        }

        if (edges.Count < 2)
        {
            reason = "没有可合并的边（对象长度过短或全部退化）";
            return false;
        }

        // 2) 度数：>2 是分叉，直接拒绝；1 的个数只能是 0（闭环）或 2（开放链）
        var incident = new List<int>[nodes.Count];
        for (int i = 0; i < incident.Length; i++) incident[i] = new List<int>(2);
        for (int i = 0; i < edges.Count; i++)
        {
            incident[edges[i].A].Add(i);
            incident[edges[i].B].Add(i);
        }

        int openEnds = 0;
        for (int i = 0; i < nodes.Count; i++)
        {
            int deg = incident[i].Count;
            if (deg > 2)
            {
                reason = "存在分叉点（同一端点被三条以上线段共用），无法确定合并顺序";
                return false;
            }
            if (deg == 1) openEnds++;
        }
        if (openEnds != 0 && openEnds != 2)
        {
            reason = $"选中对象构成 {openEnds / 2} 条互不相连的链，请只选一条连续的链";
            return false;
        }

        // 3) 沿边遍历
        bool closed = openEnds == 0;
        var order = new List<int>(edges.Count + 1);
        var used = new bool[edges.Count];
        int startNode = closed ? 0 : FirstDegreeOne(incident);
        int current = startNode;
        order.Add(current);

        for (int step = 0; step < edges.Count; step++)
        {
            int nextEdge = -1;
            foreach (int ei in incident[current])
            {
                if (used[ei]) continue;
                nextEdge = ei;
                break;
            }
            if (nextEdge < 0) break;

            used[nextEdge] = true;
            var (ea, eb) = edges[nextEdge];
            current = ea == current ? eb : ea;
            order.Add(current);
        }

        for (int i = 0; i < used.Length; i++)
        {
            if (!used[i])
            {
                reason = "选中对象不是一条连续的链（存在断开或多余的环）";
                return false;
            }
        }

        // 4) 顶点序列：闭环去掉重复的收尾点
        var points = new List<Vec2>(order.Count);
        foreach (int n in order) points.Add(nodes[n]);
        if (closed && points.Count > 1) points.RemoveAt(points.Count - 1);
        if (points.Count < 2)
        {
            reason = "合并后顶点不足，结果退化";
            return false;
        }

        // 5) 结果形态：共线 -> LINE；否则多段线
        bool collinear = IsCollinear(points, tol);
        if (collinear && closed)
        {
            reason = "首尾相接且完全共线，合并结果退化";
            return false;
        }

        var merged = sources[0].Clone();
        merged.Points.Clear();
        merged.Bulges.Clear();
        merged.Closed = closed && !collinear;

        if (collinear)
        {
            merged.Kind = DwgEntityType.Line;
            merged.Start = points[0];
            merged.End = points[^1];
        }
        else
        {
            merged.Kind = DwgEntityType.LwPolyline;
            merged.Points.AddRange(points);
            int bulgeCount = merged.Closed ? points.Count : points.Count - 1;
            for (int i = 0; i < bulgeCount; i++) merged.Bulges.Add(0.0);
        }

        result = merged;
        return true;
    }

    /// <summary>
    /// 端点容差：按包围盒对角线的百万分之一给，再兜一个 1e-6 下限。
    /// 写死绝对容差在不同单位的图纸上会一半太松一半太紧（毫米图与米图差三个数量级）。
    /// </summary>
    private static double ToleranceOf(IReadOnlyList<DwgEntity> sources)
    {
        double minX = double.MaxValue, minY = double.MaxValue;
        double maxX = double.MinValue, maxY = double.MinValue;
        bool any = false;

        foreach (var e in sources)
        {
            if (e.Kind == DwgEntityType.Line)
            {
                any = true;
                minX = Math.Min(minX, Math.Min(e.Start.X, e.End.X));
                minY = Math.Min(minY, Math.Min(e.Start.Y, e.End.Y));
                maxX = Math.Max(maxX, Math.Max(e.Start.X, e.End.X));
                maxY = Math.Max(maxY, Math.Max(e.Start.Y, e.End.Y));
                continue;
            }
            foreach (var p in e.Points)
            {
                any = true;
                minX = Math.Min(minX, p.X);
                minY = Math.Min(minY, p.Y);
                maxX = Math.Max(maxX, p.X);
                maxY = Math.Max(maxY, p.Y);
            }
        }

        if (!any) return 1e-6;
        double diag = Math.Sqrt((maxX - minX) * (maxX - minX) + (maxY - minY) * (maxY - minY));
        return Math.Max(1e-6, diag * 1e-6);
    }

    private static int NodeOf(List<Vec2> nodes, Vec2 p, double tol)
    {
        for (int i = 0; i < nodes.Count; i++)
        {
            double dx = nodes[i].X - p.X, dy = nodes[i].Y - p.Y;
            if (dx * dx + dy * dy <= tol * tol) return i;
        }
        nodes.Add(p);
        return nodes.Count - 1;
    }

    private static int FirstDegreeOne(List<int>[] incident)
    {
        for (int i = 0; i < incident.Length; i++)
        {
            if (incident[i].Count == 1) return i;
        }
        return 0;
    }

    /// <summary>所有中间点是否都落在首末点连线上（容差内）。闭合环必然不共线，调用方已先排除。</summary>
    private static bool IsCollinear(List<Vec2> points, double tol)
    {
        var a = points[0];
        var b = points[^1];
        double dx = b.X - a.X, dy = b.Y - a.Y;
        double len = Math.Sqrt(dx * dx + dy * dy);
        if (!double.IsFinite(len) || len < 1e-12) return false;

        for (int i = 1; i + 1 < points.Count; i++)
        {
            double d = Math.Abs((points[i].X - a.X) * dy - (points[i].Y - a.Y) * dx) / len;
            if (d > tol) return false;
        }
        return true;
    }
}