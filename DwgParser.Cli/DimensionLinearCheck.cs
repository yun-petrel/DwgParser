// AI生成
using DwgParser.Core.Objects;
using DwgParser.Core.Render;

namespace DwgParser.Cli;

/// <summary>
/// 线性标注自证：用 <see cref="DimensionLinearBuilder"/> 造标注，再交给
/// <see cref="DimensionRenderer"/> 反解，逐条核对几何是否闭合。
///
/// 为什么要往返核对：标注的"测量值"与"标注线方向"是互相约束的（渲染器按
/// Measurement/span 反解方向），任何一边写歪都会让图上文字与实际间距对不上，
/// 而这类错误不会让任何现有基线变化——只能靠这条自证拦住。
///
/// 只读、不写文件；失败以非零返回码暴露，G10 冒烟据此拦截。
/// </summary>
internal static class DimensionLinearCheck
{
    private const double Eps = 1e-6;

    private static int _total;
    private static int _fail;

    public static int Run()
    {
        Console.WriteLine("线性标注自证：构建器 -> 渲染器 往返核对");
        Console.WriteLine(new string('=', 56));

        CheckHorizontal();
        CheckVertical();
        CheckAxisFallback();
        CheckRejects();

        Console.WriteLine();
        Console.WriteLine(_fail == 0 ? "全部通过" : ("失败 " + _fail + " 项"));
        return _fail == 0 ? 0 : 1;
    }

    /// <summary>拖到下方：量 X 轴间距，标注线水平，文字默认落在标注线之上。</summary>
    private static void CheckHorizontal()
    {
        var o1 = new Vec2(0, 0);
        var o2 = new Vec2(10, 3);
        var at = new Vec2(5, -5);

        if (!TryBuild(o1, o2, at, true, "水平标注", out var e, out double meas)) return;
        Near(meas, 10, "水平标注：测量值 = 两点 X 间距");
        Near(e.Measurement, 10, "水平标注：实体 Measurement 与构建结果一致");

        var shape = DimensionRenderer.Plan(e);
        if (!Ok(shape is not null, "水平标注：渲染器反解成功" +
                (shape is null ? "（" + Describe(DimensionRenderer.LastError) + "）" : ""), true))
            return;

        Ok(shape!.Text == "10", "水平标注：文字为「10」", shape.Text == "10", "实际「" + shape.Text + "」");
        Ok(shape.Lines.Count == 3, "水平标注：两条延伸线 + 一条标注线", shape.Lines.Count == 3,
            "实际 " + shape.Lines.Count + " 条");
        Ok(shape.Arrows.Count == 2, "水平标注：两枚箭头", shape.Arrows.Count == 2,
            "实际 " + shape.Arrows.Count + " 枚");

        var line = shape.Lines[^1];
        Near(line.A.Y, -5, "水平标注：标注线落在取点高度");
        Near(line.B.Y, -5, "水平标注：标注线两端等高（水平）");
        Near(Math.Abs(line.B.X - line.A.X), 10, "水平标注：标注线长度 = 测量值");
        Near(shape.TextPos.X, 5, "水平标注：文字横向居中");
        Near(shape.TextPos.Y, -3.5, "水平标注：文字默认抬高 1.5 个图形单位");
        Near(shape.TextRotation, 0, "水平标注：文字可读方向为 0");
    }

    /// <summary>拖到右侧：量 Y 轴间距，标注线竖直。</summary>
    private static void CheckVertical()
    {
        var o1 = new Vec2(0, 0);
        var o2 = new Vec2(20, 80);
        var at = new Vec2(90, 40);

        if (!TryBuild(o1, o2, at, false, "垂直标注", out var e, out double meas)) return;
        Near(meas, 80, "垂直标注：测量值 = 两点 Y 间距");

        var shape = DimensionRenderer.Plan(e);
        if (!Ok(shape is not null, "垂直标注：渲染器反解成功", true)) return;

        Ok(shape!.Text == "80", "垂直标注：文字为「80」", shape.Text == "80", "实际「" + shape.Text + "」");
        var line = shape.Lines[^1];
        Near(line.A.X, 90, "垂直标注：标注线落在取点横坐标");
        Near(line.B.X, 90, "垂直标注：标注线两端同 X（竖直）");
        Near(Math.Abs(line.B.Y - line.A.Y), 80, "垂直标注：标注线长度 = 测量值");
    }

    /// <summary>两点同 X 却拖成水平方向：该轴无间距，必须自动退到 Y 轴而不是产出 0 长度标注。</summary>
    private static void CheckAxisFallback()
    {
        var o1 = new Vec2(5, 0);
        var o2 = new Vec2(5, 40);
        var at = new Vec2(5, 30);   // 偏离中点 (5,20) 只在 Y 上，表面上像水平标注

        if (!DimensionLinearBuilder.TryBuild(o1, o2, at, out var e, out bool horizontal, out string reason)
            || e is null)
        {
            Ok(false, "退化回退：应构建成功", true, reason);
            return;
        }
        _total++;
        Ok(!horizontal, "退化回退：X 轴无间距 → 退到 Y 轴（垂直标注）", !horizontal);
        Near(e.Measurement, 40, "退化回退：测量值 = Y 间距");

        var shape = DimensionRenderer.Plan(e);
        Ok(shape is not null && shape.Text == "40", "退化回退：渲染器仍能出图且文字为「40」",
            shape?.Text == "40", "实际「" + (shape?.Text ?? "null") + "」");
    }

    /// <summary>无法标注的输入必须明确拒绝，且不得留下半成品实体。</summary>
    private static void CheckRejects()
    {
        var same = new Vec2(3, 4);
        bool built = DimensionLinearBuilder.TryBuild(same, same, new Vec2(8, 8),
            out var e, out _, out string reason);
        Ok(!built && e is null, "拒绝：两点重合不建实体", !built && e is null);
        Ok(reason.Length > 0, "拒绝：给出中文原因", reason.Length > 0, "实际「" + reason + "」");

        var bad = new Vec2(double.NaN, 0);
        bool built2 = DimensionLinearBuilder.TryBuild(bad, new Vec2(1, 1), new Vec2(0, 0),
            out var e2, out _, out string reason2);
        Ok(!built2 && e2 is null, "拒绝：坐标非有限值不建实体", !built2 && e2 is null);
        Ok(reason2.Length > 0, "拒绝：非有限值也给出原因", reason2.Length > 0, "实际「" + reason2 + "」");
    }

    private static bool TryBuild(Vec2 o1, Vec2 o2, Vec2 at, bool expectHorizontal, string label,
        out DwgEntity e, out double measurement)
    {
        e = null!;
        measurement = 0;
        if (!DimensionLinearBuilder.TryBuild(o1, o2, at, out var built, out bool horizontal, out string reason)
            || built is null)
        {
            Ok(false, label + "：构建成功", true, "原因「" + reason + "」");
            return false;
        }
        e = built;
        measurement = built.Measurement;
        _total++;
        Ok(horizontal == expectHorizontal, label + "：轴向判定",
            horizontal == expectHorizontal, expectHorizontal ? "应为水平" : "应为垂直");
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

    private static string Describe(Exception? ex) => ex is null ? "无异常" : ex.Message;
}