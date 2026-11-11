// AI生成
namespace DwgParser.WinForms;

internal sealed partial class MainForm
{
    private MenuStrip _menu = null!;
    private ToolStripMenuItem _miUndo = null!;
    private ToolStripMenuItem _miRedo = null!;
    private ToolStrip _toolbar = null!;
    private StatusStrip _status = null!;
    private ToolStripMenuItem _miDark = null!;
    private ToolStripMenuItem _miLockFade = null!;
    private ToolStripButton _btnDark = null!;
    private ToolStripButton _btnCrosshair = null!;
    private ToolStripButton _btnMeasure = null!;
    private ToolStripButton _btnSnap = null!;
    private ToolStripButton _btnArea = null!;
    private ToolStripComboBox _cbColor = null!;
    private ToolStripComboBox _cbLayerTo = null!;
    private ToolStripButton _btnHistory = null!;
    private ToolStripStatusLabel _statusCoords = null!;
    private readonly List<ulong> _layerTargetHandles = new();

    /// <summary>下拉项文案；索引 0 = ByLayer(256)，其余索引即 ACI 序号。</summary>
    private static readonly string[] ColorChoiceLabels =
    {
        "ByLayer", "1 红", "2 黄", "3 绿", "4 青", "5 蓝",
        "6 洋红", "7 白", "8 灰", "9 浅灰"
    };
    private ToolStripComboBox _cbThickness = null!;
    private SplitContainer _splitOuter = null!;
    private SplitContainer _splitInner = null!;
    private Panel _propPanel = null!;
    private Panel _layerBar = null!;
    private Button _btnAllLayers = null!;
    private FlowLayoutPanel _layerFlow = null!;
    private readonly ToolTip _layerTip = new();

    private void BuildUi()
    {
        SuspendLayout();

        Text = "DwgParser 查看器";
        StartPosition = FormStartPosition.CenterScreen;
        ClientSize = new Size(1360, 860);
        MinimumSize = new Size(900, 600);
        AllowDrop = true;
        KeyPreview = true;

        _canvas.Dock = DockStyle.Fill;

        _entityList.Dock = DockStyle.Fill;
        _entityList.View = View.Details;
        _entityList.FullRowSelect = true;
        _entityList.MultiSelect = true;
        _entityList.HideSelection = false;
        _entityList.Columns.Add("句柄", 90);
        _entityList.Columns.Add("类型", 110);
        _entityList.Columns.Add("图层", 160);
        _entityList.Columns.Add("色", 40);

        _propHeader.Dock = DockStyle.Top;
        _propHeader.Height = 30;
        _propHeader.TextAlign = ContentAlignment.MiddleLeft;
        _propHeader.Padding = new Padding(8, 0, 0, 0);
        _propHeader.Text = "未选中实体";

        _propGrid.Dock = DockStyle.Fill;
        _propGrid.AllowUserToAddRows = false;
        _propGrid.AllowUserToDeleteRows = false;
        _propGrid.AllowUserToResizeRows = false;
        _propGrid.RowHeadersVisible = false;
        _propGrid.EditMode = DataGridViewEditMode.EditOnEnter;
        _propGrid.SelectionMode = DataGridViewSelectionMode.CellSelect;
        _propGrid.AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode.Fill;
        _propGrid.Columns.Add(new DataGridViewTextBoxColumn
        {
            Name = "name",
            HeaderText = "属性",
            ReadOnly = true,
            FillWeight = 40
        });
        _propGrid.Columns.Add(new DataGridViewTextBoxColumn
        {
            Name = "value",
            HeaderText = "值",
            FillWeight = 60
        });

        _propPanel = new Panel { Dock = DockStyle.Fill };
        _propPanel.Controls.Add(_propGrid);
        _propPanel.Controls.Add(_propHeader);

        BuildLayerBar();

        _splitInner = new SplitContainer
        {
            Dock = DockStyle.Fill,
            Orientation = Orientation.Vertical,
            FixedPanel = FixedPanel.Panel2
        };
        _splitInner.Panel1.Controls.Add(_canvas);
        _splitInner.Panel1.Controls.Add(_layerBar);
        _splitInner.Panel2.Controls.Add(_propPanel);

        _splitOuter = new SplitContainer
        {
            Dock = DockStyle.Fill,
            Orientation = Orientation.Vertical,
            FixedPanel = FixedPanel.Panel1
        };
        _splitOuter.Panel1.Controls.Add(_entityList);
        _splitOuter.Panel2.Controls.Add(_splitInner);

        BuildMenu();
        BuildToolbar();
        BuildStatus();
        BuildCommandBar();

        Controls.Add(_splitOuter);
        Controls.Add(_cmdBar);
        Controls.Add(_status);
        Controls.Add(_toolbar);
        Controls.Add(_menu);
        MainMenuStrip = _menu;

        ResumeLayout(true);
    }

    private void BuildMenu()
    {
        _menu = new MenuStrip();

        var file = new ToolStripMenuItem("文件(&F)");
        file.DropDownItems.Add(Item("打开图纸…", Keys.Control | Keys.O, (_, _) => PromptOpen()));
        file.DropDownItems.Add(new ToolStripSeparator());
        file.DropDownItems.Add(Item("导出 PNG…", Keys.None, (_, _) => PromptExport("png")));
        file.DropDownItems.Add(Item("导出 SVG…", Keys.None, (_, _) => PromptExport("svg")));
        file.DropDownItems.Add(Item("导出 JSON…", Keys.None, (_, _) => PromptExport("json")));
        file.DropDownItems.Add(new ToolStripSeparator());
        file.DropDownItems.Add(Item("另存为 DWG…（属性块文本/标记会落盘，其余改动仅本会话）", Keys.None,
            (_, _) => PromptSaveAsDwg()));
        file.DropDownItems.Add(new ToolStripSeparator());
        file.DropDownItems.Add(Item("退出", Keys.Alt | Keys.F4, (_, _) => Close()));

        // 快捷键只由 ProcessCmdKey 派发，这里仅作显示，避免菜单与窗体双路径重复触发
        _miUndo = new ToolStripMenuItem("撤销") { ShortcutKeyDisplayString = "Ctrl+Z", Enabled = false };
        _miUndo.Click += (_, _) => UndoEdit();
        _miRedo = new ToolStripMenuItem("重做") { ShortcutKeyDisplayString = "Ctrl+Y", Enabled = false };
        _miRedo.Click += (_, _) => RedoEdit();

        var edit = new ToolStripMenuItem("编辑(&E)");
        edit.DropDownItems.Add(_miUndo);
        edit.DropDownItems.Add(_miRedo);

        // 快捷键只由 ProcessCmdKey 派发（这里只显示 "Del"），避免菜单与窗体双路径重复触发
        var erase = new ToolStripMenuItem("删除选中对象") { ShortcutKeyDisplayString = "Del" };
        erase.Click += (_, _) => EraseSelection();

        // 同理：M/CO 只由命令栏/ProcessCmdKey 派发，菜单项仅作可发现入口
        var move = new ToolStripMenuItem("移动选中对象") { ShortcutKeyDisplayString = "M" };
        move.Click += (_, _) => BeginMove();
        var copy = new ToolStripMenuItem("复制选中对象") { ShortcutKeyDisplayString = "CO" };
        copy.Click += (_, _) => BeginCopy();
        var rotate = new ToolStripMenuItem("旋转选中对象") { ShortcutKeyDisplayString = "RO" };
        rotate.Click += (_, _) => BeginRotate();
        var scale = new ToolStripMenuItem("缩放选中对象") { ShortcutKeyDisplayString = "SC" };
        scale.Click += (_, _) => BeginScale();
        var offset = new ToolStripMenuItem("偏移选中对象") { ShortcutKeyDisplayString = "O" };
        offset.Click += (_, _) => BeginOffset();
        var mirror = new ToolStripMenuItem("镜像选中对象") { ShortcutKeyDisplayString = "MI" };
        mirror.Click += (_, _) => BeginMirror();
        var array = new ToolStripMenuItem("矩形阵列…") { ShortcutKeyDisplayString = "AR" };
        array.Click += (_, _) => BeginArray();
        var polarArray = new ToolStripMenuItem("环形阵列…") { ShortcutKeyDisplayString = "ARP" };
        polarArray.Click += (_, _) => BeginPolarArray();
        var chamfer = new ToolStripMenuItem("倒角…") { ShortcutKeyDisplayString = "CHA" };
        chamfer.Click += (_, _) => BeginChamfer();
        var fillet = new ToolStripMenuItem("圆角…") { ShortcutKeyDisplayString = "F" };
        fillet.Click += (_, _) => BeginFillet();
        var join = new ToolStripMenuItem("合并选中对象") { ShortcutKeyDisplayString = "J" };
        join.Click += (_, _) => BeginJoin();
        var breakItem = new ToolStripMenuItem("打断…") { ShortcutKeyDisplayString = "BR" };
        breakItem.Click += (_, _) => BeginBreak();
        var extendItem = new ToolStripMenuItem("延伸…") { ShortcutKeyDisplayString = "EX" };
        extendItem.Click += (_, _) => BeginExtend();
        var stretchItem = new ToolStripMenuItem("拉伸…") { ShortcutKeyDisplayString = "S" };
        stretchItem.Click += (_, _) => BeginStretch();
        var trimItem = new ToolStripMenuItem("修剪…") { ShortcutKeyDisplayString = "TR" };
        trimItem.Click += (_, _) => BeginTrim();

        edit.DropDownOpening += (_, _) =>
        {
            bool has = _canvas.SelectionCount > 0;
            erase.Enabled = has;
            move.Enabled = has;
            copy.Enabled = has;
            rotate.Enabled = has;
            scale.Enabled = has;
            offset.Enabled = has;
            mirror.Enabled = has;
            array.Enabled = has;
            polarArray.Enabled = has;
            chamfer.Enabled = has;
            fillet.Enabled = has;
            join.Enabled = _canvas.SelectionCount >= 2;
            breakItem.Enabled = has;
            extendItem.Enabled = has;
            stretchItem.Enabled = has;
            trimItem.Enabled = has;
        };
        edit.DropDownItems.Add(new ToolStripSeparator());
        edit.DropDownItems.Add(move);
        edit.DropDownItems.Add(copy);
        edit.DropDownItems.Add(rotate);
        edit.DropDownItems.Add(scale);
        edit.DropDownItems.Add(offset);
        edit.DropDownItems.Add(mirror);
        edit.DropDownItems.Add(array);
        edit.DropDownItems.Add(polarArray);
        edit.DropDownItems.Add(chamfer);
        edit.DropDownItems.Add(fillet);
        edit.DropDownItems.Add(join);
        edit.DropDownItems.Add(breakItem);
        edit.DropDownItems.Add(extendItem);
        edit.DropDownItems.Add(stretchItem);
        edit.DropDownItems.Add(trimItem);
        edit.DropDownItems.Add(erase);

        var draw = new ToolStripMenuItem("绘图(&D)");
        draw.DropDownItems.Add(Item("直线", Keys.None, (_, _) => BeginDraw(DrawKind.Line)));
        draw.DropDownItems.Add(Item("矩形", Keys.None, (_, _) => BeginDraw(DrawKind.Rect)));
        draw.DropDownItems.Add(Item("多段线", Keys.None, (_, _) => BeginDraw(DrawKind.Pline)));
        draw.DropDownItems.Add(Item("圆", Keys.None, (_, _) => BeginDraw(DrawKind.Circle)));
        draw.DropDownItems.Add(Item("圆弧（三点）", Keys.None, (_, _) => BeginDraw(DrawKind.Arc)));

        var view = new ToolStripMenuItem("视图(&V)");
        view.DropDownItems.Add(Item("适应窗口", Keys.Control | Keys.D0, (_, _) => _canvas.FitToDrawing()));
        view.DropDownItems.Add(Item("放大", Keys.Control | Keys.Oemplus, (_, _) => _canvas.ZoomBy(1.25)));
        view.DropDownItems.Add(Item("缩小", Keys.Control | Keys.OemMinus, (_, _) => _canvas.ZoomBy(1 / 1.25)));
        view.DropDownItems.Add(Item("缩放到选中实体", Keys.Control | Keys.D1, (_, _) => _canvas.ZoomToSelection()));
        view.DropDownItems.Add(Item("上一视图", Keys.Control | Keys.Shift | Keys.Z, (_, _) => _canvas.ZoomPrevious()));
        view.DropDownItems.Add(new ToolStripSeparator());
        _miDark = new ToolStripMenuItem("深底（黑底白线）") { CheckOnClick = true };
        _miDark.CheckedChanged += (_, _) => SetDark(_miDark.Checked);
        view.DropDownItems.Add(_miDark);

        // LAYLOCKFADECTL：AutoCAD 用命令行变量改，这里落成四档互斥勾选
        _miLockFade = new ToolStripMenuItem("锁定层淡显");
        foreach (int pct in LockFadeLevels)
        {
            int level = pct;
            var item = new ToolStripMenuItem(level == 0 ? "不淡化" : $"{level}%") { Tag = level };
            item.Click += (_, _) => SetLockFade(level);
            _miLockFade.DropDownItems.Add(item);
        }
        view.DropDownItems.Add(_miLockFade);
        UpdateLockFadeChecks();

        var help = new ToolStripMenuItem("帮助(&H)");
        help.DropDownItems.Add(Item("关于", Keys.None, (_, _) => ShowAbout()));

        _menu.Items.Add(file);
        _menu.Items.Add(edit);
        _menu.Items.Add(view);
        _menu.Items.Add(help);
    }

    private void BuildToolbar()
    {
        _toolbar = new ToolStrip { GripStyle = ToolStripGripStyle.Hidden };

        _toolbar.Items.Add(ToolButton("打开", (_, _) => PromptOpen()));
        _toolbar.Items.Add(new ToolStripSeparator());
        _toolbar.Items.Add(ToolButton("适应窗口", (_, _) => _canvas.FitToDrawing()));
        _toolbar.Items.Add(ToolButton("缩小", (_, _) => _canvas.ZoomBy(1 / 1.25)));
        _toolbar.Items.Add(ToolButton("放大", (_, _) => _canvas.ZoomBy(1.25)));
        _toolbar.Items.Add(ToolButton("缩放到选中", (_, _) => _canvas.ZoomToSelection()));
        _toolbar.Items.Add(ToolButton("上一视图", (_, _) => _canvas.ZoomPrevious()));
        _toolbar.Items.Add(new ToolStripSeparator());

        _btnDark = new ToolStripButton("深底") { CheckOnClick = true, DisplayStyle = ToolStripItemDisplayStyle.Text };
        _btnDark.CheckedChanged += (_, _) => SetDark(_btnDark.Checked);
        _toolbar.Items.Add(_btnDark);

        _btnCrosshair = new ToolStripButton("十字")
        {
            CheckOnClick = true,
            Checked = true,
            DisplayStyle = ToolStripItemDisplayStyle.Text,
            ToolTipText = "十字光标 + 拾取靶框（AutoCAD CROSSHAIR / APERTURE）"
        };
        _btnCrosshair.CheckedChanged += (_, _) => _canvas.CrosshairEnabled = _btnCrosshair.Checked;
        _toolbar.Items.Add(_btnCrosshair);

        _toolbar.Items.Add(new ToolStripSeparator());

        _btnMeasure = new ToolStripButton("测距")
        {
            CheckOnClick = true,
            DisplayStyle = ToolStripItemDisplayStyle.Text,
            ToolTipText = "两点测距（AutoCAD DIST）：左键取两点，第三次点击重新开始，Esc 退出"
        };
        _btnMeasure.CheckedChanged += (_, _) =>
        {
            if (_btnMeasure.Checked)
            {
                // 测距与平移/旋转互斥：三者都靠左键取点，同开会让点击落到先注册的那一个
                _canvas.RotateActive = false;
                _canvas.MoveActive = false;
            }
            _canvas.MeasureActive = _btnMeasure.Checked;
            _statusCursor.Text = _btnMeasure.Checked
                ? "测距：指定第一点（Esc 退出）"
                : "";
        };
        _toolbar.Items.Add(_btnMeasure);

        _btnSnap = new ToolStripButton("捕捉")
        {
            CheckOnClick = true,
            Checked = true,
            DisplayStyle = ToolStripItemDisplayStyle.Text,
            ToolTipText = "对象捕捉 OSNAP（F3）：端点/交点/中点/圆心/象限点/垂足/切点（垂足与切点需先取一点）"
        };
        _btnSnap.CheckedChanged += (_, _) => _canvas.SnapEnabled = _btnSnap.Checked;
        _toolbar.Items.Add(_btnSnap);

        _btnArea = new ToolStripButton("面积")
        {
            DisplayStyle = ToolStripItemDisplayStyle.Text,
            ToolTipText = "计算选中实体的面积/周长（AutoCAD AREA 选择对象）：圆、闭合多段线、样条、实体填充"
        };
        _btnArea.Click += (_, _) => ShowAreaOfSelection();
        _toolbar.Items.Add(_btnArea);

        _toolbar.Items.Add(new ToolStripSeparator());
        _toolbar.Items.Add(new ToolStripLabel("色"));
        _cbColor = new ToolStripComboBox
        {
            DropDownStyle = ComboBoxStyle.DropDownList,
            Width = 92,
            ToolTipText = "把选中实体改为所选 ACI 颜色（仅本次会话，不写入 DWG）"
        };
        _cbColor.Items.AddRange(ColorChoiceLabels);
        _cbColor.SelectedIndex = -1;
        _cbColor.SelectedIndexChanged += (_, _) => ApplyColorToSelection();
        _toolbar.Items.Add(_cbColor);

        _toolbar.Items.Add(new ToolStripLabel("层"));
        _cbLayerTo = new ToolStripComboBox
        {
            DropDownStyle = ComboBoxStyle.DropDownList,
            Width = 132,
            ToolTipText = "把选中实体移到所选图层（仅本次会话，不写入 DWG）"
        };
        _cbLayerTo.SelectedIndex = -1;
        _cbLayerTo.SelectedIndexChanged += (_, _) => ApplyLayerToSelection();
        _toolbar.Items.Add(_cbLayerTo);

        _toolbar.Items.Add(new ToolStripSeparator());
        _btnHistory = ToolButton("历史", (_, _) => ShowEditHistoryMenu());
        _btnHistory.ToolTipText = "编辑历史：列出可撤销/可重做的操作，点第 N 项回退或前进 N 步";
        _toolbar.Items.Add(_btnHistory);

        _toolbar.Items.Add(new ToolStripLabel("线宽"));
        _cbThickness = new ToolStripComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Width = 56 };
        _cbThickness.Items.AddRange(new object[] { "1", "2", "3", "4" });
        _cbThickness.SelectedIndex = 0;
        _cbThickness.SelectedIndexChanged += (_, _) =>
        {
            if (_cbThickness.SelectedIndex < 0) return;
            _canvas.Surface.LineThickness = _cbThickness.SelectedIndex + 1;
            _canvas.InvalidateRender();
        };
        _toolbar.Items.Add(_cbThickness);
    }

    private void BuildStatus()
    {
        _status = new StatusStrip();
        _statusFile.Spring = true;
        _statusFile.TextAlign = ContentAlignment.MiddleLeft;

        // 固定宽度：坐标数字位数会变，不定宽的话状态栏每次都得重新布局，视觉上在跳
        _statusCoords.AutoSize = false;
        _statusCoords.Width = 190;
        _statusCoords.TextAlign = ContentAlignment.MiddleLeft;
        _statusCoords.Text = CoordPlaceholder;
        _statusCoords.ToolTipText = "光标处的图纸坐标（X, Y），与 AutoCAD 状态栏同义";

        _statusCursor.AutoSize = true;
        _statusView.AutoSize = true;
        _status.Items.Add(_statusFile);
        _status.Items.Add(_statusCoords);
        _status.Items.Add(_statusCursor);
        _status.Items.Add(_statusView);
    }

    /// <summary>锁定层淡显的可选档位（%）。0 = 不淡化，对应 LAYLOCKFADECTL 的 0-90 语义。</summary>
    private static readonly int[] LockFadeLevels = { 0, 25, 50, 75 };

    /// <summary>按当前渲染参数刷新四档勾选。AutoCAD 用变量表达该状态，这里用互斥勾选。</summary>
    private void UpdateLockFadeChecks()
    {
        if (_miLockFade is null) return;
        int pct = _canvas?.Surface?.LockFadePercent ?? 50;
        foreach (ToolStripItem it in _miLockFade.DropDownItems)
            if (it is ToolStripMenuItem mi)
                mi.Checked = mi.Tag is int level && level == pct;
    }

    private static ToolStripMenuItem Item(string text, Keys shortcut, EventHandler onClick)
    {
        var item = new ToolStripMenuItem(text);
        if (shortcut != Keys.None) item.ShortcutKeys = shortcut;
        item.Click += onClick;
        return item;
    }

    private static ToolStripButton ToolButton(string text, EventHandler onClick)
    {
        var b = new ToolStripButton(text) { DisplayStyle = ToolStripItemDisplayStyle.Text };
        b.Click += onClick;
        return b;
    }
}
