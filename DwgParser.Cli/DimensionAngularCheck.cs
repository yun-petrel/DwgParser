// AI生成
using DwgParser.Core.Objects;
using DwgParser.Core.Render;

namespace DwgParser.Cli;

/// <summary>
/// 角度标注自证：用 <see cref="DimensionAngularBuilder"/> 造标注，再交给
/// <see cref="DimensionRenderer"/> 反解，核对「量值 = 图上标的角」。
///
/// 角度标注最容易出错的不是几何，而是<b>选哪一侧的角</b>：同样两条边，标注弧拖在角内是 90°、
/// 拖到角外就是 270°。选角规则由 <see cref="DimensionRenderer.AngularSpan"/> 一处决定，
/// 构建器与渲染器共用，所以这里既要验证「内角/外角各取各的」，也要验证跨 0° 边界时
/// 那段环绕区间不会被拼成 405° 这种非法跨度（那会让整枚标注静默不渲染）。
///
/// 只读、不写文件；失败以非零返回码暴露，G10 冒烟据此拦截。
/// </summary>
internal static class DimensionAngularCheck
{
    private const double Eps = 1e-6;
    private static readonly double Deg = Math.PI / 180.0;

    private static int _total;
    private static int _fail;

    public static int Run()
    {
        Console.WriteLine("角度标注自证：构建器 -> 渲染器 往返核对");
        Console.WriteLine(new string('=', 56));

        CheckRightAngle();
        CheckReflexOuter();
        CheckCrossZeroOuter();
        CheckTwoLine();
        CheckTwoLineRejects();
        CheckRejects();

        Console.WriteLine();
        Console.WriteLine(_fail == 0 ? "全部通过" : ("失败 " + _fail + " 项"));
        return _fail == 0 ? 0 : 1;
    }

    /// <summary>直角：两条边张开 90°，标注弧点在角内 → 量值 π/2、文字 90°。</summary>
    private static void CheckRightAngle()
    {
        var vertex = new Vec2(0, 0);
        var p1 = new Vec2(10, 0);
        var p2 = new Vec2(0, 10);
        var arc = new Vec2(5, 5);
        var e = Build(vertex, p1, p2, arc, "直角：构建成功");
        if (e is null) return;

        Ok(e.DimSubtype == "Ang3pt", "直角：子类型为 Ang3pt", true, "实际「" + e.DimSubtype + "」");
        Near(e.Measurement, 90 * Deg, "直角：测量值 = π/2（弧度口径）");
        Ok(e.Points.Count == 4, "直角：装填四点", true, "实际 " + e.Points.Count + " 点");
        Near(e.Points[0].X, 5, "直角：Points[0] = 标注弧点 X");
        Near(e.Points[0].Y, 5, "直角：Points[0] = 标注弧点 Y");
        Near(e.Points[3].X, 0, "直角：Points[3] = 顶点 X");
        Near(e.Points[3].Y, 0, "直角：Points[3] = 顶点 Y");

        var shape = DimensionRenderer.Plan(e);
        if (!Ok(shape is not null, "直角：渲染器反解成功", true)) return;
        Ok(shape!.Text == "90°", "直角：文字为「90°」", shape.Text == "90°", "实际「" + shape.Text + "」");
        Ok(shape.Arrows.Count == 2, "直角：两枚箭头", true, "实际 " + shape.Arrows.Count + " 枚");
        // 48 段尺寸弧 + 两条延伸线
        Ok(shape.Lines.Count == 50, "直角：48 段弧 + 2 条延伸线", shape.Lines.Count == 50,
            "实际 " + shape.Lines.Count + " 条");
        Near(Dist(shape.TextPos, vertex), Math.Sqrt(50), "直角：文字落在尺寸弧上（半径 = |弧点-顶点|）");
    }

    /// <summary>外角：同一组边，标注弧点拖到角外 → 量值 270°，与内角互不干扰。</summary>
    private static void CheckReflexOuter()
    {
        var vertex = new Vec2(0, 0);
        var p1 = new Vec2(10, 0);
        var p2 = new Vec2(0, 10);
        var e = Build(vertex, p1, p2, new Vec2(-5, 5), "外角：构建成功");
        if (e is null) return;

        Near(e.Measurement, 270 * Deg, "外角：测量值 = 3π/2");

        var shape = DimensionRenderer.Plan(e);
        if (!Ok(shape is not null, "外角：渲染器反解成功", true)) return;
        Ok(shape!.Text == "270°", "外角：文字为「270°」", shape.Text == "270°", "实际「" + shape.Text + "」");
    }

    /// <summary>
    /// 跨 0° 边界的外角：两条边在 -90° 与 0°，标注弧点落在第三象限。
    /// 这里专门守住「内角/外角二选一」的区间归属——绕 0 点那段曾被算成超过 360° 的跨度。
    /// </summary>
    private static void CheckCrossZeroOuter()
    {
        var vertex = new Vec2(100, 100);
        var p1 = new Vec2(110, 100);   // 0°
        var p2 = new Vec2(100, 90);    // -90°
        var e = Build(vertex, p1, p2, new Vec2(95, 95), "跨零度外角：构建成功");
        if (e is null) return;

        Near(e.Measurement, 270 * Deg, "跨零度外角：测量值 = 3π/2");
        Ok(e.Measurement < 2 * Math.PI, "跨零度外角：跨度不超过整圈", e.Measurement < 2 * Math.PI,
            "实际 " + (e.Measurement / Deg).ToString("0.###", System.Globalization.CultureInfo.InvariantCulture) + "°");

        var shape = DimensionRenderer.Plan(e);
        if (!Ok(shape is not null, "跨零度外角：渲染器反解成功", true)) return;
        Ok(shape!.Text == "270°", "跨零度外角：文字为「270°」", shape.Text == "270°", "实际「" + shape.Text + "」");
    }

    /// <summary>退化输入必须明确拒绝，且不得留下半成品实体。</summary>
    private static void CheckRejects()
    {
        var v = new Vec2(0, 0);

        bool b1 = DimensionAngularBuilder.TryBuild(v, v, new Vec2(0, 10), new Vec2(5, 5),
            out var e1, out string r1);
        Ok(!b1 && e1 is null, "拒绝：边的端点与顶点重合", !b1 && e1 is null);
        Ok(r1.Length > 0, "拒绝：零边长给出中文原因", r1.Length > 0, "实际「" + r1 + "」");

        bool b2 = DimensionAngularBuilder.TryBuild(v, new Vec2(10, 0), new Vec2(0, 10), v,
            out var e2, out string r2);
        Ok(!b2 && e2 is null, "拒绝：标注弧点与顶点重合", !b2 && e2 is null);
        Ok(r2.Length > 0, "拒绝：零半径给出原因", r2.Length > 0, "实际「" + r2 + "」");

        // 两边同向共线：没有可标注的角（跨度 0 或整圈）
        bool b3 = DimensionAngularBuilder.TryBuild(v, new Vec2(5, 0), new Vec2(9, 0), new Vec2(0, 5),
            out var e3, out string r3);
        Ok(!b3 && e3 is null, "拒绝：两边同向共线", !b3 && e3 is null);
        Ok(r3.Length > 0, "拒绝：共线给出原因", r3.Length > 0, "实际「" + r3 + "」");

        bool b4 = DimensionAngularBuilder.TryBuild(new Vec2(double.NaN, 0), new Vec2(10, 0),
            new Vec2(0, 10), new Vec2(5, 5), out var e4, out string r4);
        Ok(!b4 && e4 is null, "拒绝：坐标非有限值", !b4 && e4 is null);
        Ok(r4.Length > 0, "拒绝：非有限坐标给出原因", r4.Length > 0, "实际「" + r4 + "」");
    }

    /// <summary>
    /// 两线式（Ang2ln）：四条端点定两条线，交点与「离交点较远的那端」共同决定角边。
    /// 这里守两件事：端点原样装填（渲染器按同一顺序求交），以及量值与渲染文字一致。
    /// </summary>
    private static void CheckTwoLine()
    {
        // 两条线在原点相交、互不共线；各自远端为 (-10,0) 与 (0,-10)，标注弧落在第三象限 → 90°
        var a = new Vec2(-10, 0);
        var b = new Vec2(4, 0);
        var c = new Vec2(0, -10);
        var d = new Vec2(0, 3);
        if (!DimensionAngular2LineBuilder.TryBuild(a, b, c, d, out var e, out string reason) || e is null)
        {
            Ok(false, "两线直角：构建成功", true, "原因「" + reason + "」");
            return;
        }

        _total++;
        Ok(e.DimSubtype == "Ang2ln", "两线直角：子类型为 Ang2ln", e.DimSubtype == "Ang2ln",
            "实际「" + e.DimSubtype + "」");
        Ok(e.Points.Count == 4, "两线直角：装填四点", e.Points.Count == 4, "实际 " + e.Points.Count + " 点");
        Ok(e.Points[0] == a && e.Points[1] == b && e.Points[2] == c && e.Points[3] == d,
            "两线直角：四端点原样装填", true);
        Near(e.Measurement, 90 * Deg, "两线直角：测量值 = π/2");

        var shape = DimensionRenderer.Plan(e);
        if (!Ok(shape is not null, "两线直角：渲染器反解成功", true)) return;
        Ok(shape!.Text == "90°", "两线直角：文字为「90°」", shape.Text == "90°", "实际「" + shape.Text + "」");
        Ok(shape.Arrows.Count == 2, "两线直角：两枚箭头", true, "实际 " + shape.Arrows.Count + " 枚");
        Ok(shape.Lines.Count == 50, "两线直角：48 段弧 + 2 条边线", shape.Lines.Count == 50,
            "实际 " + shape.Lines.Count + " 条");
    }

    /// <summary>两线式退化：平行/共线、某线两点重合、坐标非有限，都必须拒绝且不留半成品。</summary>
    private static void CheckTwoLineRejects()
    {
        bool b1 = DimensionAngular2LineBuilder.TryBuild(new Vec2(0, 0), new Vec2(10, 0),
            new Vec2(0, 5), new Vec2(10, 5), out var e1, out string r1);
        Ok(!b1 && e1 is null, "两线拒绝：平行无交点", !b1 && e1 is null);
        Ok(r1.Length > 0, "两线拒绝：平行给出中文原因", r1.Length > 0, "实际「" + r1 + "」");

        bool b2 = DimensionAngular2LineBuilder.TryBuild(new Vec2(0, 0), new Vec2(10, 0),
            new Vec2(20, 0), new Vec2(30, 0), out var e2, out string r2);
        Ok(!b2 && e2 is null, "两线拒绝：共线", !b2 && e2 is null);
        Ok(r2.Length > 0, "两线拒绝：共线给出原因", r2.Length > 0, "实际「" + r2 + "」");

        bool b3 = DimensionAngular2LineBuilder.TryBuild(new Vec2(5, 5), new Vec2(5, 5),
            new Vec2(0, 0), new Vec2(0, 10), out var e3, out string r3);
        Ok(!b3 && e3 is null, "两线拒绝：第一条线两点重合", !b3 && e3 is null);
        Ok(r3.Length > 0, "两线拒绝：零长度线给出原因", r3.Length > 0, "实际「" + r3 + "」");

        bool b4 = DimensionAngular2LineBuilder.TryBuild(new Vec2(0, 0), new Vec2(double.PositiveInfinity, 0),
            new Vec2(0, -5), new Vec2(0, 5), out var e4, out string r4);
        Ok(!b4 && e4 is null, "两线拒绝：坐标非有限值", !b4 && e4 is null);
        Ok(r4.Length > 0, "两线拒绝：非有限坐标给出原因", r4.Length > 0, "实际「" + r4 + "」");
    }

    private static DwgEntity? Build(Vec2 vertex, Vec2 p1, Vec2 p2, Vec2 arc, string label)
    {
        if (!DimensionAngularBuilder.TryBuild(vertex, p1, p2, arc, out var e, out string reason)
            || e is null)
        {
            Ok(false, label, true, "原因「" + reason + "」");
            return null;
        }
        _total++;
        return e;
    }

    private static double Dist(Vec2 a, Vec2 b)
    {
        double dx = b.X - a.X, dy = b.Y - a.Y;
        return Math.Sqrt(dx * dx + dy * dy);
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