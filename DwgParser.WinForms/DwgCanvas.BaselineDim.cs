// AI生成
using System.Drawing.Drawing2D;
using DwgParser.Core.Objects;
using DwgParser.Core.Render;

namespace DwgParser.WinForms;

/// <summary>
/// 画布上的串标注取点模式（DIMBASELINE 基线 / DIMCONTINUE 连续）。
///
/// 与三点取点通道（<see cref="DrawKind"/>）不同：串标注要「先定一段，再一直往外加」，
/// 每加一点就产一枚实体、模式保持到 Enter / Esc。落点语义是坐标而不是命中对象，
/// 所以单独开分片、把状态机写显式——塞进 DrawKind 会让「已建了几条、下一段从哪起」
/// 变成隐式状态，提示一写错用户就会标错位置。
///
/// 取点顺序：基准点 → 第二原点 → 尺寸线位置 → 之后每次单击追加一个目标点。
/// 画布只算几何并抛实体；图层、场景、撤销栈由主窗体处理（与径向标注同一分工）。
/// </summary>
internal sealed partial class DwgCanvas
{
    private bool _chainActive;
    private bool _chainBaseline;
    private Vec2? _chainBase;
    private Vec2? _chainLast;
    private Vec2? _chainDimLine;
    private Vec2? _chainCursor;
    private bool _chainHasAxis;
    private bool _chainHorizontal;
    private double _chainOffset0;
    private double _chainStep;
    private int _chainCount;

    /// <summary>串中新建一枚标注时抛出，由主窗体入场景并入撤销栈。</summary>
    public event Action<DwgEntity>? ChainDimBuilt;

    /// <summary>Enter / Esc 退出串标注时抛出（主窗体据此把整串合成一步撤销）。</summary>
    public event Action? ChainDimFinished;

    /// <summary>串标注模式开关。关闭时清空取点状态（已建实体不受影响）。</summary>
    public bool ChainActive
    {
        get => _chainActive;
        set
        {
            if (_chainActive == value) return;
            _chainActive = value;
            ResetChain();
            ApplyCanvasCursor();
            Invalidate();
        }
    }

    /// <summary>true = 基线标注（共用基准点），false = 连续标注（链式接续）。</summary>
    public bool ChainBaseline
    {
        get => _chainBaseline;
        set => _chainBaseline = value;
    }

    /// <summary>本次命令已建的标注条数（主窗体据此决定是否入撤销栈）。</summary>
    public int ChainCount => _chainCount;

    private void ResetChain()
    {
        _chainBase = null;
        _chainLast = null;
        _chainDimLine = null;
        _chainCursor = null;
        _chainHasAxis = false;
        _chainHorizontal = true;
        _chainOffset0 = 0;
        _chainStep = 0;
        _chainCount = 0;
    }

    private bool ChainHandleMouseDown(MouseEventArgs e)
    {
        if (!_chainActive || e.Button != MouseButtons.Left || _scene == null) return false;

        Vec2? world = WorldPoint(e.X, e.Y);
        if (world is not { } w) return false;

        if (_chainBase is null)
        {
            _chainBase = w;
            Invalidate();
            return true;
        }

        if (_chainLast is null)
        {
            _chainLast = w;
            Invalidate();
            return true;
        }

        if (!_chainHasAxis)
        {
            // 第三点定尺寸线位置：轴向与堆叠侧都由它一次性判定，整串沿用
            if (!DimensionBaselineBuilder.TryResolveAxis(_chainBase.Value, _chainLast.Value, w,
                    out bool horizontal, out double offset0, out _))
            {
                Invalidate(); // 退化取点：不落点，等用户重选尺寸线位置
                return true;
            }

            _chainHorizontal = horizontal;
            _chainOffset0 = offset0;
            _chainDimLine = w;
            _chainHasAxis = true;

            if (!EmitChainDim(_chainBase.Value, _chainLast.Value, 0, out var first) || first is null)
            {
                _chainHasAxis = false; // 该轴没有间距：退回选尺寸线位置，不推进状态
                _chainDimLine = null;
                Invalidate();
                return true;
            }

            // 堆叠间距默认取用户自己拖出来的距离；尺寸线压在连线上时（offset=0）才用测量值兜底
            _chainStep = Math.Abs(offset0) > 1e-9
                ? Math.Abs(offset0)
                : Math.Max(first.Measurement * 0.25, 1e-6);
            _chainCount = 1;
            Invalidate();
            return true;
        }

        // 追加：基线从基准点起、连续从上一目标点起；偏移按已建条数累加
        Vec2 origin = _chainBaseline ? _chainBase.Value : _chainLast!.Value;
        if (!EmitChainDim(origin, w, NextOffset(), out _))
        {
            Invalidate(); // 建不出来（该轴无间距）就不推进，允许用户重选点
            return true;
        }

        _chainCount++;
        _chainLast = w;
        Invalidate();
        return true;
    }

    private void ChainHandleMouseMove(MouseEventArgs e)
    {
        if (!_chainActive)
        {
            _chainCursor = null;
            return;
        }

        _chainCursor = WorldPoint(e.X, e.Y);
        Invalidate();
    }

    /// <summary>Esc：退出串标注。返回 true 表示事件已消费。</summary>
    private bool ChainHandleEscape() => ChainHandleFinish();

    /// <summary>Enter / 右键：结束串标注（与 Esc 同一收尾，已建的标注全部保留）。</summary>
    private bool ChainHandleFinish()
    {
        if (!_chainActive) return false;
        _chainActive = false;
        ResetChain();
        ApplyCanvasCursor();
        Invalidate();
        ChainDimFinished?.Invoke();
        return true;
    }

    /// <summary>下一条的法向偏移：基线逐条外推，连续保持同一高度。</summary>
    private double NextOffset()
    {
        if (!_chainBaseline) return 0;
        double dir = _chainOffset0 >= 0 ? 1 : -1;
        return dir * _chainStep * _chainCount;
    }

    private bool EmitChainDim(Vec2 origin1, Vec2 origin2, double extra, out DwgEntity? dim)
    {
        dim = null;
        if (_chainDimLine is not { } dl) return false;
        if (!DimensionBaselineBuilder.TryBuildOne(origin1, origin2, dl, _chainHorizontal, extra,
                out var e, out _) || e is null) return false;

        dim = e;
        ChainDimBuilt?.Invoke(e);
        return true;
    }

    private void DrawChainOverlay(Graphics g)
    {
        if (!_chainActive) return;
        if (_chainCursor is not { } cur) return;

        using var pen = new Pen(Color.FromArgb(210, 150, 210, 255), 1f) { DashStyle = DashStyle.Dash };

        if (_chainBase is { } basePoint)
        {
            var sb = ScreenOf(basePoint);
            DrawPointMarker(g, sb.X, sb.Y);
            if (_chainLast is { } last)
            {
                g.DrawLine(pen, sb, ScreenOf(last));
                if (!_chainHasAxis) g.DrawLine(pen, ScreenOf(last), ScreenOf(cur));
            }
        }

        string cmd = _chainBaseline ? "DIMBASELINE" : "DIMCONTINUE";
        string hint = _chainBase is null
            ? cmd + (_chainBaseline ? "  指定基准点（第一条尺寸界线原点）" : "  指定第一个尺寸界线原点")
            : _chainLast is null
                ? cmd + "  指定第二个尺寸界线原点"
                : !_chainHasAxis
                    ? cmd + "  指定尺寸线位置"
                    : string.Format(System.Globalization.CultureInfo.InvariantCulture,
                        "{0}  点击下一个标注点（Enter 结束，已建 {1} 条）", cmd, _chainCount);

        // 下一条的预览：走真实构建 + 真实渲染，间距与堆叠侧所见即所得
        if (_chainHasAxis && _chainDimLine is { } dl && _chainCount > 0)
        {
            Vec2 origin = _chainBaseline ? _chainBase!.Value : _chainLast!.Value;
            if (DimensionBaselineBuilder.TryBuildOne(origin, cur, dl, _chainHorizontal, NextOffset(),
                    out var preview, out _)
                && preview is not null
                && DimensionRenderer.Plan(preview) is { } shape)
            {
                foreach (var (a, b) in shape.Lines) g.DrawLine(pen, ScreenOf(a), ScreenOf(b));
                DrawLabel(g, ScreenOf(shape.TextPos).X + 8, ScreenOf(shape.TextPos).Y - 20, shape.Text);
            }
        }

        var cs = ScreenOf(cur);
        DrawPointMarker(g, cs.X, cs.Y);
        using var box = new Pen(Color.FromArgb(200, 130, 190, 255), 1f) { DashStyle = DashStyle.Dot };
        g.DrawRectangle(box, cs.X - 6, cs.Y - 6, 12, 12);
        DrawLabel(g, cs.X + 12, cs.Y - 26, hint);
    }
}