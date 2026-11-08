// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

internal sealed partial class MainForm
{
    private readonly EditHistory _editHistory = new();

    /// <summary>
    /// 撤销最近一次编辑（Ctrl+Z）。撤销后把受影响实体重新选上——
    /// AutoCAD 的 U 同样回显受影响对象，方便连续比对。
    /// </summary>
    private void UndoEdit()
    {
        if (_scene == null)
        {
            _statusCursor.Text = "撤销：当前没有打开的图纸";
            return;
        }

        var unit = _editHistory.StepUndo(_scene);
        if (unit == null)
        {
            _statusCursor.Text = $"撤销：没有可撤销的操作（栈深 {_editHistory.UndoDepth}）";
            UpdateEditMenuState();
            return;
        }

        AfterEditStep(unit, "已撤销");
    }

    /// <summary>重做（Ctrl+Y）。</summary>
    private void RedoEdit()
    {
        if (_scene == null)
        {
            _statusCursor.Text = "重做：当前没有打开的图纸";
            return;
        }

        var unit = _editHistory.StepRedo(_scene);
        if (unit == null)
        {
            _statusCursor.Text = "重做：没有可重做的操作";
            UpdateEditMenuState();
            return;
        }

        AfterEditStep(unit, "已重做");
    }

    /// <summary>
    /// 撤销/重做后的统一收尾：重算可见集 → 重绘 → 逐行刷列表 → 重建选择集 → 刷层栏。
    /// 落到已关闭图层上的实体自然选不上，这与 CAD 中隐藏层不可选一致。
    /// </summary>
    private void AfterEditStep(EditUnit unit, string verb)
    {
        if (_scene == null) return;

        _scene.RefreshVisibility();

        var visible = new List<DwgEntity>();
        foreach (var e in unit.Affected)
            if (!_scene.IsLayerHidden(e.LayerHandle))
                visible.Add(e);

        _canvas.SelectEntities(visible, false);
        _canvas.InvalidateRender();

        foreach (var e in visible) UpdateListRow(e);
        RefreshProperties();
        UpdateLayerButtonStates();
        UpdateEditMenuState();

        _statusCursor.Text = $"{verb}：{unit.Label}（剩可撤销 {_editHistory.UndoDepth} 步）";
    }

    /// <summary>栈空时把菜单项置灰，避免点了没反应。</summary>
    private void UpdateEditMenuState()
    {
        if (_miUndo != null) _miUndo.Enabled = _editHistory.CanUndo;
        if (_miRedo != null) _miRedo.Enabled = _editHistory.CanRedo;
    }

    /// <summary>换图时清栈：旧图的实体引用不能留到新图里。</summary>
    private void ResetEditHistory()
    {
        _editHistory.Clear();
        UpdateEditMenuState();
    }
}