// AI生成
using DwgParser.Core.Objects;
using DwgParser.Core.Render;

namespace DwgParser.Cli;

/// <summary>
/// 坐标标注自证：用 <see cref="DimensionOrdinateBuilder"/> 造标注，再交给
/// <see cref="DimensionRenderer"/> 反解，核对「量值 = 图上标的坐标差」与「基准线沿测量轴」。
///
/// 坐标标注的关键口径有两处，这里分别守住：
/// 一是<b>轴向由引线方向决定</b>——引线偏水平就量 Y、偏竖直就量 X，量错轴等于把 X 值写到 Y 的位置；
/// 二是<b>基准点只在另一轴起作用</b>——被测量轴上的分量必须归一化到被标点，否则渲染器把
/// Points[0]→Points[1] 画成斜线，看着就不是坐标标注。
///
/// 只读、不写文件；失败以非零返回码暴露，G10 冒烟据此拦截。
/// </summary>
internal static class DimensionOrdinateCheck
{
    private const double Eps = 1e-6;

    private static int _total;
    private static int _fail;

    public static int Run()
    {
        Console.WriteLine("坐标标注自证：构建器 -> 渲染器 往返核对");
        Console.WriteLine(new string('=', 56));

        CheckMeasureY();
        CheckMeasureX();
        CheckSigned();
        CheckRejects();

        Console.WriteLine();
        Console.WriteLine(_fail == 0 ? "全部通过" : ("失败 " + _fail + " 项"));
        return _fail == 0 ? 0 : 1;
    }

    /// <summary>引线偏水平 → 量 Y 坐标差；基准点 X 被归一化到被标点，基准线因此水平。</summary>
    private static void CheckMeasureY()
    {
        var baseP = new Vec2(0, 0);
        var feat = new Vec2(50, 20);
        var lead = new Vec2(70, 20);
        if (!DimensionOrdinateBuilder.TryBuild(baseP, feat, lead, out var e, out bool measureY, out string reason)
            || e is null)
        {
            Ok(false, "量 Y：构建成功", true, "原因「" + reason + "」");
            return;
        }

        _total++;
        Ok(measureY, "量 Y：轴向判为 Y", measureY);
        Ok(e.DimSubtype == "Ordinate", "量 Y：子类型为 Ordinate", e.DimSubtype == "Ordinate",
            "实际「" + e.DimSubtype + "」");
        Ok(e.Points.Count == 3, "量 Y：装填三点", e.Points.Count == 3, "实际 " + e.Points.Count + " 点");
        Near(e.Measurement, 20, "量 Y：测量值 = 20");
        Near(e.Points[0].X, 50, "量 Y：基准点 X 归一化到被标点");
        Near(e.Points[0].Y, 0, "量 Y：基准点 Y 保留原值");
        Near(e.Points[1].X, 50, "量 Y：被标点 X 原样");
        Near(e.Points[2].Y, 20, "量 Y：引线端点 Y 原样");

        var shape = DimensionRenderer.Plan(e);
        if (!Ok(shape is not null, "量 Y：渲染器反解成功", true)) return;
        Ok(shape!.Text == "20", "量 Y：文字为「20」", shape.Text == "20", "实际「" + shape.Text + "」");
        // 基准线 + 引线
        Ok(shape.Lines.Count == 2, "量 Y：两条线（基准线 + 引线）", shape.Lines.Count == 2,
            "实际 " + shape.Lines.Count + " 条");
        Ok(shape.Lines[0].A == e.Points[0] && shape.Lines[0].B == e.Points[1],
            "量 Y：基准线连基准点到被标点", true);
        Near(shape.Lines[0].A.X, shape.Lines[0].B.X, "量 Y：基准线沿 Y 轴（竖直）");
        Near(shape.TextPos.X, lead.X, "量 Y：文字落在引线端点 X");
        Near(shape.TextPos.Y, lead.Y, "量 Y：文字落在引线端点 Y");
    }

    /// <summary>引线偏竖直 → 量 X 坐标差；基准点 Y 被归一化，基准线因此垂直。</summary>
    private static void CheckMeasureX()
    {
        var baseP = new Vec2(0, 0);
        var feat = new Vec2(30, 40);
        var lead = new Vec2(30, 60);
        if (!DimensionOrdinateBuilder.TryBuild(baseP, feat, lead, out var e, out bool measureY, out string reason)
            || e is null)
        {
            Ok(false, "量 X：构建成功", true, "原因「" + reason + "」");
            return;
        }

        _total++;
        Ok(!measureY, "量 X：轴向判为 X", !measureY);
        Near(e.Measurement, 30, "量 X：测量值 = 30");
        Near(e.Points[0].X, 0, "量 X：基准点 X 保留原值");
        Near(e.Points[0].Y, 40, "量 X：基准点 Y 归一化到被标点");
        Near(e.Points[1].X, 30, "量 X：被标点 X 原样");

        var shape = DimensionRenderer.Plan(e);
        if (!Ok(shape is not null, "量 X：渲染器反解成功", true)) return;
        Ok(shape!.Text == "30", "量 X：文字为「30」", shape.Text == "30", "实际「" + shape.Text + "」");
        Near(shape.Lines[0].A.Y, shape.Lines[0].B.Y, "量 X：基准线沿 X 轴（水平）");
    }

    /// <summary>量值带符号：被标点在基准点反方向时文字带负号，方向不乱。</summary>
    private static void CheckSigned()
    {
        var baseP = new Vec2(0, 50);
        var feat = new Vec2(10, 10);
        var lead = new Vec2(30, 10);   // 引线偏水平 → 量 Y，实测 10 - 50 = -40
        if (!DimensionOrdinateBuilder.TryBuild(baseP, feat, lead, out var e, out _, out string reason)
            || e is null)
        {
            Ok(false, "带符号：构建成功", true, "原因「" + reason + "」");
            return;
        }

        _total++;
        Near(e.Measurement, -40, "带符号：测量值 = -40");
        var shape = DimensionRenderer.Plan(e);
        if (!Ok(shape is not null, "带符号：渲染器反解成功", true)) return;
        Ok(shape!.Text == "-40", "带符号：文字为「-40」", shape.Text == "-40", "实际「" + shape.Text + "」");
    }

    /// <summary>退化输入必须明确拒绝，且不得留下半成品实体。</summary>
    private static void CheckRejects()
    {
        bool b1 = DimensionOrdinateBuilder.TryBuild(new Vec2(double.NaN, 0), new Vec2(10, 10),
            new Vec2(20, 10), out var e1, out _, out string r1);
        Ok(!b1 && e1 is null, "拒绝：坐标非有限值", !b1 && e1 is null);
        Ok(r1.Length > 0, "拒绝：非有限坐标给出中文原因", r1.Length > 0, "实际「" + r1 + "」");

        var feat = new Vec2(10, 10);
        bool b2 = DimensionOrdinateBuilder.TryBuild(new Vec2(0, 0), feat, feat, out var e2, out _, out string r2);
        Ok(!b2 && e2 is null, "拒绝：引线端点与被标点重合", !b2 && e2 is null);
        Ok(r2.Length > 0, "拒绝：无引线方向给出原因", r2.Length > 0, "实际「" + r2 + "」");

        // 量 Y 时两者 Y 相同 → 坐标差为 0
        bool b3 = DimensionOrdinateBuilder.TryBuild(new Vec2(0, 10), feat, new Vec2(30, 10),
            out var e3, out _, out string r3);
        Ok(!b3 && e3 is null, "拒绝：量 Y 但两点 Y 坐标相同", !b3 && e3 is null);
        Ok(r3.Length > 0, "拒绝：Y 坐标差为零给出原因", r3.Length > 0, "实际「" + r3 + "」");

        // 量 X 时两者 X 相同 → 坐标差为 0
        bool b4 = DimensionOrdinateBuilder.TryBuild(new Vec2(10, 0), feat, new Vec2(10, 40),
            out var e4, out _, out string r4);
        Ok(!b4 && e4 is null, "拒绝：量 X 但两点 X 坐标相同", !b4 && e4 is null);
        Ok(r4.Length > 0, "拒绝：X 坐标差为零给出原因", r4.Length > 0, "实际「" + r4 + "」");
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