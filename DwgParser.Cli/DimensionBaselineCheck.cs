// AI生成
using DwgParser.Core.Objects;
using DwgParser.Core.Render;

namespace DwgParser.Cli;

/// <summary>
/// 基线 / 连续标注自证：用 <see cref="DimensionBaselineBuilder"/> 造整串，逐条核对
/// 原点归属、量值、尺寸线与堆叠间距。
///
/// 串标注的风险不在单条几何，而在「串」的语义：
/// <list type="bullet">
/// <item>基线 —— 每条都必须从同一个基准点起，尺寸线按间距依次外推，间距不能反过来（越标越近）；</item>
/// <item>连续 —— 上一条的终点必须是下一条的起点，尺寸线保持同一高度；</item>
/// <item>两者共用同一根轴：若让每段各自判轴，第二段在另一轴上间距更大时尺寸线会中途拐弯。</item>
/// </list>
/// 这三条都能「正常出图」而不报错，但量与图标的不是同一件事，所以必须逐条断言。
///
/// 只读、不写文件；失败以非零返回码暴露，G10 冒烟据此拦截。
/// </summary>
internal static class DimensionBaselineCheck
{
    private const double Eps = 1e-6;

    private static int _total;
    private static int _fail;

    public static int Run()
    {
        Console.WriteLine("基线/连续标注自证：构建器 -> 字段 核对");
        Console.WriteLine(new string('=', 56));

        CheckBaseline();
        CheckContinue();
        CheckSharedAxis();
        CheckRejects();

        Console.WriteLine();
        Console.WriteLine(_fail == 0 ? "全部通过" : ("失败 " + _fail + " 项"));
        return _fail == 0 ? 0 : 1;
    }

    /// <summary>基线：三条都从基准点起，量值递增，尺寸线按 step 依次外推（方向一致）。</summary>
    private static void CheckBaseline()
    {
        var targets = new List<Vec2> { new Vec2(10, 0), new Vec2(20, 0), new Vec2(35, 0) };
        if (!BuildSeries(new Vec2(0, 0), targets, new Vec2(0, -6), 6, true,
                "基线串：构建成功", out var list)) return;

        Ok(list.Count == 3, "基线串：三条标注", list.Count == 3, "实际 " + list.Count + " 条");
        if (list.Count != 3) return;

        Near(list[0].Measurement, 10, "基线串：第 1 条量 10");
        Near(list[1].Measurement, 20, "基线串：第 2 条量 20");
        Near(list[2].Measurement, 35, "基线串：第 3 条量 35");

        for (int i = 0; i < list.Count; i++)
        {
            Ok(list[i].DimSubtype == "Linear", "基线串：第 " + (i + 1) + " 条为 Linear", true,
                "实际「" + list[i].DimSubtype + "」");
            Near(list[i].Points[0].X, 0, "基线串：第 " + (i + 1) + " 条起点 = 基准点 X");
            Near(list[i].Points[0].Y, 0, "基线串：第 " + (i + 1) + " 条起点 = 基准点 Y");
        }

        // 尺寸线定义点：-6、-12、-18，逐条向外推，方向不翻转
        Near(list[0].Points[2].Y, -6, "基线串：第 1 条尺寸线 Y = -6");
        Near(list[1].Points[2].Y, -12, "基线串：第 2 条尺寸线 Y = -12（外推 1 个间距）");
        Near(list[2].Points[2].Y, -18, "基线串：第 3 条尺寸线 Y = -18（外推 2 个间距）");
    }

    /// <summary>连续：链式接续，尺寸线同高。</summary>
    private static void CheckContinue()
    {
        var targets = new List<Vec2> { new Vec2(10, 0), new Vec2(25, 0), new Vec2(40, 0) };
        if (!BuildSeries(new Vec2(0, 0), targets, new Vec2(0, -5), 0, false,
                "连续串：构建成功", out var list)) return;

        Ok(list.Count == 3, "连续串：三条标注", list.Count == 3, "实际 " + list.Count + " 条");
        if (list.Count != 3) return;

        Near(list[0].Measurement, 10, "连续串：第 1 条量 10");
        Near(list[1].Measurement, 15, "连续串：第 2 条量 15（接续上一段）");
        Near(list[2].Measurement, 15, "连续串：第 3 条量 15");

        Near(list[0].Points[0].X, 0, "连续串：第 1 条起点 X");
        Near(list[1].Points[0].X, 10, "连续串：第 2 条起点 = 上一条终点");
        Near(list[2].Points[0].X, 25, "连续串：第 3 条起点 = 上一条终点");

        Near(list[0].Points[2].Y, -5, "连续串：第 1 条尺寸线 Y = -5");
        Near(list[1].Points[2].Y, -5, "连续串：第 2 条尺寸线同高");
        Near(list[2].Points[2].Y, -5, "连续串：第 3 条尺寸线同高");
    }

    /// <summary>
    /// 共用轴向：第二段在 Y 轴上的间距（6）远大于 X 轴（1），若各自判轴会拐成垂直标注。
    /// 整串必须沿用首段的水平轴——这是串标注最容易出的错。
    /// </summary>
    private static void CheckSharedAxis()
    {
        var targets = new List<Vec2> { new Vec2(10, 3), new Vec2(11, 9) };
        if (!BuildSeries(new Vec2(0, 0), targets, new Vec2(0, -10), 6, true,
                "共用轴向：构建成功", out var list)) return;

        Ok(list.Count == 2, "共用轴向：两条标注", list.Count == 2, "实际 " + list.Count + " 条");
        if (list.Count != 2) return;

        Near(list[0].Measurement, 10, "共用轴向：第 1 条按 X 量 10");
        Near(list[1].Measurement, 11, "共用轴向：第 2 条仍按 X 量 11（不拐成 Y 轴 6）");
        Near(list[1].Points[2].X, 5.5, "共用轴向：第 2 条尺寸线定义点取 X 中点，证明仍是水平标注");
    }

    /// <summary>退化输入必须明确拒绝，且整串不残留半成品。</summary>
    private static void CheckRejects()
    {
        bool b1 = DimensionBaselineBuilder.TryBuildSeries(new Vec2(0, 0), new List<Vec2>(),
            new Vec2(0, -5), 5, true, out var e1, out string r1);
        Ok(!b1 && e1.Count == 0, "拒绝：空目标集", !b1 && e1.Count == 0);
        Ok(r1.Length > 0, "拒绝：空目标集给出中文原因", r1.Length > 0, "实际「" + r1 + "」");

        bool b2 = DimensionBaselineBuilder.TryBuildSeries(new Vec2(0, 0),
            new List<Vec2> { new Vec2(10, 0), new Vec2(20, 0) }, new Vec2(0, -5), 0, true,
            out var e2, out string r2);
        Ok(!b2 && e2.Count == 0, "拒绝：基线间距为零", !b2 && e2.Count == 0);
        Ok(r2.Length > 0, "拒绝：零间距给出原因", r2.Length > 0, "实际「" + r2 + "」");

        // 连续串第二段在水平轴上没有间距：整串失败，第一条也不留
        bool b3 = DimensionBaselineBuilder.TryBuildSeries(new Vec2(0, 0),
            new List<Vec2> { new Vec2(10, 0), new Vec2(10, 5) }, new Vec2(0, -5), 0, false,
            out var e3, out string r3);
        Ok(!b3 && e3.Count == 0, "拒绝：段在标注轴上无间距（不留半成品）", !b3 && e3.Count == 0);
        Ok(r3.Contains("第 2 段"), "拒绝：指出失败的是第几段", r3.Contains("第 2 段"), "实际「" + r3 + "」");

        bool b4 = DimensionBaselineBuilder.TryBuildSeries(new Vec2(0, 0),
            new List<Vec2> { new Vec2(0, 0) }, new Vec2(0, -5), 5, true, out var e4, out string r4);
        Ok(!b4 && e4.Count == 0, "拒绝：首段两点重合", !b4 && e4.Count == 0);
        Ok(r4.Length > 0, "拒绝：重合给出原因", r4.Length > 0, "实际「" + r4 + "」");
    }

    private static bool BuildSeries(Vec2 basePoint, List<Vec2> targets, Vec2 dimLinePoint,
        double step, bool baseline, string label, out List<DwgEntity> list)
    {
        list = new List<DwgEntity>();
        if (!DimensionBaselineBuilder.TryBuildSeries(basePoint, targets, dimLinePoint, step, baseline,
                out var built, out string reason) || built.Count == 0)
        {
            Ok(false, label, true, "原因「" + reason + "」");
            return false;
        }
        _total++;
        list = built;
        return true;
    }

    private static void Near(double actual, double expected, string label)
        => Ok(Math.Abs(actual - expected) <= Eps, label, true,
            "实际 " + actual.ToString("0.######", System.Globalization.CultureInfo.InvariantCulture));

    private static bool Ok(bool pass, string label, bool _, string detail = "")
    {
        _total++;
        if (pass) return true;
        _fail++;
        Console.WriteLine("  FAIL  " + label + (detail.Length > 0 ? "  -> " + detail : ""));
        return false;
    }
}