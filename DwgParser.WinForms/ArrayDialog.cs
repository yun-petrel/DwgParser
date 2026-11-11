// AI生成
using System.Globalization;

namespace DwgParser.WinForms;

/// <summary>
/// 矩形阵列参数对话框（AutoCAD ARRAY 的矩形分支）。
/// 用对话框而不是命令行分步问答：行数、列数与两个间距彼此关联，
/// 一次看全比连续四次提示更不容易填错，也方便中途改主意后整体确认。
/// 间距可正可负：负值即向反方向排布，与 AutoCAD 允许输入负间距一致。
/// </summary>
internal sealed class ArrayDialog : Form
{
    private readonly NumericUpDown _rows;
    private readonly NumericUpDown _columns;
    private readonly NumericUpDown _rowGap;
    private readonly NumericUpDown _columnGap;

    public int Rows => (int)_rows.Value;

    public int Columns => (int)_columns.Value;

    public double RowGap => (double)_rowGap.Value;

    public double ColumnGap => (double)_columnGap.Value;

    public ArrayDialog(int rows, int columns, double rowGap, double columnGap)
    {
        Text = "矩形阵列";
        FormBorderStyle = FormBorderStyle.FixedDialog;
        StartPosition = FormStartPosition.CenterParent;
        MaximizeBox = false;
        MinimizeBox = false;
        ShowInTaskbar = false;
        ClientSize = new Size(320, 200);
        Font = new Font("Microsoft YaHei UI", 9F);

        _rows = CountBox(rows);
        _columns = CountBox(columns);
        _rowGap = GapBox(rowGap);
        _columnGap = GapBox(columnGap);

        var layout = new TableLayoutPanel
        {
            Dock = DockStyle.Fill,
            Padding = new Padding(14, 12, 14, 8),
            ColumnCount = 2,
            RowCount = 5
        };
        layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 55F));
        layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 45F));

        AddRow(layout, 0, "行数（纵向）", _rows);
        AddRow(layout, 1, "列数（横向）", _columns);
        AddRow(layout, 2, "行间距", _rowGap);
        AddRow(layout, 3, "列间距", _columnGap);

        var hint = new Label
        {
            Text = "原对象保留在第一行第一列；间距为负值时向反方向排布。",
            Dock = DockStyle.Fill,
            ForeColor = SystemColors.GrayText,
            AutoSize = false
        };
        layout.Controls.Add(hint, 0, 4);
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

    private static NumericUpDown CountBox(int value) => new()
    {
        Minimum = 1,
        Maximum = 100,
        Value = Math.Clamp(value, 1, 100),
        Dock = DockStyle.Fill,
        TextAlign = HorizontalAlignment.Right
    };

    /// <summary>间距允许三位小数与负号：毫米级图纸上 12.5、-30 都是常见输入。</summary>
    private static NumericUpDown GapBox(double value) => new()
    {
        Minimum = -1_000_000m,
        Maximum = 1_000_000m,
        DecimalPlaces = 3,
        Increment = 1m,
        Value = (decimal)Math.Clamp(value, -1_000_000, 1_000_000),
        Dock = DockStyle.Fill,
        TextAlign = HorizontalAlignment.Right
    };

    private static void AddRow(TableLayoutPanel layout, int row, string label, Control box)
    {
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 32F));
        layout.Controls.Add(new Label
        {
            Text = label,
            Dock = DockStyle.Fill,
            TextAlign = ContentAlignment.MiddleLeft
        }, 0, row);
        layout.Controls.Add(box, 1, row);
    }

    /// <summary>间距读数统一三位小数，避免 0.1 这种值在界面上显示成 0.10 以外的格式。</summary>
    public string Describe()
    {
        return string.Format(CultureInfo.InvariantCulture,
            "{0} 行 × {1} 列，间距 {2:0.###} / {3:0.###}", Rows, Columns, RowGap, ColumnGap);
    }
}