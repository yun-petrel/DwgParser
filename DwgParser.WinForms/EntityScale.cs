// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 实体缩放（AutoCAD SCALE 的几何部分）。可缩放族与可平移/可旋转族一致——同一批族锚点齐全。
/// 与旋转的关键差别：缩放不是刚体变换，关掉的是「字高 / 块参照比例 / 多段线线宽」这类
/// 非坐标字段。只挪锚点会让文字块参照原地不动却"看起来没缩放"，所以这些字段必须同步乘 k。
/// 撤销 = 传 1/k：只要 k > 0，逆系数就是精确复原。
/// </summary>
internal static class EntityScale
{
    public static bool CanScale(DwgEntity entity) => EntityMove.CanTranslate(entity);

    /// <summary>以 (bx, by) 为基点按 k 缩放。k 必须为正：零或负比例会把几何压成一点/翻面，且不可逆。</summary>
    public static bool TryScale(DwgEntity entity, double bx, double by, double k)
    {
        if (!CanScale(entity)) return false;
        if (!double.IsFinite(k) || k <= 0) return false;
        if (k == 1) return true;

        Vec2 Scaled(Vec2 p) => new(bx + (p.X - bx) * k, by + (p.Y - by) * k);

        switch (entity.Kind)
        {
            case DwgEntityType.Line:
            case DwgEntityType.Ray:
            case DwgEntityType.XLine:
                entity.Start = Scaled(entity.Start);
                entity.End = Scaled(entity.End);
                break;

            case DwgEntityType.Circle:
                entity.Center = Scaled(entity.Center);
                entity.Radius *= k;
                break;

            case DwgEntityType.Arc:
                // 弧的角度端点不变（缩放不改变方向），只缩圆心与半径
                entity.Center = Scaled(entity.Center);
                entity.Radius *= k;
                break;

            case DwgEntityType.LwPolyline:
            case DwgEntityType.Polyline2D:
                for (int i = 0; i < entity.Points.Count; i++)
                    entity.Points[i] = Scaled(entity.Points[i]);
                // 线宽是世界单位，跟着缩放；顶点宽度也一并按比例走
                entity.ConstantWidth *= k;
                for (int i = 0; i < entity.VertexStartWidths.Count; i++)
                    entity.VertexStartWidths[i] *= k;
                for (int i = 0; i < entity.VertexEndWidths.Count; i++)
                    entity.VertexEndWidths[i] *= k;
                break;

            case DwgEntityType.Text:
            case DwgEntityType.MText:
            case DwgEntityType.Attrib:
            case DwgEntityType.AttDef:
                entity.Start = Scaled(entity.Start);
                if (entity.HorizMode != 0 || entity.VertMode != 0)
                    entity.AlignmentPoint = Scaled(entity.AlignmentPoint);
                entity.Height *= k;   // 字高不缩，视觉上就只是挪了个位置
                break;

            case DwgEntityType.Insert:
                // 块参照靠 ScaleX/ScaleY 表达自身尺寸；Z 保持不动（二维缩放，与 CAD 一致）
                entity.Start = Scaled(entity.Start);
                entity.ScaleX *= k;
                entity.ScaleY *= k;
                break;

            case DwgEntityType.Point:
                entity.Start = Scaled(entity.Start);
                break;

            case DwgEntityType.Ellipse:
                entity.Center = Scaled(entity.Center);
                entity.Start = new Vec2(entity.Start.X * k, entity.Start.Y * k); // 长轴向量按比例伸缩
                entity.Radius *= k;
                break;

            case DwgEntityType.Solid:
            case DwgEntityType.Trace:
                for (int i = 0; i < entity.Corners.Count; i++)
                    entity.Corners[i] = Scaled(entity.Corners[i]);
                break;

            case DwgEntityType.Spline:
                // Points 与 FitPoints 是同一批点的两套坐标，缩一处漏一处会让拟合分支回弹
                for (int i = 0; i < entity.Points.Count; i++)
                    entity.Points[i] = Scaled(entity.Points[i]);
                if (entity is ISpline spline)
                {
                    var fits = spline.FitPoints;
                    for (int i = 0; i < fits.Count; i++)
                    {
                        var p = fits[i];
                        var sp = Scaled(new Vec2(p.X, p.Y));
                        fits[i] = (sp.X, sp.Y, p.Z);
                    }
                }
                entity.Start = Scaled(entity.Start);
                break;

            default:
                return false;
        }

        return true;
    }
}