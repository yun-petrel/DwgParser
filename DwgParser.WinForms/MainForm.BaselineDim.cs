// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 串标注命令（DIMBASELINE 基线 / DIMCONTINUE 连续）。
///
/// 一条命令会连续产多枚 Linear 标注，撤销必须一步退掉整串——否则 Ctrl+Z 十几次才回到起点，
/// 与「一个命令一步撤销」的直觉不符。所以用 <see cref="CompositeEditUnit"/> 逐条累积，
/// 命令结束时才 Push 进历史；Enter 与 Esc 走同一个收尾。
///
/// 图层与颜色统一在落点处补：画布只交几何（它不持有当前图层）。
/// </summary>
internal sealed partial class MainForm
{
    private CompositeEditUnit? _chainUnit;
    private string _chainCommand = "DIMBASELINE";
    private int _chainBuiltCount;

    private void BeginChainDim(bool baseline)
    {
        _chainCommand = baseline ? "DIMBASELINE" : "DIMCONTINUE";
        if (_scene == null)
        {
            _statusCursor.Text = $"{_chainCommand}：当前没有打开的图纸";
            return;
        }

        _btnMeasure.Checked = false;
        _canvas.MoveActive = false;
        _canvas.BreakActive = false;
        _canvas.RotateActive = false;
        _canvas.ScaleActive = false;
        _canvas.OffsetActive = false;
        _canvas.MirrorActive = false;
        _canvas.TrimActive = false;
        _canvas.ExtendActive = false;
        _canvas.RadialActive = false;
        _canvas.EndDraw();

        _chainUnit = new CompositeEditUnit(_chainCommand);
        _chainBuiltCount = 0;
        _canvas.ChainBaseline = baseline;
        _canvas.ChainActive = true;

        _statusCursor.Text = baseline
            ? "DIMBASELINE：指定基准点（第一条尺寸界线原点，Esc 取消）"
            : "DIMCONTINUE：指定第一个尺寸界线原点（Esc 取消）";
    }

    /// <summary>画布算好一条：补图层颜色、入场景、登记到本次命令的合成撤销步。</summary>
    private void OnChainDimBuilt(DwgEntity dim)
    {
        if (_scene is null) return;

        dim.ColorIndex = 256;               // ByLayer
        dim.LayerHandle = DefaultLayerHandle();

        var unit = new AppendEditUnit("标注");
        unit.Record(_scene.AllEntities.Count, dim);
        unit.Apply(_scene, undo: false);
        _chainUnit?.Add(unit);
        _chainBuiltCount++;

        _canvas.SelectEntities(new List<DwgEntity> { dim }, false);
        RefreshEntityList();
        _canvas.InvalidateRender();
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        _statusCursor.Text = string.Format(System.Globalization.CultureInfo.InvariantCulture,
            "{0}：已建 {1} 条（{2}{3:0.###}；继续点击下一个标注点，Enter 结束）",
            _chainCommand, _chainBuiltCount, string.Empty, dim.Measurement);
    }

    /// <summary>Enter / Esc 收尾：整串合成一步撤销；零条时什么都不入栈。</summary>
    private void FinishChainDim()
    {
        if (_chainUnit is { } unit && _chainBuiltCount > 0)
            _editHistory.Push(unit);

        _chainUnit = null;
        _statusCursor.Text = _chainBuiltCount > 0
            ? $"{_chainCommand}：共 {_chainBuiltCount} 条标注（Ctrl+Z 一步撤销整串）"
            : $"{_chainCommand}：已结束";
        _chainBuiltCount = 0;
    }
}