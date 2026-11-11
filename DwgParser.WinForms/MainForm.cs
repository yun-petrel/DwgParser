// AI生成
using System.Globalization;
using DwgParser.Core;
using DwgParser.Core.Format;
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

internal sealed partial class MainForm : Form
{
    private const int MaxListRows = 20000;

    /// <summary>坐标位在光标尚未进入画布时的占位，避免被误读成真实坐标 0,0。</summary>
    private const string CoordPlaceholder = "--";

    /// <summary>坐标位刷新节流（毫秒）：125Hz 鼠标每秒数百次 MouseMove。</summary>
    private long _lastCoordMs;

    /// <summary>多选时属性面板最多列出的摘要行数，避免一次框选几万实体时卡住 UI。</summary>
    private const int MaxMultiSummaryRows = 200;

    /// <summary>画布选择回填到左侧列表的最大条目数；超出部分不再逐项高亮。</summary>
    private const int MaxListSelectionSync = 500;

    private readonly DwgCanvas _canvas = new();
    private readonly ListView _entityList = new();
    private readonly DataGridView _propGrid = new();
    private readonly Label _propHeader = new();
    private readonly ToolStripStatusLabel _statusFile = new();
    private readonly ToolStripStatusLabel _statusCursor = new();
    private readonly ToolStripStatusLabel _statusView = new();

    private DwgScene? _scene;
    private List<PropRow> _rows = new();
    private bool _syncingList;
    private bool _applyingStyle;

    public MainForm(string? initialPath)
    {
        BuildUi();
        BuildCanvasMenu();
        WireEvents();
        _statusFile.Text = "未载入图纸";
        Shown += (_, _) =>
        {
            ApplySplitterDefaults();
            if (initialPath != null) OpenFile(initialPath);
        };
    }

    private void ApplySplitterDefaults()
    {
        try
        {
            _splitOuter.Panel1MinSize = 180;
            _splitInner.Panel2MinSize = 240;
            _splitOuter.SplitterDistance = 280;
            _splitInner.SplitterDistance = Math.Max(_splitInner.Panel1MinSize,
                                                     _splitInner.Width - 340);
        }
        catch (Exception ex) when (ex is InvalidOperationException or ArgumentOutOfRangeException)
        {
        }
    }

    /// <summary>
    /// 状态栏坐标位。与 AutoCAD 一致：坐标常驻、不被一次性提示挤掉——
    /// 此前两者共用 _statusCursor，鼠标一动就把「面积/已撤销」这类提示冲没了。
    /// 16ms 节流：125Hz 鼠标每秒数百次 MouseMove，每次格式化再改文本会让状态栏持续重绘。
    /// </summary>
    private void OnCursorMoved(object? sender, (double X, double Y) p)
    {
        long now = Environment.TickCount64;
        if (now - _lastCoordMs < 16) return;
        _lastCoordMs = now;

        _statusCoords.Text = string.Format(
            CultureInfo.InvariantCulture, "{0:0.####}, {1:0.####}", p.X, p.Y);
    }

    private void WireEvents()
    {
        _canvas.SelectionChanged += (_, _) => OnSelectionChanged();
        _canvas.MeasureReport += (_, text) => _statusCursor.Text = text;
        _canvas.MoveRequested += CompleteTransform;
        _canvas.MoveCancelled += CancelTransform;
        _canvas.GripRequested += OnGripCommitted;
        _canvas.GripCancelled += OnGripCancelled;
        _canvas.CursorMoved += OnCursorMoved;
        _canvas.ViewChanged += (_, _) => _statusView.Text = _canvas.View.Describe();

        _entityList.SelectedIndexChanged += (_, _) =>
        {
            if (_syncingList || _scene == null) return;
            var all = _scene.AllEntities;
            var picked = new List<DwgEntity>(_entityList.SelectedIndices.Count);
            foreach (int i in _entityList.SelectedIndices)
                if (i >= 0 && i < all.Count)
                    picked.Add(all[i]);
            _canvas.SelectEntities(picked, false);
        };

        _propGrid.CellBeginEdit += PropGrid_CellBeginEdit;
        _propGrid.CellEndEdit += PropGrid_CellEndEdit;
        _propGrid.DataError += (_, e) => e.ThrowException = false;

        DragEnter += (_, e) =>
            e.Effect = e.Data?.GetDataPresent(DataFormats.FileDrop) == true
                ? DragDropEffects.Copy : DragDropEffects.None;
        DragDrop += (_, e) =>
        {
            if (e.Data?.GetData(DataFormats.FileDrop) is string[] { Length: > 0 } files
                && File.Exists(files[0]))
                OpenFile(files[0]);
        };
    }


    /// <summary>
    /// 画布右键快捷菜单（AutoCAD 右键菜单的等价入口），条目按当前选择状态动态启停。
    /// </summary>
    private void BuildCanvasMenu()
    {
        var zoomSel = new ToolStripMenuItem("缩放到选中");
        zoomSel.Click += (_, _) => _canvas.ZoomToSelection();

        var fit = new ToolStripMenuItem("适应窗口");
        fit.Click += (_, _) => _canvas.FitToDrawing();

        var prev = new ToolStripMenuItem("上一视图  (Ctrl+Shift+Z)");
        prev.Click += (_, _) => _canvas.ZoomPrevious();

        var isolate = new ToolStripMenuItem("隔离到选中图层");
        isolate.Click += (_, _) => IsolateSelectionLayer();

        var showAll = new ToolStripMenuItem("显示全部图层");
        showAll.Click += (_, _) => SelectLayerFilter(null);

        var clear = new ToolStripMenuItem("取消选择  (Esc)");
        clear.Click += (_, _) => _canvas.ClearSelection();

        var copy = new ToolStripMenuItem("复制选中句柄");
        copy.Click += (_, _) => CopySelectionHandles();

        var menu = new ContextMenuStrip { ShowImageMargin = false };
        menu.Items.AddRange(new ToolStripItem[]
        {
            zoomSel, fit, prev,
            new ToolStripSeparator(),
            isolate, showAll,
            new ToolStripSeparator(),
            clear, copy
        });

        menu.Opening += (_, _) =>
        {
            int n = _canvas.SelectionCount;
            zoomSel.Text = n > 1 ? $"缩放到选中（{n} 个）" : "缩放到选中";
            zoomSel.Enabled = n > 0;
            copy.Enabled = n > 0;
            clear.Enabled = n > 0;
            isolate.Enabled = n > 0 && _scene != null;
            showAll.Enabled = _scene != null;
            fit.Enabled = _scene != null;
            prev.Enabled = _canvas.CanZoomPrevious;
        };

        _canvas.ContextMenuStrip = menu;
    }

    private void IsolateSelectionLayer()
    {
        if (_scene == null || _canvas.Selected is not { } sel) return;
        SelectLayerFilter(sel.LayerHandle);
    }

    private void CopySelectionHandles()
    {
        int n = _canvas.SelectionCount;
        if (n == 0) return;
        var lines = _canvas.SelectedEntities.Select(e => $"0x{e.Handle:X6}");
        try
        {
            Clipboard.SetText(string.Join(Environment.NewLine, lines));
            _statusCursor.Text = $"已复制 {n} 个句柄到剪贴板";
        }
        catch (System.Runtime.InteropServices.ExternalException)
        {
            MessageBox.Show(this, "剪贴板被其他程序占用，复制失败。", "提示",
                            MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }
    }

    /// <summary>F3 = 对象捕捉总开关（AutoCAD OSNAP 默认热键）。</summary>
    protected override bool ProcessCmdKey(ref Message msg, Keys keyData)
    {
        // 焦点在命令框时，Ctrl+Z/Y 属于文本框自身的编辑操作，不能抢去撤销图纸编辑
        if (_cmdBox.Focused) return base.ProcessCmdKey(ref msg, keyData);

        if (TryHandleShortcut(keyData)) return true;

        // Ctrl+Shift+Z 留给视图历史（画布侧处理），这里只认不带 Shift 的组合
        if (keyData == (Keys.Control | Keys.Z))
        {
            UndoEdit();
            return true;
        }
        if (keyData == (Keys.Control | Keys.Y))
        {
            RedoEdit();
            return true;
        }
        return base.ProcessCmdKey(ref msg, keyData);
    }

    /// <summary>
    /// 面积/周长（AutoCAD AREA 的「选择对象」方式）：只对单个闭合实体给数值，
    /// 多选或不可判定的实体给出明确原因，不猜数。
    /// </summary>
    private void ShowAreaOfSelection()
    {
        if (_scene == null)
        {
            _canvas.SetOverlayText(null);
            _statusCursor.Text = "面积：未载入图纸";
            return;
        }

        int n = _canvas.SelectionCount;
        if (n == 0)
        {
            _canvas.SetOverlayText("面积：请先选中一个闭合实体");
            _statusCursor.Text = "面积：未选中实体";
            return;
        }
        if (n > 1)
        {
            _canvas.SetOverlayText($"面积：已选 {n} 个实体，暂只支持单个闭合实体");
            _statusCursor.Text = "面积：多选不支持";
            return;
        }

        var e = _canvas.Selected!;
        var m = GeometryMetrics.Compute(e);
        string text = $"{e.Kind} 0x{e.Handle:X6}   {GeometryMetrics.Format(m)}";
        _canvas.SetOverlayText(text);
        _statusCursor.Text = text;
    }

    /// <summary>
    /// 批量改色（AutoCAD 特性面板「颜色」列的等价入口）。
    /// 只改内存实体属性：另存 DWG 不会落盘，状态栏已注明。
    /// </summary>
    private void ApplyColorToSelection()
    {
        if (_applyingStyle) return;
        if (_cbColor.SelectedIndex < 0) return;

        if (_scene == null || _canvas.SelectionCount == 0)
        {
            _statusCursor.Text = "改色：请先选中实体";
            ResetStylePickers();
            return;
        }

        short aci = _cbColor.SelectedIndex == 0 ? (short)256 : (short)_cbColor.SelectedIndex;
        var unit = new ColorEditUnit(aci, _cbColor.Text);
        int locked = 0;
        foreach (var e in _canvas.SelectedEntities)
        {
            // 锁定层上的对象跳过：AutoCAD 报 "n was on a locked layer"，不整体拒绝
            if (!_scene.IsEditable(e)) { locked++; continue; }
            unit.Record(e); // 判据与 SetEntityColor 一致，颜色没变不入栈
        }

        // 以 unit.Affected 驱动改动：记录了什么就改什么，杜绝两处判据漂移
        foreach (var e in unit.Affected)
            _scene.SetEntityColor(e, aci);

        int changed = unit.Affected.Count;
        if (changed > 0)
        {
            _editHistory.Push(unit);
            _canvas.InvalidateRender();
            foreach (var e in unit.Affected) UpdateListRow(e);
            RefreshProperties();
            UpdateEditMenuState();
        }

        _statusCursor.Text = changed > 0
            ? $"已改 {changed} 个实体的颜色（可 Ctrl+Z 撤销，仅本次会话不写入 DWG）" + LockedNote(locked)
            : locked > 0 ? $"颜色未变化；{locked} 个在锁定层，已跳过" : "颜色未变化";
        ResetStylePickers();
    }

    /// <summary>
    /// 批量改层（LAYER 属性列的等价入口）。改层后必须重算可见集：
    /// 若目标层已关闭，实体将从视图与选择集里消失，这与 CAD 的行为一致。
    /// </summary>
    private void ApplyLayerToSelection()
    {
        if (_applyingStyle) return;
        if (_cbLayerTo.SelectedIndex < 0) return;

        if (_scene == null || _canvas.SelectionCount == 0)
        {
            _statusCursor.Text = "改层：请先选中实体";
            ResetStylePickers();
            return;
        }

        int index = _cbLayerTo.SelectedIndex;
        if (index >= _layerTargetHandles.Count)
        {
            ResetStylePickers();
            return;
        }

        ulong handle = _layerTargetHandles[index];
        string layerName = _scene.LayerNameOf(handle);

        var unit = new LayerEditUnit(handle, layerName);
        int locked = 0;
        foreach (var e in _canvas.SelectedEntities)
        {
            if (!_scene.IsEditable(e)) { locked++; continue; }
            unit.Record(e);
        }

        // 以 unit.Affected 驱动改动，保证记录与改动一一对应
        foreach (var e in unit.Affected)
            _scene.MoveEntityToLayer(e, handle);

        if (unit.Affected.Count > 0)
        {
            _editHistory.Push(unit);
            _scene.RefreshVisibility();

            foreach (var e in unit.Affected) UpdateListRow(e);

            // 落到已关闭图层上的实体必须离开选择集，否则还能改看不见的东西
            var keep = new List<DwgEntity>();
            foreach (var e in _canvas.SelectedEntities)
                if (!_scene.IsLayerHidden(e.LayerHandle))
                    keep.Add(e);
            if (keep.Count != _canvas.SelectionCount)
                _canvas.SelectEntities(keep, false);

            _canvas.InvalidateRender();
            RefreshProperties();
            UpdateLayerButtonStates();
            UpdateEditMenuState();
        }

        _statusCursor.Text = unit.Affected.Count > 0
            ? $"已把 {unit.Affected.Count} 个实体移到「{layerName}」（可 Ctrl+Z 撤销，仅本次会话不写入 DWG）" + LockedNote(locked)
            : locked > 0 ? $"图层未变化；{locked} 个在锁定层，已跳过" : "图层未变化";
        ResetStylePickers();
    }

    /// <summary>锁定层跳过的统一回显。AutoCAD 原文是 "n was on a locked layer"。</summary>
    private static string LockedNote(int n) => n > 0 ? $"；跳过 {n} 个（锁定层）" : "";

    /// <summary>把两个下拉复位到未选状态；期间抑制 SelectedIndexChanged 重复触发。</summary>
    private void ResetStylePickers()
    {
        _applyingStyle = true;
        try
        {
            _cbColor.SelectedIndex = -1;
            _cbLayerTo.SelectedIndex = -1;
        }
        finally
        {
            _applyingStyle = false;
        }
    }

    private void PromptOpen()
    {
        using var dlg = new OpenFileDialog
        {
            Title = "打开 DWG",
            Filter = "DWG 图纸 (*.dwg)|*.dwg|所有文件 (*.*)|*.*",
            CheckFileExists = true
        };
        if (dlg.ShowDialog(this) == DialogResult.OK) OpenFile(dlg.FileName);
    }

    private void OpenFile(string path)
    {
        Cursor = Cursors.WaitCursor;
        try
        {
            var scene = DwgScene.Load(path);
            ResetEditHistory(); // 旧图的实体引用不能留到新图
            _statusCoords.Text = CoordPlaceholder; // 旧图坐标读数同样要清，否则新图还没动鼠标就显示着上一张图的坐标
            _scene = scene;
            _canvas.SetScene(scene);
            RefreshEntityList();
            RebuildLayerBar();
            RefreshProperties();
            RefreshStatus();
            Text = $"DwgParser 查看器 — {scene.DisplayName}";
        }
        catch (Exception ex)
        {
            MessageBox.Show(this, "打开失败：\n" + ex.Message, "错误",
                            MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
        finally
        {
            Cursor = Cursors.Default;
        }
    }


    private void RefreshEntityList()
    {
        _syncingList = true;
        try
        {
            _entityList.BeginUpdate();
            _entityList.Items.Clear();
            if (_scene != null)
            {
                var all = _scene.AllEntities;
                int n = Math.Min(all.Count, MaxListRows);
                var items = new ListViewItem[n];
                for (int i = 0; i < n; i++)
                {
                    var e = all[i];
                    items[i] = new ListViewItem(new[]
                    {
                        $"0x{e.Handle:X6}",
                        e.Kind.ToString(),
                        _scene.LayerNameOf(e.LayerHandle),
                        e.ColorIndex.ToString()
                    });
                }
                _entityList.Items.AddRange(items);
            }
        }
        finally
        {
            _entityList.EndUpdate();
            _syncingList = false;
        }
        SyncListSelection();
    }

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
            _rows = new List<PropRow>();
            _propHeader.Text = $"已选 {selection.Count} 个实体 —— 多选为只读摘要，单击单个实体可编辑属性";
            int shown = 0;
            foreach (var multi in selection)
            {
                if (shown >= MaxMultiSummaryRows) break;
                int idx = _propGrid.Rows.Add($"{multi.Kind}  0x{multi.Handle:X6}",
                    $"{_scene.LayerNameOf(multi.LayerHandle)}  色{multi.ColorIndex}"
                    + (_scene.IsEditable(multi) ? "" : "  锁定"));
                _propGrid.Rows[idx].Cells[1].ReadOnly = true;
                shown++;
            }
            if (selection.Count > shown)
            {
                int extra = _propGrid.Rows.Add("…", $"另有 {selection.Count - shown} 个未列出");
                _propGrid.Rows[extra].Cells[1].ReadOnly = true;
            }
            return;
        }

        var e = selection[^1];
        _rows = EntityInspector.Build(e, _scene);
        bool locked = !_scene.IsEditable(e);
        _propHeader.Text = locked
            ? $"{e.Kind}  句柄 0x{e.Handle:X}  —— 锁定层：可参照，不可编辑"
            : $"{e.Kind}  句柄 0x{e.Handle:X}  —— 改值后视图立即重绘";
        foreach (var row in _rows)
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

    private void RefreshStatus()
    {
        if (_scene == null)
        {
            _statusFile.Text = "未载入图纸";
            return;
        }
        int hidden = 0, frozen = 0;
        foreach (var layer in _scene.Layers)
        {
            if (_scene.IsLayerHidden(layer.Handle)) hidden++;
            if (_scene.IsLayerFrozen(layer.Handle)) frozen++;
        }

        string filter = _activeLayer is { } only ? $"  只看图层「{_scene.LayerNameOf(only)}」" : "";
        string diag = _scene.Document.Diagnostics.Count > 0
            ? $"  诊断 {_scene.Document.Diagnostics.Count} 条" : "";
        string selected = _canvas.SelectionCount > 0 ? $"  已选 {_canvas.SelectionCount}" : "";
        _statusFile.Text = $"{Exporters.Describe(_scene)}  实体 {_scene.VisibleEntities.Count}/{_scene.AllEntities.Count}"
            + (hidden > 0 ? $"  关闭图层 {hidden}" : "")
            + (frozen > 0 ? $"  冻结图层 {frozen}" : "")
            + filter + diag + selected;
        _statusView.Text = _canvas.View.Describe();
    }

    private void OnSelectionChanged()
    {
        SyncListSelection();
        RefreshProperties();
        RefreshStatus();
    }

    private void SyncListSelection()
    {
        if (_syncingList || _scene == null) return;
        var sel = _canvas.SelectedEntities;
        _syncingList = true;
        try
        {
            _entityList.SelectedItems.Clear();
            if (sel.Count == 0) return;

            var items = _entityList.Items;
            int synced = 0;
            foreach (var entity in sel)
            {
                int idx = _scene.IndexOfEntity(entity);
                if (idx >= 0 && idx < items.Count)
                {
                    items[idx].Selected = true;
                    if (synced == 0) items[idx].EnsureVisible();
                    synced++;
                }
                // 大框选（上万实体）不做全量回填，前若干项足以提示用户
                if (synced >= MaxListSelectionSync) break;
            }
        }
        finally
        {
            _syncingList = false;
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
        var cell = _propGrid.Rows[rowIndex].Cells[1];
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

    private void ApplyEdit(int rowIndex, PropRow row, string text)
    {
        if (_scene == null || row.Apply is null) return;
        var entity = _canvas.Selected;
        if (entity == null) return;

        // 兜底：单元格 ReadOnly 只是 UI 层，粘贴/程序化赋值可以绕过；以图层状态为准
        if (!_scene.IsEditable(entity))
        {
            _statusCursor.Text = $"「{row.Name}」未修改：所在图层已锁定";
            RefreshProperties();
            return;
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

        RefreshProperties();
        UpdateListRow(entity);
        if (error == null)
        {
            _canvas.InvalidateRender();
            RefreshStatus();
        }
    }

    private void UpdateListRow(DwgEntity entity)
    {
        if (_scene == null) return;
        int idx = _scene.IndexOfEntity(entity);
        if (idx < 0 || idx >= _entityList.Items.Count) return;
        var item = _entityList.Items[idx];
        if (item.SubItems.Count < 4) return;
        item.SubItems[1].Text = entity.Kind.ToString();
        item.SubItems[2].Text = _scene.LayerNameOf(entity.LayerHandle);
        item.SubItems[3].Text = entity.ColorIndex.ToString();
    }


    private void SetDark(bool dark)
    {
        if (_canvas.DarkBackground == dark) return;
        _canvas.DarkBackground = dark;
        _miDark.Checked = dark;
        _btnDark.Checked = dark;
    }

    /// <summary>
    /// 设置锁定层淡显百分比（LAYLOCKFADECTL，AutoCAD 有效 0-90，0 = 不淡化）。
    /// 只改渲染参数、不动场景数据，一次重绘即生效——锁定对象仍在原层、仍可选、仍可捕捉。
    /// </summary>
    private void SetLockFade(int pct)
    {
        pct = Math.Clamp(pct, 0, 90);
        if (_canvas.Surface.LockFadePercent == pct)
        {
            UpdateLockFadeChecks();
            return;
        }

        _canvas.Surface.LockFadePercent = pct;
        UpdateLockFadeChecks();
        _canvas.InvalidateRender();
        _statusCursor.Text = pct == 0
            ? "锁定层淡显：关闭（LAYLOCKFADECTL = 0）"
            : $"锁定层淡显：{pct}%（LAYLOCKFADECTL = {pct}）";
    }

    private void PromptExport(string kind)
    {
        if (_scene == null) { WarnNoScene(); return; }
        using var dlg = new SaveFileDialog
        {
            Title = "导出 " + kind.ToUpperInvariant(),
            Filter = kind switch
            {
                "png" => "PNG 图片 (*.png)|*.png",
                "svg" => "SVG 矢量图 (*.svg)|*.svg",
                _ => "JSON (*.json)|*.json"
            },
            FileName = Path.GetFileNameWithoutExtension(_scene.DisplayName) + "." + kind
        };
        if (dlg.ShowDialog(this) != DialogResult.OK) return;

        Cursor = Cursors.WaitCursor;
        try
        {
            switch (kind)
            {
                case "png":
                    Exporters.SavePng(_scene, dlg.FileName, 2048, 2048,
                                      _canvas.Surface.LineThickness, _canvas.DarkBackground);
                    break;
                case "svg":
                    Exporters.SaveSvg(_scene, dlg.FileName, _canvas.DarkBackground);
                    break;
                default:
                    Exporters.SaveJson(_scene, dlg.FileName);
                    break;
            }
            MessageBox.Show(this, "已导出：\n" + dlg.FileName, "导出完成",
                            MessageBoxButtons.OK, MessageBoxIcon.Information);
        }
        catch (Exception ex)
        {
            MessageBox.Show(this, "导出失败：\n" + ex.Message, "错误",
                            MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
        finally
        {
            Cursor = Cursors.Default;
        }
    }

    private void PromptSaveAsDwg()
    {
        if (_scene == null) { WarnNoScene(); return; }

        var answer = MessageBox.Show(this,
            "另存为 DWG 走的是本仓写侧**帧级位切片搬运**（同版本重建对象流 / 跨版本按类型手术）。\n\n"
            + "属性面板里**只有属性块（ATTRIB）的「文本 / 标记」两行会写进这个文件**"
            + "（走 DwgAttributeEditor 的值级改写）；其余改动（颜色、图层、几何、普通文字…）"
            + "**不会**落盘 —— 写侧不是通用的「模型 → 字节」重编码。\n\n是否继续？",
            "另存为 DWG", MessageBoxButtons.OKCancel, MessageBoxIcon.Information);
        if (answer != DialogResult.OK) return;

        using var versionDlg = new VersionPickDialog(_scene.Document.Version);
        if (versionDlg.ShowDialog(this) != DialogResult.OK) return;

        using var dlg = new SaveFileDialog
        {
            Title = "另存为 DWG",
            Filter = "DWG 图纸 (*.dwg)|*.dwg",
            FileName = Path.GetFileNameWithoutExtension(_scene.DisplayName)
                       + "_" + versionDlg.Selected.GetVersionName() + ".dwg"
        };
        if (dlg.ShowDialog(this) != DialogResult.OK) return;

        Cursor = Cursors.WaitCursor;
        try
        {
            Exporters.SaveDwg(_scene, dlg.FileName, versionDlg.Selected);
            var unapplied = DwgAttributeEditor.UnappliedEdits;
            string tail = unapplied.Count > 0
                ? $"\n\n注意：{unapplied.Count} 枚属性改动**未能写进产物**（句柄 "
                  + string.Join(", ", unapplied.Select(h => $"0x{h:X}"))
                  + "）—— 该帧的形制不在本手实证面内。"
                : "";
            MessageBox.Show(this, "已保存：\n" + dlg.FileName + tail, "另存为 DWG",
                            MessageBoxButtons.OK,
                            unapplied.Count > 0 ? MessageBoxIcon.Warning : MessageBoxIcon.Information);
            DwgAttributeEditor.ClearEdits();
        }
        catch (Exception ex)
        {
            MessageBox.Show(this, "保存失败：\n" + ex.Message, "错误",
                            MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
        finally
        {
            Cursor = Cursors.Default;
        }
    }

    private void WarnNoScene()
        => MessageBox.Show(this, "请先打开一张 DWG。", "提示",
                           MessageBoxButtons.OK, MessageBoxIcon.Information);

    private void ShowAbout()
        => MessageBox.Show(this,
            "DwgParser 查看器\n\n"
            + "自研 DWG 解析库的桌面外壳：打开 → 渲染显示 → 点选实体 → 改属性（即时重绘）→ 导出。\n"
            + "解析用 DwgParser.Core，渲染用 DwgParser.Rendering（与 CLI 的 PNG/SVG 同一条链）。\n\n"
            + "属性改动只作用于内存模型，不回写 DWG 字节（写侧是帧级搬运，非模型重编码）。",
            "关于", MessageBoxButtons.OK, MessageBoxIcon.Information);
}
