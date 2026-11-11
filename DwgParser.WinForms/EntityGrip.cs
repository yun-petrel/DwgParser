// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 夹点（AutoCAD Grip）的几何部分：给一个实体列出可拖动的关键点，以及把某个夹点拖到新位置后
/// 如何写回实体。索引是「收集顺序」，<see cref="Collect"/> 与 <see cref="TryDrag"/> 必须一一对应。
///
/// 与 MOVE 的差别：MOVE 是整组平移，夹点只动一个点——线端点拉伸、多段线顶点挪位、圆/弧移圆心。
/// 语义不确定的族一律不提供夹点（Spline 的控制点与拟合点是两套坐标，只改一套会让曲线错位；
/// Hatch/Table/Dimension 等本来就是块引用或边段，没有可拖的点）。
/// </summary>
internal static class EntityGrip
{
    /// <summary>顶点过多的多段线不画夹点：每帧几百个方块既看不清也拖不准。</summary>
    private const int MaxVertexGrips = 128;

    public readonly record struct Grip(int Index, Vec2 Point);

    /// <summary>该实体是否提供夹点。</summary>
    public static bool Supports(DwgEntity entity) => entity.Kind switch
    {
        DwgEntityType.Line or DwgEntityType.Ray or DwgEntityType.XLine => true,
        DwgEntityType.LwPolyline or DwgEntityType.Polyline2D => true,
        DwgEntityType.Text or DwgEntityType.MText or DwgEntityType.Attrib
            or DwgEntityType.AttDef or DwgEntityType.Insert or DwgEntityType.Point => true,
        DwgEntityType.Circle or DwgEntityType.Arc or DwgEntityType.Ellipse => true,
        DwgEntityType.Solid or DwgEntityType.Trace => true,
        _ => false
    };

    /// <summary>列出夹点。索引即写回时用的 gripIndex。</summary>
    public static List<Grip> Collect(DwgEntity entity)
    {
        var grips = new List<Grip>();
        if (!Supports(entity)) return grips;

        switch (entity.Kind)
        {
            case DwgEntityType.Line:
            case DwgEntityType.Ray:
            case DwgEntityType.XLine:
                grips.Add(new Grip(0, entity.Start));
                grips.Add(new Grip(1, entity.End));
                break;

            case DwgEntityType.LwPolyline:
            case DwgEntityType.Polyline2D:
                if (entity.Points.Count > MaxVertexGrips) break;
                for (int i = 0; i < entity.Points.Count; i++)
                    grips.Add(new Grip(i, entity.Points[i]));
                break;

            case DwgEntityType.Text:
            case DwgEntityType.MText:
            case DwgEntityType.Attrib:
            case DwgEntityType.AttDef:
            case DwgEntityType.Insert:
            case DwgEntityType.Point:
                grips.Add(new Grip(0, entity.Start));
                break;

            case DwgEntityType.Circle:
            case DwgEntityType.Arc:
            case DwgEntityType.Ellipse:
                // 只给圆心：象限/半径夹点改的是半径或长轴，语义与「拖一个点」不同，先不做半吊子
                grips.Add(new Grip(0, entity.Center));
                break;

            case DwgEntityType.Solid:
            case DwgEntityType.Trace:
                for (int i = 0; i < entity.Corners.Count; i++)
                    grips.Add(new Grip(i, entity.Corners[i]));
                break;
        }

        return grips;
    }

    /// <summary>把第 index 个夹点拖到 point。返回 false 表示该索引对这类实体不成立。</summary>
    public static bool TryDrag(DwgEntity entity, int index, Vec2 point)
    {
        switch (entity.Kind)
        {
            case DwgEntityType.Line:
            case DwgEntityType.Ray:
            case DwgEntityType.XLine:
                if (index == 0) { entity.Start = point; return true; }
                if (index == 1) { entity.End = point; return true; }
                return false;

            case DwgEntityType.LwPolyline:
            case DwgEntityType.Polyline2D:
                if (index < 0 || index >= entity.Points.Count) return false;
                entity.Points[index] = point;
                return true;

            case DwgEntityType.Text:
            case DwgEntityType.MText:
            case DwgEntityType.Attrib:
            case DwgEntityType.AttDef:
            case DwgEntityType.Insert:
            case DwgEntityType.Point:
            {
                if (index != 0) return false;
                var delta = new Vec2(point.X - entity.Start.X, point.Y - entity.Start.Y);
                entity.Start = point;
                // justified 文本的插入点与对齐点各管一半定位，只挪一处会整段错位
                if (entity.HorizMode != 0 || entity.VertMode != 0)
                    entity.AlignmentPoint = Shift(entity.AlignmentPoint, delta);
                return true;
            }

            case DwgEntityType.Circle:
            case DwgEntityType.Arc:
            case DwgEntityType.Ellipse:
                if (index != 0) return false;
                entity.Center = point;
                return true;

            case DwgEntityType.Solid:
            case DwgEntityType.Trace:
                if (index < 0 || index >= entity.Corners.Count) return false;
                entity.Corners[index] = point;
                return true;
        }

        return false;
    }

    private static Vec2 Shift(Vec2 p, Vec2 delta) => new(p.X + delta.X, p.Y + delta.Y);
}