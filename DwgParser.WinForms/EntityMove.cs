// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 实体平移（AutoCAD MOVE 的几何部分）。只按实体族改各自的锚点字段，
/// 不碰颜色/图层/线型；不支持的类型明确返回 false，由调用方跳过并报数，
/// 绝不「猜一个字段改上去」——那会把图元改成四不像。
/// </summary>
internal static class EntityMove
{
    /// <summary>
    /// 可平移的实体族。Hatch/Table/MLeader/MLine/Tolerance/Viewport/Region/Solid3d/Body
    /// 的几何是块引用、边界段或二进制作业数据，改锚点无法正确平移；Dimension 的显示内容
    /// 由匿名块渲染，改 defpoint 也不等于移动尺寸线，故一并排除。
    /// </summary>
    private static readonly HashSet<DwgEntityType> Supported = new()
    {
        DwgEntityType.Line,
        DwgEntityType.Ray,
        DwgEntityType.XLine,
        DwgEntityType.Circle,
        DwgEntityType.Arc,
        DwgEntityType.LwPolyline,
        DwgEntityType.Polyline2D,
        DwgEntityType.Text,
        DwgEntityType.MText,
        DwgEntityType.Attrib,
        DwgEntityType.AttDef,
        DwgEntityType.Insert,
        DwgEntityType.Point,
        DwgEntityType.Ellipse,
        DwgEntityType.Solid,
        DwgEntityType.Trace,
        DwgEntityType.Spline
    };

    public static bool CanTranslate(DwgEntity entity) => Supported.Contains(entity.Kind);

    /// <summary>按族平移；dx/dy 为图纸单位，Z 不动（二维移动）。</summary>
    public static bool TryTranslate(DwgEntity entity, double dx, double dy)
    {
        if (!CanTranslate(entity)) return false;

        switch (entity.Kind)
        {
            case DwgEntityType.Line:
            case DwgEntityType.Ray:
            case DwgEntityType.XLine:
                entity.Start = Shift(entity.Start, dx, dy);
                entity.End = Shift(entity.End, dx, dy);
                break;

            case DwgEntityType.Circle:
            case DwgEntityType.Arc:
                entity.Center = Shift(entity.Center, dx, dy);
                break;

            case DwgEntityType.LwPolyline:
            case DwgEntityType.Polyline2D:
                for (int i = 0; i < entity.Points.Count; i++)
                    entity.Points[i] = Shift(entity.Points[i], dx, dy);
                break;

            case DwgEntityType.Text:
            case DwgEntityType.MText:
            case DwgEntityType.Attrib:
            case DwgEntityType.AttDef:
                entity.Start = Shift(entity.Start, dx, dy);
                // 对齐点只在 justified 文本里参与定位（HorizMode/VertMode 非 0），
                // 未使用时不平移，避免把默认 (0,0) 改成 (dx,dy)
                if (entity.HorizMode != 0 || entity.VertMode != 0)
                    entity.AlignmentPoint = Shift(entity.AlignmentPoint, dx, dy);
                break;

            case DwgEntityType.Insert:
            case DwgEntityType.Point:
                entity.Start = Shift(entity.Start, dx, dy);
                break;

            case DwgEntityType.Ellipse:
                // Ellipse 的 Start 是长轴向量，不是位置；只移中心
                entity.Center = Shift(entity.Center, dx, dy);
                break;

            case DwgEntityType.Solid:
            case DwgEntityType.Trace:
                for (int i = 0; i < entity.Corners.Count; i++)
                    entity.Corners[i] = Shift(entity.Corners[i], dx, dy);
                break;

            case DwgEntityType.Spline:
                // Points 是控制点/拟合点的二维投影，FitPoints 是同一批点的三维副本（仅 Bezier 分支有）；
                // 两处都要动，否则拟合分支的 FitPoints 会留在原处，reload 后曲线回弹。
                for (int i = 0; i < entity.Points.Count; i++)
                    entity.Points[i] = Shift(entity.Points[i], dx, dy);
                if (entity is ISpline spline)
                {
                    var fits = spline.FitPoints;
                    for (int i = 0; i < fits.Count; i++)
                    {
                        var p = fits[i];
                        fits[i] = (p.X + dx, p.Y + dy, p.Z);
                    }
                }
                entity.Start = Shift(entity.Start, dx, dy);
                break;

            default:
                return false;
        }

        return true;
    }

    private static Vec2 Shift(Vec2 p, double dx, double dy) => new(p.X + dx, p.Y + dy);
}