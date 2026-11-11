// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 偏移（AutoCAD OFFSET 的几何部分），采用「通过点」方式：给定一个点，生成过该点、且与原对象
/// 等距平行的副本。这样不必让用户先输入距离、再点一次方向——一次点击同时给出了距离与侧。
///
/// 只做能精确偏移的族：直线/射线/构造线（沿法向平移）、圆/圆弧（同心、半径改为点到圆心距离）。
/// 多段线的偏移要按每段法向求交并处理凹凸角、自交与圆弧段，算法量大且容易产生微小自交，
/// 与其给出「看起来差不多」的近似结果，不如明确报「暂不支持」——那批类型交给专用工具更稳妥。
/// </summary>
internal static class EntityOffset
{
    public static bool CanOffset(DwgEntity entity) => entity.Kind is
        DwgEntityType.Line or DwgEntityType.Ray or DwgEntityType.XLine
        or DwgEntityType.Circle or DwgEntityType.Arc;

    /// <summary>
    /// 生成偏移副本。返回 null 表示无意义结果：通过点正落在原对象上（距离为 0）、
    /// 源对象长度退化、或该族不支持。
    /// </summary>
    public static DwgEntity? Offset(DwgEntity source, Vec2 through)
    {
        if (!CanOffset(source)) return null;

        switch (source.Kind)
        {
            case DwgEntityType.Line:
            case DwgEntityType.Ray:
            case DwgEntityType.XLine:
            {
                double dx = source.End.X - source.Start.X;
                double dy = source.End.Y - source.Start.Y;
                double len = Math.Sqrt(dx * dx + dy * dy);
                if (!double.IsFinite(len) || len < 1e-12) return null;

                // 有符号距离（叉积 / 长度）：符号即决定偏到哪一侧，平移 signed 刚好过通过点
                double signed = ((through.X - source.Start.X) * dy
                                 - (through.Y - source.Start.Y) * dx) / len;
                if (!double.IsFinite(signed) || Math.Abs(signed) < 1e-9) return null;

                double nx = -dy / len, ny = dx / len;
                double ox = signed * nx, oy = signed * ny;

                var line = source.Clone();
                line.Start = new Vec2(source.Start.X + ox, source.Start.Y + oy);
                line.End = new Vec2(source.End.X + ox, source.End.Y + oy);
                return line;
            }

            case DwgEntityType.Circle:
            case DwgEntityType.Arc:
            {
                double r = Distance(source.Center, through);
                if (!double.IsFinite(r) || r < 1e-9) return null;
                if (Math.Abs(r - source.Radius) < 1e-9) return null; // 点就在原对象上，偏移量为 0

                var copy = source.Clone();
                copy.Radius = r; // 角度端点不变：同心偏移不改变弧的起止方向
                return copy;
            }

            default:
                return null;
        }
    }

    /// <summary>通过点到源对象的最近距离（预览读数用）；不支持的族返回 null。</summary>
    public static double? DistanceTo(DwgEntity entity, Vec2 p)
    {
        switch (entity.Kind)
        {
            case DwgEntityType.Line:
            case DwgEntityType.Ray:
            case DwgEntityType.XLine:
            {
                double dx = entity.End.X - entity.Start.X;
                double dy = entity.End.Y - entity.Start.Y;
                double len = Math.Sqrt(dx * dx + dy * dy);
                if (!double.IsFinite(len) || len < 1e-12) return null;
                return Math.Abs(((p.X - entity.Start.X) * dy - (p.Y - entity.Start.Y) * dx) / len);
            }

            case DwgEntityType.Circle:
            case DwgEntityType.Arc:
                return Math.Abs(Distance(entity.Center, p) - entity.Radius);

            default:
                return null;
        }
    }

    private static double Distance(Vec2 a, Vec2 b)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        return Math.Sqrt(dx * dx + dy * dy);
    }
}