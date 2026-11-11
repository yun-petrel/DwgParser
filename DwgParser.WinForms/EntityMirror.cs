// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 实体关于镜像线的反射（AutoCAD MIRROR 的几何部分）。可镜像族与可平移/可旋/可缩族一致：
/// 同一批族锚点齐全，而 Hatch/Table/MLeader/MLine/Tolerance/Viewport/Region/Solid3d/Body
/// 的几何来自块引用、边界段或二进制作业数据，改锚点不等于把图元反射过去。
/// 撤销 = 同一函数再反射一次：反射是对合变换，逆变换就是它自己，因此只需存镜像线，
/// 不必为每个顶点留坐标快照。
/// 与旋转的关键差别：反射带手性翻转。角度类字段不能简单加 θ，要「2φ - θ」；
/// 弧与椭圆还要交换起止角——原弧是 CCW 从 start 到 end，反射后方向反了，
/// 只取 2φ-θ 会得到 complementary 弧（补弧），两端互换才仍是同一段弧。
/// 多段线的凸度必须取反，否则弧段的弯曲方向会留在另一侧。
/// </summary>
internal static class EntityMirror
{
    public static bool CanMirror(DwgEntity entity) => EntityMove.CanTranslate(entity);

    /// <summary>
    /// 关于经过 (x1,y1)-(x2,y2) 的直线做反射。镜像线退化（两点重合）时拒绝：
    /// 没有方向的线无法定义反射面，静默放过会得到随机的翻面结果。
    /// </summary>
    public static bool TryMirror(DwgEntity entity, double x1, double y1, double x2, double y2)
    {
        if (!CanMirror(entity)) return false;

        double dx = x2 - x1, dy = y2 - y1;
        double len2 = dx * dx + dy * dy;
        if (!double.IsFinite(len2) || len2 <= 1e-18) return false;

        // 单位方向 (cosφ, sinφ) 的反射矩阵：P' - A = R(2φ) · diag(1,-1) · (P - A)
        double cos2 = (dx * dx - dy * dy) / len2;
        double sin2 = 2.0 * dx * dy / len2;
        double phi = Math.Atan2(dy, dx);

        Vec2 Refl(Vec2 p)
        {
            double x = p.X - x1, y = p.Y - y1;
            return new Vec2(x1 + x * cos2 + y * sin2, y1 + x * sin2 - y * cos2);
        }

        // 方向量（角度、长轴向量）只翻转不平移，用同一矩阵去掉平移项
        Vec2 FlipVector(Vec2 v) => new(v.X * cos2 + v.Y * sin2, v.X * sin2 - v.Y * cos2);

        double FlipAngle(double a) => 2.0 * phi - a;

        switch (entity.Kind)
        {
            case DwgEntityType.Line:
            case DwgEntityType.Ray:
            case DwgEntityType.XLine:
                entity.Start = Refl(entity.Start);
                entity.End = Refl(entity.End);
                break;

            case DwgEntityType.Circle:
                // 圆是各向同性的：圆心反射后半径不变
                entity.Center = Refl(entity.Center);
                break;

            case DwgEntityType.Arc:
                entity.Center = Refl(entity.Center);
                SwapArcAngles(entity, FlipAngle);
                break;

            case DwgEntityType.LwPolyline:
            case DwgEntityType.Polyline2D:
                for (int i = 0; i < entity.Points.Count; i++)
                    entity.Points[i] = Refl(entity.Points[i]);
                // 凸度 = tan(夹角/4)，正负号编码弧段在弦的哪一侧；镜像后必须整体取反
                for (int i = 0; i < entity.Bulges.Count; i++)
                    entity.Bulges[i] = -entity.Bulges[i];
                break;

            case DwgEntityType.Text:
            case DwgEntityType.MText:
            case DwgEntityType.Attrib:
            case DwgEntityType.AttDef:
                // 等价 AutoCAD 的 MIRRTEXT=0：插入点与方向跟着翻，字本身保持可读（不写反字）
                entity.Start = Refl(entity.Start);
                if (entity.HorizMode != 0 || entity.VertMode != 0)
                    entity.AlignmentPoint = Refl(entity.AlignmentPoint);
                entity.Rotation = FlipAngle(entity.Rotation);
                break;

            case DwgEntityType.Insert:
                // 块参照的局部变换是 T·R·S，反射插到最左侧后等价于「位置反射 + 角度 2φ-θ + ScaleY 取负」。
                // 只翻位置和角度而不动比例，块内非对称图形会留在原位——这正是「看起来镜像了其实没有」的坑。
                entity.Start = Refl(entity.Start);
                entity.Rotation = FlipAngle(entity.Rotation);
                entity.ScaleY = -entity.ScaleY;
                break;

            case DwgEntityType.Point:
                entity.Start = Refl(entity.Start);
                break;

            case DwgEntityType.Ellipse:
                // Start 是长轴向量（相对圆心）：只翻转方向；角度端点同弧族，交换起止再取 2φ-θ
                entity.Center = Refl(entity.Center);
                entity.Start = FlipVector(entity.Start);
                SwapArcAngles(entity, FlipAngle);
                break;

            case DwgEntityType.Solid:
            case DwgEntityType.Trace:
                for (int i = 0; i < entity.Corners.Count; i++)
                    entity.Corners[i] = Refl(entity.Corners[i]);
                break;

            case DwgEntityType.Spline:
                // Points 与 FitPoints 是同一批点的两套坐标，两处都反射，漏一处拟合分支会回弹
                for (int i = 0; i < entity.Points.Count; i++)
                    entity.Points[i] = Refl(entity.Points[i]);
                if (entity is ISpline spline)
                {
                    var fits = spline.FitPoints;
                    for (int i = 0; i < fits.Count; i++)
                    {
                        var p = fits[i];
                        var flipped = Refl(new Vec2(p.X, p.Y));
                        fits[i] = (flipped.X, flipped.Y, p.Z);
                    }
                }
                entity.Start = Refl(entity.Start);
                break;

            default:
                return false;
        }

        return true;
    }

    /// <summary>弧与椭圆的角度端点：反射后方向反转，起止互换并用 2φ-θ 才是同一段弧。</summary>
    private static void SwapArcAngles(DwgEntity entity, Func<double, double> flipAngle)
    {
        double start = entity.StartAngle;
        double end = entity.EndAngle;
        entity.StartAngle = flipAngle(end);
        entity.EndAngle = flipAngle(start);
    }
}