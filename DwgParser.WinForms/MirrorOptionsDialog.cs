// AI生成
namespace DwgParser.WinForms;

/// <summary>
/// 镜像选项对话框。AutoCAD 的 MIRROR 在取点结束后追问「是否删除源对象」，默认 N——
/// 这个询问放在取点前一次问清更省事：取点过程中弹窗会打断取点状态，用户还得回头确认。
/// 默认不删除与 AutoCAD 一致，避免误删（删除也是可撤销的，但多一步）。
/// </summary>
internal sealed class MirrorOptionsDialog : Form
{
    private readonly CheckBox _deleteSource;

    public bool DeleteSource => _deleteSource.Checked;

    public MirrorOptionsDialog()
    {
        Text = "镜像选项";
        FormBorderStyle = FormBorderStyle.FixedDialog;
        StartPosition = FormStartPosition.CenterParent;
        MaximizeBox = false;
        MinimizeBox = false;
        ShowInTaskbar = false;
        ClientSize = new Size(320, 132);
        Font = new Font("Microsoft YaHei UI", 9F);

        _deleteSource = new CheckBox
        {
            Text = "删除源对象（只保留镜像副本）",
            Checked = false,
            Dock = DockStyle.Fill
        };

        var hint = new Label
        {
            Text = "默认保留源对象并新增镜像副本，与 AutoCAD 的默认回答 N 一致。",
            Dock = DockStyle.Fill,
            ForeColor = SystemColors.GrayText,
            AutoSize = false
        };

        var layout = new TableLayoutPanel
        {
            Dock = DockStyle.Fill,
            Padding = new Padding(14, 14, 14, 8),
            ColumnCount = 1,
            RowCount = 2
        };
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 32F));
        layout.RowStyles.Add(new RowStyle(SizeType.Percent, 100F));
        layout.Controls.Add(_deleteSource, 0, 0);
        layout.Controls.Add(hint, 0, 1);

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