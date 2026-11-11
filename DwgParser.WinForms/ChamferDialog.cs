// AI生成
namespace DwgParser.WinForms;

/// <summary>
/// 倒角距离对话框。AutoCAD 的 CHAMFER 分两步问「第一段距离 / 第二段距离」，
/// 这里一次填全：两个值通常相同，分开填是为了支持不等距倒角（型材斜切端头）。
/// </summary>
internal sealed class ChamferDialog : Form
{
    private readonly NumericUpDown _distance1;
    private readonly NumericUpDown _distance2;

    public double Distance1 => (double)_distance1.Value;

    public double Distance2 => (double)_distance2.Value;

    public ChamferDialog(double distance1, double distance2)
    {
        Text = "倒角距离";
        FormBorderStyle = FormBorderStyle.FixedDialog;
        StartPosition = FormStartPosition.CenterParent;
        MaximizeBox = false;
        MinimizeBox = false;
        ShowInTaskbar = false;
        ClientSize = new Size(320, 170);
        Font = new Font("Microsoft YaHei UI", 9F);

        _distance1 = DistanceBox(distance1);
        _distance2 = DistanceBox(distance2);

        var layout = new TableLayoutPanel
        {
            Dock = DockStyle.Fill,
            Padding = new Padding(14, 12, 14, 8),
            ColumnCount = 2,
            RowCount = 3
        };
        layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50F));
        layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50F));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 32F));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 32F));
        layout.RowStyles.Add(new RowStyle(SizeType.Percent, 100F));

        AddRow(layout, 0, "第一条直线距离", _distance1);
        AddRow(layout, 1, "第二条直线距离", _distance2);

        var hint = new Label
        {
            Text = "两条直线各自向远离交点的一端保留，近端截到倒角点；距离大于线段长度时会自动延长。",
            Dock = DockStyle.Fill,
            ForeColor = SystemColors.GrayText,
            AutoSize = false
        };
        layout.Controls.Add(hint, 0, 2);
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

    /// <summary>图纸单位，允许三位小数：毫米级图纸上 2.5 与 0.5 都是常见倒角。</summary>
    private static NumericUpDown DistanceBox(double value) => new()
    {
        Minimum = 0.001m,
        Maximum = 1_000_000m,
        DecimalPlaces = 3,
        Increment = 1m,
        Value = (decimal)Math.Clamp(value, 0.001, 1_000_000),
        Dock = DockStyle.Fill,
        TextAlign = HorizontalAlignment.Right
    };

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