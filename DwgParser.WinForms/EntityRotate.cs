// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 实体绕基点旋转（AutoCAD ROTATE 的几何部分）。可旋转族与可平移族一致：
/// 那批族的锚点字段齐全，而 Hatch/Table/MLeader/MLine/Tolerance/Viewport/Region/Solid3d/Body
/// 的几何来自块引用、边界段或二进制作业数据，改锚点不等于把图元转过去。
/// 撤销 = 同一函数传 -angle：旋转是刚体变换，反角即精确复原，不必存坐标快照。
/// </summary>
internal static class EntityRotate
{
    public static bool CanRotate(DwgEntity entity) => EntityMove.CanTranslate(entity);

    /// <summary>绕 (bx, by) 逆时针旋转 angle 弧度（DWG 的角度一律弧度）。Z 不动。</summary>
    public static bool TryRotate(DwgEntity entity, double bx, double by, double angle)
    {
        if (!CanRotate(entity)) return false;
        if (angle == 0) return true;

        double cos = Math.Cos(angle), sin = Math.Sin(angle);

        Vec2 Spin(Vec2 p)
        {
            double x = p.X - bx, y = p.Y - by;
            return new Vec2(bx + x * cos - y * sin, by + x * sin + y * cos);
        }

        switch (entity.Kind)
        {
            case DwgEntityType.Line:
            case DwgEntityType.Ray:
            case DwgEntityType.XLine:
                entity.Start = Spin(entity.Start);
                entity.End = Spin(entity.End);
                break;

            case DwgEntityType.Circle:
                entity.Center = Spin(entity.Center);
                break;

            case DwgEntityType.Arc:
                // 弧的起止角是绝对角：圆心转过去之后，角度要整体加 θ 才跟得上
                entity.Center = Spin(entity.Center);
                entity.StartAngle += angle;
                entity.EndAngle += angle;
                break;

            case DwgEntityType.LwPolyline:
            case DwgEntityType.Polyline2D:
                for (int i = 0; i < entity.Points.Count; i++)
                    entity.Points[i] = Spin(entity.Points[i]);
                break;

            case DwgEntityType.Text:
            case DwgEntityType.MText:
            case DwgEntityType.Attrib:
            case DwgEntityType.AttDef:
                entity.Start = Spin(entity.Start);
                // 对齐点只在 justified 文本里参与定位，未使用时不动（同 MOVE 的处理）
                if (entity.HorizMode != 0 || entity.VertMode != 0)
                    entity.AlignmentPoint = Spin(entity.AlignmentPoint);
                entity.Rotation += angle;
                break;

            case DwgEntityType.Insert:
                entity.Start = Spin(entity.Start);
                entity.Rotation += angle;
                break;

            case DwgEntityType.Point:
                entity.Start = Spin(entity.Start);
                break;

            case DwgEntityType.Ellipse:
                // Ellipse 的 Start 是长轴向量（相对圆心），只旋转方向不参与平移
                entity.Center = Spin(entity.Center);
                entity.Start = new Vec2(
                    entity.Start.X * cos - entity.Start.Y * sin,
                    entity.Start.X * sin + entity.Start.Y * cos);
                entity.StartAngle += angle;
                entity.EndAngle += angle;
                break;

            case DwgEntityType.Solid:
            case DwgEntityType.Trace:
                for (int i = 0; i < entity.Corners.Count; i++)
                    entity.Corners[i] = Spin(entity.Corners[i]);
                break;

            case DwgEntityType.Spline:
                // Points 与 FitPoints 是同一批点的两套坐标，转一处漏一处会让拟合分支回弹
                for (int i = 0; i < entity.Points.Count; i++)
                    entity.Points[i] = Spin(entity.Points[i]);
                if (entity is ISpline spline)
                {
                    var fits = spline.FitPoints;
                    for (int i = 0; i < fits.Count; i++)
                    {
                        var p = fits[i];
                        var spun = Spin(new Vec2(p.X, p.Y));
                        fits[i] = (spun.X, spun.Y, p.Z);
                    }
                }
                entity.Start = Spin(entity.Start);
                break;

            default:
                return false;
        }

        return true;
    }
}