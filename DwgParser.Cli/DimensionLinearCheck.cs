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
        Console.WriteLine("标注自证：构建器 -> 渲染器 往返核对（线性 + 对齐）");
        Console.WriteLine(new string('=', 56));

        CheckHorizontal();
        CheckVertical();
        CheckAxisFallback();
        CheckAligned();
        CheckAlignedRejects();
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

    /// <summary>
    /// 对齐标注：标注线必须平行两点连线，测量值是两点真实距离（斜向也如实量），
    /// 且标注线落在取点决定的垂直偏移处——三者任何一条写歪，图上文字与实际间距就会对不上。
    /// </summary>
    private static void CheckAligned()
    {
        // 3-4-5 斜向：真实距离 50；按坐标轴量只会得到 30 或 40，正好能区分 Linear 与 Aligned
        var o1 = new Vec2(0, 0);
        var o2 = new Vec2(30, 40);
        var dir = new Vec2(0.6, 0.8);
        var perp = new Vec2(-0.8, 0.6);
        var at = new Vec2(15 + perp.X * 10, 20 + perp.Y * 10);   // 两点中点外侧 10

        if (!DimensionLinearBuilder.TryBuildAligned(o1, o2, at, out var e, out string reason) || e is null)
        {
            Ok(false, "斜向对齐：构建成功", true, "原因「" + reason + "」");
            return;
        }
        Ok(e.DimSubtype == "Aligned", "斜向对齐：实体子类型为 Aligned", true,
            "实际「" + e.DimSubtype + "」");
        Near(e.Measurement, 50, "斜向对齐：测量值 = 真实距离（非轴向间距）");
        Ok(e.Points.Count == 3, "斜向对齐：装填三点（两原点 + 标注线定义点）", true,
            "实际 " + e.Points.Count + " 点");

        var shape = DimensionRenderer.Plan(e);
        if (!Ok(shape is not null, "斜向对齐：渲染器反解成功", true)) return;

        Ok(shape!.Text == "50", "斜向对齐：文字为「50」", shape.Text == "50",
            "实际「" + shape.Text + "」");
        var line = shape.Lines[^1];
        Near(Dist(line.A, line.B), 50, "斜向对齐：标注线长度 = 真实距离");
        double ux = line.B.X - line.A.X, uy = line.B.Y - line.A.Y;
        double scale = Math.Max(1.0, Math.Abs(ux) + Math.Abs(uy));
        double cross = ux * dir.Y - uy * dir.X;
        Ok(Math.Abs(cross) <= 1e-6 * scale, "斜向对齐：标注线平行两点连线", true,
            "叉积 " + cross.ToString("0.######", System.Globalization.CultureInfo.InvariantCulture));
        var lm = new Vec2((line.A.X + line.B.X) / 2, (line.A.Y + line.B.Y) / 2);
        Near(lm.X, at.X, "斜向对齐：标注线落在取点横向偏移处");
        Near(lm.Y, at.Y, "斜向对齐：标注线落在取点纵向偏移处");

        // 水平对齐
        if (!DimensionLinearBuilder.TryBuildAligned(new Vec2(0, 0), new Vec2(10, 0),
                new Vec2(5, -4), out var eh, out string rh) || eh is null)
        {
            Ok(false, "水平对齐：构建成功", true, "原因「" + rh + "」");
            return;
        }
        Near(eh.Measurement, 10, "水平对齐：测量值 = 两点距离");
        var sh = DimensionRenderer.Plan(eh);
        if (!Ok(sh is not null && sh.Text == "10", "水平对齐：渲染文字为「10」", true,
                "实际「" + (sh?.Text ?? "null") + "」")) return;
        var lh = sh!.Lines[^1];
        Near(lh.A.Y, -4, "水平对齐：标注线落在取点高度");
        Near(lh.B.Y, -4, "水平对齐：标注线水平");

        // 垂直对齐
        if (!DimensionLinearBuilder.TryBuildAligned(new Vec2(0, 0), new Vec2(0, 8),
                new Vec2(6, 4), out var ev, out string rv) || ev is null)
        {
            Ok(false, "垂直对齐：构建成功", true, "原因「" + rv + "」");
            return;
        }
        Near(ev.Measurement, 8, "垂直对齐：测量值 = 两点距离");
        var sv = DimensionRenderer.Plan(ev);
        if (!Ok(sv is not null && sv.Text == "8", "垂直对齐：渲染文字为「8」", true,
                "实际「" + (sv?.Text ?? "null") + "」")) return;
        var lv = sv!.Lines[^1];
        Near(lv.A.X, 6, "垂直对齐：标注线落在取点横坐标");
        Near(lv.B.X, 6, "垂直对齐：标注线竖直");
    }

    /// <summary>对齐标注的拒收：退化输入不得留下半成品。</summary>
    private static void CheckAlignedRejects()
    {
        var same = new Vec2(3, 4);
        bool built = DimensionLinearBuilder.TryBuildAligned(same, same, new Vec2(8, 8),
            out var e, out string reason);
        Ok(!built && e is null, "对齐拒绝：两点重合不建实体", !built && e is null);
        Ok(reason.Length > 0, "对齐拒绝：给出中文原因", reason.Length > 0, "实际「" + reason + "」");

        bool built2 = DimensionLinearBuilder.TryBuildAligned(new Vec2(double.PositiveInfinity, 0),
            new Vec2(1, 1), new Vec2(0, 0), out var e2, out string reason2);
        Ok(!built2 && e2 is null, "对齐拒绝：坐标非有限值不建实体", !built2 && e2 is null);
        Ok(reason2.Length > 0, "对齐拒绝：非有限值也给出原因", reason2.Length > 0, "实际「" + reason2 + "」");
    }

    private static double Dist(Vec2 a, Vec2 b)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        return Math.Sqrt(dx * dx + dy * dy);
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