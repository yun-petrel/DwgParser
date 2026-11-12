// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.Core.Render;

/// <summary>
/// 串标注（DIMBASELINE 基线 / DIMCONTINUE 连续）的字段构建器。
///
/// 两者在 DWG 里都不是「一个子类型」，而是<b>多枚</b> Linear 标注：尺寸界线原点各自独立，
/// 但整串共用同一根轴与同一侧堆叠方向。所以这里产出的是实体列表，单条几何仍走
/// <see cref="DimensionLinearBuilder.TryBuildAxis"/>——口径只有一份，串标注不另立一套。
///
/// 差别只在一处：
/// <list type="bullet">
/// <item>基线：每条都从同一个基准点出发，尺寸线按 <c>step</c> 依次外推（AutoCAD 的 DIMDLI 间距）；</item>
/// <item>连续：链式接续（上一条的终点即下一条的起点），尺寸线保持同一高度。</item>
/// </list>
///
/// 轴向由首段一次性判定后整串沿用。让每段各自判轴会在斜向/等距情形下让尺寸线中途拐弯，
/// 图面立刻不可读——这是串标注最容易出的错，故显式抽成一条入口。
/// </summary>
public static class DimensionBaselineBuilder
{
    private const double Tol = 1e-9;

    /// <summary>
    /// 判定首段轴向，并给出尺寸线相对两点连线的<b>有符号法向偏移</b>
    /// （水平标注取 Y 差、垂直标注取 X 差）：符号决定整串往哪一侧堆叠。
    /// </summary>
    public static bool TryResolveAxis(Vec2 origin1, Vec2 origin2, Vec2 dimLinePoint,
        out bool horizontal, out double normalOffset, out string reason)
    {
        horizontal = true;
        normalOffset = 0;
        reason = "";

        if (!IsFinite(origin1) || !IsFinite(origin2) || !IsFinite(dimLinePoint))
        {
            reason = "取点坐标不是有限值";
            return false;
        }

        double dx = origin2.X - origin1.X;
        double dy = origin2.Y - origin1.Y;
        if (Math.Abs(dx) < Tol && Math.Abs(dy) < Tol)
        {
            reason = "两点重合，没有可标注的距离";
            return false;
        }

        double midX = (origin1.X + origin2.X) / 2;
        double midY = (origin1.Y + origin2.Y) / 2;

        horizontal = Math.Abs(dimLinePoint.Y - midY) >= Math.Abs(dimLinePoint.X - midX);
        if (horizontal && Math.Abs(dx) < Tol) horizontal = false;   // 该轴无间距 → 退到另一轴
        if (!horizontal && Math.Abs(dy) < Tol) horizontal = true;

        normalOffset = horizontal ? dimLinePoint.Y - midY : dimLinePoint.X - midX;
        if (!double.IsFinite(normalOffset))
        {
            reason = "标注线位置无法确定";
            return false;
        }
        return true;
    }

    /// <summary>
    /// 构建串中的一条：<paramref name="normalOffset"/> 是相对 <paramref name="dimLinePoint"/>
    /// 的额外法向偏移（首条传 0，后续按间距累加）。
    /// </summary>
    public static bool TryBuildOne(Vec2 origin1, Vec2 origin2, Vec2 dimLinePoint, bool horizontal,
        double normalOffset, out DwgEntity? entity, out string reason)
    {
        entity = null;
        reason = "";

        if (!double.IsFinite(normalOffset))
        {
            reason = "堆叠偏移不是有限值";
            return false;
        }

        double midX = (origin1.X + origin2.X) / 2;
        double midY = (origin1.Y + origin2.Y) / 2;
        var shifted = horizontal
            ? new Vec2(midX, dimLinePoint.Y + normalOffset)
            : new Vec2(dimLinePoint.X + normalOffset, midY);

        return DimensionLinearBuilder.TryBuildAxis(origin1, origin2, shifted, horizontal,
            out entity, out reason);
    }

    /// <summary>
    /// 构建一整串。<paramref name="baseline"/> 为 true 时产基线标注（共用基准点 + 依次外推），
    /// 否则产连续标注（链式接续 + 同高尺寸线）。任一段失败则整体失败、不留半成品。
    /// </summary>
    public static bool TryBuildSeries(Vec2 basePoint, IReadOnlyList<Vec2> targets, Vec2 dimLinePoint,
        double step, bool baseline, out List<DwgEntity> entities, out string reason)
    {
        entities = new List<DwgEntity>();
        reason = "";

        if (targets.Count == 0)
        {
            reason = "没有可标注的目标点";
            return false;
        }

        if (baseline && (!double.IsFinite(step) || step <= Tol))
        {
            reason = "基线堆叠间距必须为正值";
            return false;
        }

        if (!TryResolveAxis(basePoint, targets[0], dimLinePoint,
                out bool horizontal, out double offset0, out reason))
        {
            return false;
        }

        if (!TryBuildOne(basePoint, targets[0], dimLinePoint, horizontal, 0, out var first, out reason)
            || first is null)
        {
            return false;
        }
        entities.Add(first);

        // 堆叠往哪一侧：由首条尺寸线相对连线的符号决定，整串沿用，不随各段几何重新判定
        double dir = offset0 >= 0 ? 1 : -1;

        for (int i = 1; i < targets.Count; i++)
        {
            Vec2 o1 = baseline ? basePoint : targets[i - 1];
            Vec2 o2 = targets[i];
            double extra = baseline ? dir * step * i : 0;

            if (!TryBuildOne(o1, o2, dimLinePoint, horizontal, extra, out var dim, out string r)
                || dim is null)
            {
                entities.Clear();
                reason = "第 " + (i + 1) + " 段：" + r;
                return false;
            }
            entities.Add(dim);
        }

        return true;
    }

    private static bool IsFinite(Vec2 p) => double.IsFinite(p.X) && double.IsFinite(p.Y);
}