// AI生成
namespace DwgParser.WinForms;

/// <summary>
/// 环形阵列参数对话框（AutoCAD ARRAY 的极轴分支）。
/// 项目总数、填充角度、是否旋转副本三者互相牵制，一次填全比连续命令行提示更不容易填错；
/// 填充角度只在 360 时才「首尾相接不重叠」，这个差别用一句提示直接写清，
/// 免得用户填了 360 又奇怪为什么首尾多出一个。
/// </summary>
internal sealed class PolarArrayDialog : Form
{
    private readonly NumericUpDown _count;
    private readonly NumericUpDown _fillAngle;
    private readonly CheckBox _rotateItems;

    public int Count => (int)_count.Value;

    public double FillAngle => (double)_fillAngle.Value;

    public bool RotateItems => _rotateItems.Checked;

    public PolarArrayDialog(int count, double fillAngle, bool rotateItems)
    {
        Text = "环形阵列";
        FormBorderStyle = FormBorderStyle.FixedDialog;
        StartPosition = FormStartPosition.CenterParent;
        MaximizeBox = false;
        MinimizeBox = false;
        ShowInTaskbar = false;
        ClientSize = new Size(340, 214);
        Font = new Font("Microsoft YaHei UI", 9F);

        _count = new NumericUpDown
        {
            Minimum = 2,
            Maximum = 1000,
            Value = Math.Clamp(count, 2, 1000),
            Dock = DockStyle.Fill,
            TextAlign = HorizontalAlignment.Right
        };

        _fillAngle = new NumericUpDown
        {
            Minimum = 0,
            Maximum = 360,
            DecimalPlaces = 1,
            Increment = 15m,
            Value = (decimal)Math.Clamp(fillAngle, 0, 360),
            Dock = DockStyle.Fill,
            TextAlign = HorizontalAlignment.Right
        };

        _rotateItems = new CheckBox
        {
            Text = "旋转副本（副本随角度转向，否则只挪位置）",
            Checked = rotateItems,
            Dock = DockStyle.Fill
        };

        var layout = new TableLayoutPanel
        {
            Dock = DockStyle.Fill,
            Padding = new Padding(14, 12, 14, 8),
            ColumnCount = 2,
            RowCount = 4
        };
        layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 45F));
        layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 55F));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 32F));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 32F));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 34F));
        layout.RowStyles.Add(new RowStyle(SizeType.Percent, 100F));

        AddRow(layout, 0, "项目总数", _count);
        AddRow(layout, 1, "填充角度（度）", _fillAngle);

        layout.Controls.Add(_rotateItems, 0, 2);
        layout.SetColumnSpan(_rotateItems, 2);

        var hint = new Label
        {
            Text = "填充 360 度时按 360/总数 均分且首尾不重叠；小于 360 时按 角度/(总数-1) 均分，"
                 + "首末两项正好落在起止边上。",
            Dock = DockStyle.Fill,
            ForeColor = SystemColors.GrayText,
            AutoSize = false
        };
        layout.Controls.Add(hint, 0, 3);
        layout.SetColumnSpan(hint, 2);

        var ok = new Button { Text = "确定", DialogResult = DialogResult.OK, Width = 84 };
        var cancel = new Button { Text = "取消", DialogResult = DialogResult.Cancel, Width = 84 };
        var buttons = new FlowLayoutPanel
        {
            FlowDirection = FlowDirection.RightToLeft,
            Dock = DockStyle.Bottom,
            Height = 44,
            Padding = new Padding(0, 6, 10, 6)
        };
        buttons.Controls.Add(ok);
        buttons.Controls.Add(cancel);

        Controls.Add(layout);
        Controls.Add(buttons);
        AcceptButton = ok;
        CancelButton = cancel;
    }

    private static void AddRow(TableLayoutPanel layout, int row, string label, Control box)
    {
        layout.Controls.Add(new Label
        {
            Text = label,
            Dock = DockStyle.Fill,
            TextAlign = ContentAlignment.MiddleLeft
        }, 0, row);
        layout.Controls.Add(box, 1, row);
    }
}