// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 命令行面板（AutoCAD 底部「命令:」的等价入口）。
/// 前端此前所有动作都靠菜单/工具栏/右键，熟练用户无处敲命令；
/// 这里把已有能力收进一张别名表，命令只做「分派」，不重复实现动作本身。
/// </summary>
internal sealed partial class MainForm
{
    private Panel _cmdBar = null!;
    private TextBox _cmdBox = null!;
    private readonly List<string> _cmdHistory = new();

    /// <summary>历史游标：等于 Count 表示停在「新输入」这一格，而非某条旧命令。</summary>
    private int _cmdHistoryCursor;
    private string _cmdDraft = "";

    private const int MaxCommandHistory = 50;

    private const string CommandHelpText =
        "命令: Z/ZE 适应窗口 · ZS 缩放到选中 · U 撤销 · REDO 重做 · ERASE 删除 · MOVE 移动 · COPY 复制 · "
        + "RO 旋转 · SC 缩放 · O 偏移 · MI 镜像 · AR 矩形阵列 · ARP 环形阵列 · CHA 倒角 · F 圆角 · J 合并 · BR 打断 · TR 修剪 · EX 延伸 · S 拉伸 · "
        + "L 直线 · RE 矩形 · PL 多段线 · C 圆 · A 三点弧 · DLI 线性标注 · ALL 全选 · AREA 面积 · "
        + "LAYISO 隔离 · LAYOFF 关闭 · LAYON 打开 · LAYFRZ 冻结 · LAYTHW 解冻 · "
        + "LAYLCK 锁定 · LAYULK 解锁 · FADE n 淡显 · OSNAP 捕捉 · DARK 深底 · "
        + "CROSSHAIR 十字 · GRIPS 夹点 · HISTORY 历史 · ? 帮助";

    private void BuildCommandBar()
    {
        _cmdBar = new Panel
        {
            Dock = DockStyle.Bottom,
            Height = 28,
            Padding = new Padding(4, 2, 4, 2),
            BackColor = SystemColors.Control
        };

        var prompt = new Label
        {
            Text = "命令:",
            Dock = DockStyle.Left,
            Width = 42,
            TextAlign = ContentAlignment.MiddleLeft
        };

        _cmdBox = new TextBox
        {
            Dock = DockStyle.Fill,
            BorderStyle = BorderStyle.FixedSingle,
            PlaceholderText = "输入命令后回车，如 Z / LAYISO / ? 查看全部",
            TabStop = true
        };
        _cmdBox.KeyDown += CmdBox_KeyDown;

        _cmdBar.Controls.Add(_cmdBox);
        _cmdBar.Controls.Add(prompt);
        _cmdBar.Click += (_, _) => _cmdBox.Focus();
    }

    /// <summary>
    /// 全局快捷键：F3 对象捕捉（OSNAP）、Ctrl+9 命令行显隐。
    /// 两者都是 AutoCAD 的同名热键；放在命令栏分片里，主窗体只留一行分派。
    /// </summary>
    private bool TryHandleShortcut(Keys keyData)
    {
        switch (keyData)
        {
            case Keys.F3:
                _btnSnap.Checked = !_btnSnap.Checked;
                return true;
            case Keys.Delete:
                EraseSelection();
                return true;
            case Keys.Control | Keys.D9:
                ToggleCommandBar();
                return true;
            default:
                return false;
        }
    }

    /// <summary>Ctrl+9 显示/隐藏命令行，与 AutoCAD 的同名热键对应。</summary>
    private void ToggleCommandBar()
    {
        bool show = !_cmdBar.Visible;
        _cmdBar.Visible = show;
        if (show)
        {
            _cmdBox.Focus();
            Echo("命令行：已显示（Ctrl+9 隐藏）");
        }
        else
        {
            _canvas.Focus();
            Echo("命令行：已隐藏（Ctrl+9 显示）");
        }
    }

    private void CmdBox_KeyDown(object? sender, KeyEventArgs e)
    {
        switch (e.KeyCode)
        {
            case Keys.Enter:
                e.SuppressKeyPress = true;
                ExecuteCommandBox();
                break;
            case Keys.Escape:
                e.SuppressKeyPress = true;
                _cmdBox.Clear();
                _cmdHistoryCursor = _cmdHistory.Count;
                _cmdDraft = "";
                _canvas.Focus();
                break;
            case Keys.Up:
                e.SuppressKeyPress = true;
                BrowseHistory(-1);
                break;
            case Keys.Down:
                e.SuppressKeyPress = true;
                BrowseHistory(1);
                break;
        }
    }

    private void ExecuteCommandBox()
    {
        string text = _cmdBox.Text.Trim();
        _cmdBox.Clear();
        if (text.Length == 0)
        {
            Echo("命令:（空输入）输入 ? 查看可用命令");
            return;
        }

        PushCommandHistory(text);
        // 取点阶段（基点已定、等第二点）优先把数值当作参数：ROTATE 角度 / SCALE 比例 / MOVE 相对位移
        if (TryNumericInput(text)) return;
        RunCommand(text);
    }

    private void PushCommandHistory(string text)
    {
        if (_cmdHistory.Count == 0 || _cmdHistory[^1] != text) _cmdHistory.Add(text);
        if (_cmdHistory.Count > MaxCommandHistory) _cmdHistory.RemoveAt(0);
        _cmdHistoryCursor = _cmdHistory.Count;
        _cmdDraft = "";
    }

    private void BrowseHistory(int delta)
    {
        if (_cmdHistory.Count == 0) return;

        // 从「新输入」格往下翻之前，先把没提交的内容存起来，翻回来还能看到
        if (_cmdHistoryCursor == _cmdHistory.Count && delta < 0) _cmdDraft = _cmdBox.Text;

        int next = Math.Clamp(_cmdHistoryCursor + delta, 0, _cmdHistory.Count);
        _cmdHistoryCursor = next;
        _cmdBox.Text = next == _cmdHistory.Count ? _cmdDraft : _cmdHistory[next];
        _cmdBox.SelectionStart = _cmdBox.Text.Length;
    }

    private void RunCommand(string raw)
    {
        var parts = raw.Split(' ', StringSplitOptions.RemoveEmptyEntries);
        string cmd = parts[0].ToUpperInvariant();
        string arg = parts.Length > 1 ? parts[1] : "";

        switch (cmd)
        {
            case "?":
            case "HELP":
                Echo(CommandHelpText);
                break;

            case "Z":
            case "ZOOM":
            case "ZE":
                if (!RequireScene(cmd)) return;
                _canvas.FitToDrawing();
                Echo("ZOOM：已适应窗口");
                break;

            case "ZS":
                if (!RequireSelection(cmd)) return;
                _canvas.ZoomToSelection();
                Echo($"ZS：已缩放到 {_canvas.SelectionCount} 个选中实体");
                break;

            case "U":
            case "UNDO":
                UndoEdit();
                break;

            case "REDO":
                RedoEdit();
                break;

            case "ALL":
                if (!RequireScene(cmd)) return;
                _canvas.SelectEntities(_scene!.VisibleEntities, false);
                Echo($"ALL：已选中 {_canvas.SelectionCount} 个可见实体");
                break;

            case "AREA":
                ShowAreaOfSelection();
                break;

            case "E":
            case "ERASE":
            case "DEL":
            case "DELETE":
                EraseSelection();
                break;

            case "M":
            case "MOVE":
                BeginMove();
                break;

            case "CO":
            case "CP":
            case "COPY":
                BeginCopy();
                break;

            case "RO":
            case "ROTATE":
                BeginRotate();
                break;

            case "SC":
            case "SCALE":
                BeginScale();
                break;

            case "O":
            case "OFFSET":
                BeginOffset();
                break;

            case "MI":
            case "MIRROR":
                BeginMirror();
                break;

            case "AR":
            case "ARRAY":
                BeginArray();
                break;

            case "ARP":
            case "ARRAYPOLAR":
                BeginPolarArray();
                break;

            case "CHA":
            case "CHAMFER":
                BeginChamfer();
                break;

            case "F":
            case "FILLET":
                BeginFillet();
                break;

            case "J":
            case "JOIN":
                BeginJoin();
                break;

            case "BR":
            case "BREAK":
                BeginBreak();
                break;

            case "TR":
            case "TRIM":
                BeginTrim();
                break;

            case "EX":
            case "EXTEND":
                BeginExtend();
                break;

            case "S":
            case "STRETCH":
                BeginStretch();
                break;

            case "DLI":
            case "DIM":
            case "DIMLINEAR":
                BeginDraw(DrawKind.DimLinear);
                break;

            case "DAL":
            case "DIMALIGNED":
                BeginDraw(DrawKind.DimAligned);
                break;

            case "DRA":
            case "DIMRADIUS":
                BeginRadialDim(diametric: false);
                break;

            case "DDI":
            case "DIMDIAMETER":
                BeginRadialDim(diametric: true);
                break;

            case "DAN":
            case "DIMANGULAR":
                BeginDraw(DrawKind.DimAngular);
                break;

            case "DBL":
            case "DIMBASELINE":
                BeginChainDim(baseline: true);
                break;

            case "DCO":
            case "DIMCONTINUE":
                BeginChainDim(baseline: false);
                break;

            case "DOR":
            case "DIMORDINATE":
                BeginDraw(DrawKind.DimOrdinate);
                break;

            case "DANL":
            case "DIMANGULAR2":
                BeginDraw(DrawKind.DimAngular2);
                break;

            case "L":
            case "LINE":
                BeginDraw(DrawKind.Line);
                break;

            case "C":
            case "CIRCLE":
                BeginDraw(DrawKind.Circle);
                break;

            case "A":
            case "ARC":
                BeginDraw(DrawKind.Arc);
                break;

            case "REC":
            case "RECTANG":
            case "RECTANGLE":
                BeginDraw(DrawKind.Rect);
                break;

            case "PL":
            case "PLINE":
                BeginDraw(DrawKind.Pline);
                break;

            case "LAYISO":
                if (!RequireSelection(cmd)) return;
                IsolateSelectionLayer();
                break;

            case "LAYOFF":
                CmdLayerOff();
                break;

            case "LAYON":
                CmdLayerOn();
                break;

            case "LAYFRZ":
                CmdLayerFreeze();
                break;

            case "LAYTHW":
                ThawAllLayers();
                break;

            case "LAYLCK":
                CmdLayerLock(true);
                break;

            case "LAYULK":
                CmdLayerLock(false);
                break;

            case "FADE":
            case "LAYLOCKFADECTL":
                CmdLockFade(arg);
                break;

            case "OSNAP":
                _btnSnap.Checked = !_btnSnap.Checked;
                Echo(_btnSnap.Checked ? "OSNAP：对象捕捉已开" : "OSNAP：对象捕捉已关");
                break;

            case "DARK":
                SetDark(!_canvas.DarkBackground);
                Echo(_canvas.DarkBackground ? "DARK：已切深底" : "DARK：已切白底");
                break;

            case "CROSSHAIR":
                _btnCrosshair.Checked = !_btnCrosshair.Checked;
                Echo(_btnCrosshair.Checked ? "CROSSHAIR：十字光标已开" : "CROSSHAIR：十字光标已关");
                break;

            case "GRIPS":
                ToggleGrips();
                break;

            case "HISTORY":
                ShowEditHistoryMenu();
                break;

            default:
                Echo($"未知命令「{cmd}」。输入 ? 查看可用命令");
                break;
        }
    }

    private void Echo(string message) => _statusCursor.Text = message;

    private bool RequireScene(string cmd)
    {
        if (_scene != null) return true;
        Echo($"{cmd}：请先打开图纸（Ctrl+O）");
        return false;
    }

    private bool RequireSelection(string cmd)
    {
        if (!RequireScene(cmd)) return false;
        if (_canvas.SelectionCount > 0) return true;
        Echo($"{cmd}：请先选择对象");
        return false;
    }

    /// <summary>选中对象所在图层的去重集合——图层命令的作用域。</summary>
    private HashSet<ulong> SelectedLayerHandles()
    {
        var set = new HashSet<ulong>();
        foreach (var e in _canvas.SelectedEntities) set.Add(e.LayerHandle);
        return set;
    }

    private void CmdLayerOff()
    {
        if (!RequireSelection("LAYOFF")) return;
        var scene = _scene!;

        int n = 0;
        foreach (var handle in SelectedLayerHandles())
            if (!scene.IsLayerHidden(handle) && scene.SetLayerHidden(handle, true)) n++;

        Echo(n > 0
            ? $"LAYOFF：已关闭 {n} 个图层（选中对象所在层）"
            : "LAYOFF：选中对象所在图层已处于关闭状态");
    }

    /// <summary>LAYON 只负责「打开」，不动冻结——与 AutoCAD 的 LAYON 语义一致。</summary>
    private void CmdLayerOn()
    {
        if (!RequireScene("LAYON")) return;
        var scene = _scene!;

        int n = 0;
        foreach (var layer in scene.Layers)
            if (scene.IsLayerHidden(layer.Handle) && scene.SetLayerHidden(layer.Handle, false)) n++;

        Echo(n > 0 ? $"LAYON：已打开 {n} 个关闭的图层" : "LAYON：没有关闭的图层");
    }

    private void CmdLayerFreeze()
    {
        if (!RequireSelection("LAYFRZ")) return;
        var scene = _scene!;

        int n = 0;
        foreach (var handle in SelectedLayerHandles())
        {
            if (scene.IsLayerFrozen(handle)) continue;
            SetLayerFrozen(handle, true);
            if (scene.IsLayerFrozen(handle)) n++;
        }

        Echo(n > 0
            ? $"LAYFRZ：已冻结 {n} 个图层（选中对象所在层）"
            : "LAYFRZ：选中对象所在图层已冻结，或当前筛选层不可冻结");
    }

    private void CmdLayerLock(bool locked)
    {
        string cmd = locked ? "LAYLCK" : "LAYULK";
        if (!RequireSelection(cmd)) return;
        var scene = _scene!;

        int n = 0;
        foreach (var handle in SelectedLayerHandles())
            if (scene.IsLayerLocked(handle) != locked && scene.SetLayerLocked(handle, locked)) n++;

        UpdateLayerButtonStates();
        Echo(n > 0
            ? $"{cmd}：已{(locked ? "锁定" : "解锁")} {n} 个图层（选中对象所在层）"
            : $"{cmd}：选中对象所在图层已{(locked ? "锁定" : "解锁")}");
    }

    private void CmdLockFade(string arg)
    {
        if (arg.Length == 0)
        {
            Echo($"锁定层淡显：{_canvas.Surface.LockFadePercent}%（FADE 0-90 设定，0 = 不淡化）");
            return;
        }
        if (!int.TryParse(arg, out int pct))
        {
            Echo($"FADE：参数「{arg}」不是整数（有效范围 0-90）");
            return;
        }
        SetLockFade(pct);
    }
}