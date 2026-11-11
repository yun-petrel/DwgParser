// AI生成
namespace DwgParser.WinForms;

/// <summary>
/// 圆角半径对话框。只问一个值：FILLET 的半径对两条直线是同一个，
/// 不像倒角那样需要两个距离（不等距倒角才是特例）。
/// </summary>
internal sealed class FilletDialog : Form
{
    private readonly NumericUpDown _radius;

    public double Radius => (double)_radius.Value;

    public FilletDialog(double radius)
    {
        Text = "圆角半径";
        FormBorderStyle = FormBorderStyle.FixedDialog;
        StartPosition = FormStartPosition.CenterParent;
        MaximizeBox = false;
        MinimizeBox = false;
        ShowInTaskbar = false;
        ClientSize = new Size(320, 150);
        Font = new Font("Microsoft YaHei UI", 9F);

        _radius = new NumericUpDown
        {
            Minimum = 0m,
            Maximum = 1_000_000m,
            DecimalPlaces = 3,
            Increment = 1m,
            Value = (decimal)Math.Clamp(radius, 0, 1_000_000),
            Dock = DockStyle.Fill,
            TextAlign = HorizontalAlignment.Right
        };

        var layout = new TableLayoutPanel
        {
            Dock = DockStyle.Fill,
            Padding = new Padding(14, 14, 14, 8),
            ColumnCount = 2,
            RowCount = 2
        };
        layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 45F));
        layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 55F));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 32F));
        layout.RowStyles.Add(new RowStyle(SizeType.Percent, 100F));

        layout.Controls.Add(new Label
        {
            Text = "圆角半径",
            Dock = DockStyle.Fill,
            TextAlign = ContentAlignment.MiddleLeft
        }, 0, 0);
        layout.Controls.Add(_radius, 1, 0);

        var hint = new Label
        {
            Text = "两条直线各保留远端、近端截到切点；半径大于线段长度时会自动延长。\r\n"
                 + "输入 0 表示不生成弧，只把两条线延伸到交点（角接）。",
            Dock = DockStyle.Fill,
            ForeColor = SystemColors.GrayText,
            AutoSize = false
        };
        layout.Controls.Add(hint, 0, 1);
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
}