// AI生成
using System;
using System.Collections.Generic;
using DwgParser.Core.Objects;

namespace DwgParser.Core.Format;

public static partial class DwgEditor
{
    /// <summary>
    /// 偏移复制（AutoCAD OFFSET 的「通过点」形态）：源保留不动，追加一枚「过给定点、与原对象等距平行」的
    /// 新帧。口径与前端 <c>EntityOffset.Offset</c> 逐条对齐：
    /// 直线取「(T−起点) × 方向 / 长度」作有符号距离（符号即决定偏到哪一侧），新端点 = 原点 + 符号·左法向；
    /// 圆/弧取「点到圆心距离 r」作新半径（同心偏移不改扫角，故起止角原样带走）。
    /// 多段线的段表求交斜接（线×圆、圆×圆两种组合）写回侧未实装 —— 直接拒，不给近似解。
    /// </summary>
    private static string? RegisterOffsetEntity(IDwgFile file, DwgVersion target,
        DwgObjectReader.WalkResult walk, OffsetEntityOp op,
        Dictionary<ulong, ShapeExpect> expectedShape,
        Dictionary<ulong, Affine> xform, HashSet<ulong> paramEdited)
    {
        const string noHandle =
            "射程外：R2000 宿主块头链首那枚引用装不下新句柄（同宽改写落空，不交出一枚无人认领的帧）。";

        if (!double.IsFinite(op.Tx) || !double.IsFinite(op.Ty))
            return "射程外：通过点须为有限值。";
        if (target == DwgVersion.AC1015 && file.Version != DwgVersion.AC1015)
            return "射程外：AC1015 目标的合成帧只在「源同为 AC1015」的链首支上实证过（异档源未验）。";
        var e = walk.Entities.Find(x => x.Handle == op.Handle && !x.IsErased);
        if (e is null) return $"射程外：h={op.Handle:X} 不是本图里的存活实体。";
        var rec = walk.Records.Find(x => x.Handle == op.Handle);
        if (rec is null)
            return $"射程外：h={op.Handle:X} 在对象流里没有对应记录（无层与颜色可照抄，写侧也无搬运面）。";
        if (Math.Abs(e.ExtrusionZ - 1.0) > 1e-9)
            return "射程外：该枚的拉伸方向 Z 非 1（OCS 非默认），新帧只按世界系口径写，会改朝向。";
        if (xform.ContainsKey(op.Handle))
            return "射程外：同一句柄在本单内先有几何变换算子，偏移应基于变换前还是变换后的几何未实证，不落盘。";
        if (paramEdited.Contains(op.Handle))
            return "射程外：同一句柄在本单内先有改参算子，偏移与改参的作用次序未实证，不落盘。";

        switch (e.Kind)
        {
            case DwgEntityType.Line:
            {
                double dx = e.End.X - e.Start.X, dy = e.End.Y - e.Start.Y;
                double len = Math.Sqrt(dx * dx + dy * dy);
                if (!double.IsFinite(len) || len < 1e-12)
                    return "射程外：源直线长度退化，偏移无意义。";
                double nx = -dy / len, ny = dx / len;
                // 有符号距离 = 通过点在左法向 n 上的投影；沿 n 平移该量，新直线才真的过给定点。
                // （前端口径按叉积/长度取符号，与左法向定义差一个负号 —— 会把副本放到点的另一侧，
                //   这里以「新枚必须过通过点」为客观语义，不照抄那个符号约定。）
                double signed = (op.Tx - e.Start.X) * nx + (op.Ty - e.Start.Y) * ny;
                if (!double.IsFinite(signed) || Math.Abs(signed) < 1e-9)
                    return "射程外：通过点落在源直线上（偏移量为 0），不落盘。";
                double ox = signed * nx, oy = signed * ny;
                double sx = e.Start.X + ox, sy = e.Start.Y + oy;
                double ex = e.End.X + ox, ey = e.End.Y + oy;
                ulong lh = SyntheticDrawingBuilder.AppendLine(walk, sx, sy, e.StartZ, ex, ey, e.EndZ,
                    target, rec.LayerHandle, rec.ColorIndex);
                if (lh == 0) return noHandle;
                expectedShape[lh] = new ShapeExpect(DwgEntityType.Line, sx, sy, ex, ey);
                return null;
            }
            case DwgEntityType.Circle:
            case DwgEntityType.Arc:
            {
                double vx = op.Tx - e.Center.X, vy = op.Ty - e.Center.Y;
                double r = Math.Sqrt(vx * vx + vy * vy);
                if (!double.IsFinite(r) || r < 1e-9)
                    return "射程外：通过点落在圆心上，无从定新半径。";
                if (Math.Abs(r - e.Radius) < 1e-9)
                    return "射程外：通过点就在源圆弧上（偏移量为 0），不落盘。";
                ulong ah;
                if (e.Kind == DwgEntityType.Circle)
                {
                    ah = SyntheticDrawingBuilder.AppendCircle(walk, e.Center.X, e.Center.Y,
                        e.Elevation, r, e.Thickness, target, rec.LayerHandle, rec.ColorIndex);
                }
                else
                {
                    ah = SyntheticDrawingBuilder.AppendArc(walk, e.Center.X, e.Center.Y, e.Elevation,
                        r, e.StartAngle, e.EndAngle, e.Thickness, target,
                        rec.LayerHandle, rec.ColorIndex);
                }
                if (ah == 0) return noHandle;
                expectedShape[ah] = new ShapeExpect(e.Kind, e.Center.X, e.Center.Y, r);
                return null;
            }
            default:
                return e.Kind == DwgEntityType.LwPolyline
                    ? "射程外：多段线偏移要段表求交斜接（线×圆/圆×圆），写回侧本轮未实装，不落盘。"
                    : $"射程外：偏移本轮只实证 Line/Circle/Arc（该枚是 {e.Kind}）。";
        }
    }
}