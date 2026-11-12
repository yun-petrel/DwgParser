// AI生成
using DwgParser.Core.Objects;
using DwgParser.Core.Render;

namespace DwgParser.Cli;

/// <summary>
/// 半径/直径标注自证：用 <see cref="DimensionRadialBuilder"/> 造标注，再交给
/// <see cref="DimensionRenderer"/> 反解，逐条核对几何与文字是否闭合。
///
/// 为什么必须往返核对：径向标注的字段布局与线性标注完全不同——
/// Radial 是「圆心 + 圆周点」，Diametric 是「直径两端」，测量值分别是 r 与 2r。
/// 任何一处装错（例如把直径写成半径、把两端写成圆心+圆周）都能正常出图，
/// 但量与图上标的就不是同一件事，而且不会让任何既有基线变化。
///
/// 只读、不写文件；失败以非零返回码暴露，G10 冒烟据此拦截。
/// </summary>
internal static class DimensionRadialCheck
{
    private const double Eps = 1e-6;

    private static int _total;
    private static int _fail;

    public static int Run()
    {
        Console.WriteLine("半径/直径标注自证：构建器 -> 渲染器 往返核对");
        Console.WriteLine(new string('=', 56));

        CheckRadius();
        CheckRadiusDirection();
        CheckRadiusDegeneratePick();
        CheckDiameter();
        CheckDiameterDirection();
        CheckRejects();

        Console.WriteLine();
        Console.WriteLine(_fail == 0 ? "全部通过" : ("失败 " + _fail + " 项"));
        return _fail == 0 ? 0 : 1;
    }

    /// <summary>半径：向右取点，箭头落在圆周右侧，文字 R5。</summary>
    private static void CheckRadius()
    {
        var center = new Vec2(10, 20);
        var e = Build(center, 5, new Vec2(15, 20), false, "半径：构建成功");
        if (e is null) return;

        Ok(e.DimSubtype == "Radial", "半径：子类型为 Radial", true, "实际「" + e.DimSubtype + "」");
        Near(e.Measurement, 5, "半径：测量值 = 半径");
        Ok(e.Points.Count == 2, "半径：装填两点（圆心 + 圆周点）", true, "实际 " + e.Points.Count + " 点");
        Near(e.Points[0].X, 10, "半径：Points[0] = 圆心 X");
        Near(e.Points[0].Y, 20, "半径：Points[0] = 圆心 Y");
        Near(e.Points[1].X, 15, "半径：Points[1] 落在圆周右侧 X");
        Near(e.Points[1].Y, 20, "半径：Points[1] 与圆心等高 Y");

        var shape = DimensionRenderer.Plan(e);
        if (!Ok(shape is not null, "半径：渲染器反解成功", true)) return;
        Ok(shape!.Text == "R5", "半径：文字为「R5」", shape.Text == "R5", "实际「" + shape.Text + "」");
        Ok(shape.Lines.Count == 1, "半径：一条尺寸线（圆心→圆周）", true, "实际 " + shape.Lines.Count + " 条");
        Near(Dist(shape.Lines[0].A, shape.Lines[0].B), 5, "半径：尺寸线长度 = 半径");
        Ok(shape.Arrows.Count == 1, "半径：一枚箭头", true, "实际 " + shape.Arrows.Count + " 枚");
        Near(shape.TextPos.X, 12.5, "半径：文字默认在尺寸线中点 X");
        Near(shape.TextPos.Y, 20, "半径：文字默认在尺寸线中点 Y");
    }

    /// <summary>斜向取点：尺寸线方向必须跟着取点走，而不是固定轴。</summary>
    private static void CheckRadiusDirection()
    {
        var center = new Vec2(0, 0);
        var unit = new Vec2(0.6, 0.8);
        var e = Build(center, 10, new Vec2(6, 8), false, "斜向半径：构建成功");
        if (e is null) return;

        Near(e.Points[1].X, 6, "斜向半径：圆周点 X = 方向×半径");
        Near(e.Points[1].Y, 8, "斜向半径：圆周点 Y = 方向×半径");
        Near(Dist(e.Points[0], e.Points[1]), 10, "斜向半径：圆心到圆周点 = 半径");

        var shape = DimensionRenderer.Plan(e);
        if (!Ok(shape is not null, "斜向半径：渲染器反解成功", true)) return;
        var (a, b) = shape!.Lines[0];
        double ux = b.X - a.X, uy = b.Y - a.Y;
        double scale = Math.Max(1.0, Math.Abs(ux) + Math.Abs(uy));
        Ok(Math.Abs(ux * unit.Y - uy * unit.X) <= 1e-6 * scale,
            "斜向半径：尺寸线方向 = 取点方位", true,
            "叉积 " + (ux * unit.Y - uy * unit.X).ToString("0.######", System.Globalization.CultureInfo.InvariantCulture));
    }

    /// <summary>取点压在圆心：没有方位可依，退到 +X，但不得拒绝或产出零长度。</summary>
    private static void CheckRadiusDegeneratePick()
    {
        var center = new Vec2(3, 4);
        var e = Build(center, 2, center, false, "圆心取点：仍可构建");
        if (e is null) return;
        Near(e.Points[1].X, 5, "圆心取点：退到 +X 方向");
        Near(e.Points[1].Y, 4, "圆心取点：圆周点在 +X 轴上");
    }

    /// <summary>直径：两端穿过圆心、间隔 2r，文字 Ø10。</summary>
    private static void CheckDiameter()
    {
        var center = new Vec2(10, 20);
        var e = Build(center, 5, new Vec2(15, 20), true, "直径：构建成功");
        if (e is null) return;

        Ok(e.DimSubtype == "Diametric", "直径：子类型为 Diametric", true, "实际「" + e.DimSubtype + "」");
        Near(e.Measurement, 10, "直径：测量值 = 直径（2r）");
        Ok(e.Points.Count == 2, "直径：装填两点（直径两端）", true, "实际 " + e.Points.Count + " 点");
        Near(e.Points[0].X, 5, "直径：近端 X = 圆心 - r");
        Near(e.Points[1].X, 15, "直径：远端 X = 圆心 + r");

        var shape = DimensionRenderer.Plan(e);
        if (!Ok(shape is not null, "直径：渲染器反解成功", true)) return;
        Ok(shape!.Text == "Ø10", "直径：文字为「Ø10」", shape.Text == "Ø10", "实际「" + shape.Text + "」");
        Ok(shape.Lines.Count == 1, "直径：一条直径线", true, "实际 " + shape.Lines.Count + " 条");
        Near(Dist(shape.Lines[0].A, shape.Lines[0].B), 10, "直径：线长 = 直径");
        Ok(shape.Arrows.Count == 2, "直径：两枚箭头", true, "实际 " + shape.Arrows.Count + " 枚");
    }

    /// <summary>斜向直径：两端必须关于圆心对称。</summary>
    private static void CheckDiameterDirection()
    {
        var center = new Vec2(100, -50);
        var e = Build(center, 7, new Vec2(100, -43), true, "竖直直径：构建成功");
        if (e is null) return;

        Near(e.Points[0].Y, -57, "竖直直径：下端 Y = 圆心 - r");
        Near(e.Points[1].Y, -43, "竖直直径：上端 Y = 圆心 + r");
        Near(e.Points[0].X, 100, "竖直直径：下端与圆心同 X");
        Near(e.Points[1].X, 100, "竖直直径：上端与圆心同 X");
    }

    /// <summary>退化输入必须明确拒绝，且不得留下半成品实体。</summary>
    private static void CheckRejects()
    {
        bool built = DimensionRadialBuilder.TryBuild(new Vec2(0, 0), 0, new Vec2(1, 0), false,
            out var e, out string reason);
        Ok(!built && e is null, "拒绝：零半径不建实体", !built && e is null);
        Ok(reason.Length > 0, "拒绝：零半径给出中文原因", reason.Length > 0, "实际「" + reason + "」");

        bool built2 = DimensionRadialBuilder.TryBuild(new Vec2(0, 0), -3, new Vec2(1, 0), true,
            out var e2, out string reason2);
        Ok(!built2 && e2 is null, "拒绝：负半径不建实体", !built2 && e2 is null);

        bool built3 = DimensionRadialBuilder.TryBuild(new Vec2(double.NaN, 0), 5, new Vec2(1, 0), false,
            out var e3, out string reason3);
        Ok(!built3 && e3 is null, "拒绝：圆心非有限值不建实体", !built3 && e3 is null);
        Ok(reason3.Length > 0, "拒绝：非有限圆心给出原因", reason3.Length > 0, "实际「" + reason3 + "」");
    }

    private static DwgEntity? Build(Vec2 center, double radius, Vec2 pick, bool diametric, string label)
    {
        if (!DimensionRadialBuilder.TryBuild(center, radius, pick, diametric, out var e, out string reason)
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