// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 属性面板（PROPERTIES）：单选时逐字段可编辑，多选时只列**共同可写字段**并批量生效。
///
/// 多选的取舍：AutoCAD 的 PROPERTIES 选中多个对象时显示「*VARIES*」并允许一次改全部，
/// 这里照做——共同字段取交集（按第一个实体的字段顺序，保证表顺序稳定），
/// 值一致显示该值、不一致显示「（多个值）」；改值时把同一个输入依次应用到每个实体的同名行。
/// 锁定层对象不参与批量：它们不进字段交集，也不会被改，只在表头报出被跳过的数量。
///
/// 从 MainForm.cs 拆出来的理由：属性面板的取行、填表、改值提交三件事本来就是一体的，
/// 散在主窗体里会让主窗体逼近 800 行硬门禁，也容易和画布选择逻辑搅在一起。
/// </summary>
internal sealed partial class MainForm
{
    /// <summary>多选但全部锁定时，最多列多少条摘要（超过的合并成一行「另有 N 个」）。</summary>
    private const int MaxMultiSummaryRows = 200;

    private void RefreshProperties()
    {
        _propGrid.Rows.Clear();
        var selection = _canvas.SelectedEntities;
        if (_scene == null || selection.Count == 0)
        {
            _rows = new List<PropRow>();
            _propHeader.Text = "未选中实体（在画布上单击或左键框选，或从左侧列表选择）";
            return;
        }

        if (selection.Count > 1)
        {
            RefreshMultiProperties(selection);
            return;
        }

        var e = selection[^1];
        _rows = EntityInspector.Build(e, _scene);
        bool locked = !_scene.IsEditable(e);
        _propHeader.Text = locked
            ? $"{e.Kind}  句柄 0x{e.Handle:X}  —— 锁定层：可参照，不可编辑"
            : $"{e.Kind}  句柄 0x{e.Handle:X}  —— 改值后视图立即重绘";
        FillPropertyRows(_rows, locked);
    }

    /// <summary>多选：可编辑对象取共同字段批量编辑；全部锁定时退回只读摘要。</summary>
    private void RefreshMultiProperties(IReadOnlyList<DwgEntity> selection)
    {
        var editable = new List<DwgEntity>(selection.Count);
        foreach (var multi in selection)
            if (_scene!.IsEditable(multi)) editable.Add(multi);

        if (editable.Count == 0)
        {
            _rows = new List<PropRow>();
            _propHeader.Text = $"已选 {selection.Count} 个实体 —— 全部在锁定层：只能参照，不可编辑";
            FillMultiSummary(selection);
            return;
        }

        var tables = new List<IReadOnlyList<PropRow>>(editable.Count);
        foreach (var multi in editable) tables.Add(EntityInspector.Build(multi, _scene!));
        _rows = EntityInspector.MergeMulti(tables);

        int lockedCount = selection.Count - editable.Count;
        _propHeader.Text = $"已选 {selection.Count} 个实体（可编辑 {editable.Count}"
            + (lockedCount > 0 ? $"、锁定 {lockedCount}" : "")
            + "）—— 改值将应用到全部可编辑对象";

        if (_rows.Count == 0)
        {
            _propHeader.Text += "；这些对象没有共同的可编辑字段";
            return;
        }

        FillPropertyRows(_rows, locked: false);
    }

    /// <summary>把属性行铺进表格。locked 为 true 时整片灰掉（值仍可读）。</summary>
    private void FillPropertyRows(IReadOnlyList<PropRow> rows, bool locked)
    {
        foreach (var row in rows)
        {
            int idx = _propGrid.Rows.Add(row.Name, row.Value);
            var cell = _propGrid.Rows[idx].Cells[1];
            // 锁定层整片灰掉：AutoCAD 的 PROPERTIES 对锁定对象同样全灰，值仍可读
            if (row.IsReadOnly || locked)
            {
                cell.ReadOnly = true;
                cell.Style.BackColor = SystemColors.Control;
                cell.Style.ForeColor = SystemColors.GrayText;
                if (locked && !row.IsReadOnly) cell.ToolTipText = "锁定层：可参照，不可编辑";
            }
            else if (row.Kind is PropKind.Choice or PropKind.Boolean)
            {
                cell.ReadOnly = true;
                cell.ToolTipText = "可选：" + string.Join(" / ", row.Choices);
                cell.Style.BackColor = Color.FromArgb(245, 250, 255);
            }
        }
    }

    /// <summary>全部锁定时的逐条摘要：至少让人看清选中了哪些对象、各自在哪层。</summary>
    private void FillMultiSummary(IReadOnlyList<DwgEntity> selection)
    {
        int shown = 0;
        foreach (var multi in selection)
        {
            if (shown >= MaxMultiSummaryRows) break;
            int idx = _propGrid.Rows.Add($"{multi.Kind}  0x{multi.Handle:X6}",
                $"{_scene!.LayerNameOf(multi.LayerHandle)}  色{multi.ColorIndex}  锁定");
            _propGrid.Rows[idx].Cells[1].ReadOnly = true;
            shown++;
        }
        if (selection.Count > shown)
        {
            int extra = _propGrid.Rows.Add("…", $"另有 {selection.Count - shown} 个未列出");
            _propGrid.Rows[extra].Cells[1].ReadOnly = true;
        }
    }

    private void PropGrid_CellBeginEdit(object? sender, DataGridViewCellCancelEventArgs e)
    {
        if (e.ColumnIndex != 1 || e.RowIndex < 0 || e.RowIndex >= _rows.Count) return;
        var row = _rows[e.RowIndex];
        if (row.Kind is not (PropKind.Choice or PropKind.Boolean)) return;

        e.Cancel = true;
        BeginInvoke(() => ShowChoiceMenu(e.RowIndex, row));
    }

    private void ShowChoiceMenu(int rowIndex, PropRow row)
    {
        if (row.Choices.Length == 0) return;
        var menu = new ContextMenuStrip { ShowImageMargin = false };
        foreach (var choice in row.Choices)
        {
            var item = new ToolStripMenuItem(choice) { Checked = choice == row.Value };
            item.Click += (_, _) => ApplyEdit(rowIndex, row, choice);
            menu.Items.Add(item);
        }
        var rect = _propGrid.GetCellDisplayRectangle(1, rowIndex, true);
        menu.Closed += (_, _) => menu.Dispose();
        menu.Show(_propGrid, rect.Left, rect.Bottom);
    }

    private void PropGrid_CellEndEdit(object? sender, DataGridViewCellEventArgs e)
    {
        if (e.ColumnIndex != 1 || e.RowIndex < 0 || e.RowIndex >= _rows.Count) return;
        var row = _rows[e.RowIndex];
        if (row.IsReadOnly) return;
        string text = _propGrid.Rows[e.RowIndex].Cells[1].Value?.ToString() ?? "";
        if (text == row.Value) return;
        ApplyEdit(e.RowIndex, row, text);
    }

    /// <summary>
    /// 提交一次属性改值。多选时 row.Apply 内部已经把同一输入分发到每个实体的同名行，
    /// 这里只负责锁定层兜底（单元格 ReadOnly 只是 UI 层，粘贴/程序化赋值可以绕过）
    /// 与刷新范围（逐个实体刷列表行，不能只刷「当前选中」那一个）。
    /// </summary>
    private void ApplyEdit(int rowIndex, PropRow row, string text)
    {
        if (_scene == null || row.Apply is null) return;

        var targets = new List<DwgEntity>();
        foreach (var e in _canvas.SelectedEntities)
            if (_scene.IsEditable(e)) targets.Add(e);

        if (targets.Count == 0)
        {
            _statusCursor.Text = $"「{row.Name}」未修改：选中对象所在图层已锁定";
            RefreshProperties();
            return;
        }

        // 改值前先把旧显示值拍下来。行的 Read 与 Value 走同一份格式化，撤销时把旧文本
        // 喂回同一行的 Apply 就能精确复原；多选必须逐子行各拍各的——合并行只有一个输入口，
        // 值不一致时它连「旧值」都表达不出来。
        var oldTexts = new List<(PropRow Part, string Text)>();
        if (row.Parts is { Count: > 0 } parts)
        {
            foreach (var part in parts)
                if (part.Read is { } readPart) oldTexts.Add((part, readPart()));
        }
        else if (row.Read is { } read)
        {
            oldTexts.Add((row, read()));
        }

        string? error;
        try
        {
            error = row.Apply(text);
        }
        catch (Exception ex)
        {
            error = ex.Message;
        }

        if (error != null)
        {
            MessageBox.Show(this, $"「{row.Name}」改值失败：\n{error}", "无效输入",
                            MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }

        // 只有真正写成功才入栈：失败时有些行可能已经改了一半（多选逐实体 Apply），
        // 但那种情况本来就不该假装可撤销——回溯到「改之前」才是用户按 Ctrl+Z 的预期。
        if (error == null && oldTexts.Count > 0)
        {
            var unit = new PropertyEditUnit(row.Name, targets, text);
            foreach (var (part, old) in oldTexts) unit.Record(part, old);
            _editHistory.Push(unit);
        }

        RefreshProperties();
        foreach (var e in targets) UpdateListRow(e);
        if (error == null)
        {
            _canvas.InvalidateRender();
            RefreshStatus();
        }
    }
}