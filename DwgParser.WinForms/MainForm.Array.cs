// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 矩形阵列（AutoCAD ARRAY 的矩形分支）。几何只是「克隆 + 逐格平移」，因此直接复用
/// COPY 打通的两件事：<see cref="DwgEntity.Clone"/> 深拷贝、<see cref="AppendEditUnit"/>
/// 的「追加索引 + 降序移除」撤销语义——一次 Ctrl+Z 撤掉整片阵列，而不是一格一格退。
/// 原对象保留在第一行第一列：CAD 的阵列是「按行数×列数铺满」，不是「额外再复制 N 份」。
/// </summary>
internal sealed partial class MainForm
{
    /// <summary>
    /// 副本数量上限。行×列最多 100×100 = 9900 个副本，其中每个都要克隆几何并入列表；
    /// 再放大只会让界面卡死而不产生可用结果，所以直接拒绝并让用户调小。
    /// </summary>
    private const int MaxArrayCopies = 4000;

    private void BeginArray()
    {
        const string cmd = "ARRAY";
        if (_scene == null)
        {
            _statusCursor.Text = $"{cmd}：当前没有打开的图纸";
            return;
        }
        if (_canvas.SelectionCount == 0)
        {
            _statusCursor.Text = $"{cmd}：请先选择对象";
            return;
        }

        var targets = new List<DwgEntity>();
        int locked = 0, unsupported = 0;
        foreach (var e in _canvas.SelectedEntities)
        {
            if (!_scene.IsEditable(e)) { locked++; continue; }
            if (!EntityMove.CanTranslate(e)) { unsupported++; continue; }
            targets.Add(e);
        }

        if (targets.Count == 0)
        {
            _statusCursor.Text = locked > 0
                ? $"{cmd}：{locked} 个对象位于锁定层，不可阵列"
                : $"{cmd}：选中的 {unsupported} 个对象类型暂不支持阵列";
            return;
        }

        // 默认间距取选中集包围盒尺寸的 1.1 倍：阵列出来刚好留一条缝，不用从 0 开始试
        var box = SelectionBounds(targets);
        double gapX = 1.0, gapY = 1.0;
        if (box is { } b)
        {
            double w = b.MaxX - b.MinX, h = b.MaxY - b.MinY;
            if (w > 1e-9) gapX = w * 1.1;
            if (h > 1e-9) gapY = h * 1.1;
        }

        using var dlg = new ArrayDialog(3, 3, gapY, gapX);
        if (dlg.ShowDialog(this) != DialogResult.OK)
        {
            _statusCursor.Text = $"{cmd}：已取消";
            return;
        }

        int rows = dlg.Rows, columns = dlg.Columns;
        double rowGap = dlg.RowGap, columnGap = dlg.ColumnGap;

        long copies = (long)rows * columns - 1;
        if (copies <= 0)
        {
            _statusCursor.Text = $"{cmd}：1 行 1 列等于原对象本身，未做改动";
            return;
        }
        if (copies > MaxArrayCopies)
        {
            _statusCursor.Text = $"{cmd}：需要生成 {copies} 个副本，超过上限 {MaxArrayCopies}；请减小行列数";
            return;
        }

        // 副本落位索引取「当前末尾 + 序号」，与 COPY 一致：撤销按降序移除即回到原状
        int baseIndex = _scene.AllEntities.Count;
        var unit = new AppendEditUnit($"矩形阵列 {rows}×{columns}");
        var created = new List<DwgEntity>();

        for (int r = 0; r < rows; r++)
        {
            for (int c = 0; c < columns; c++)
            {
                if (r == 0 && c == 0) continue; // 这一格由原对象占着
                double dx = c * columnGap;
                double dy = r * rowGap;

                foreach (var source in targets)
                {
                    var clone = source.Clone();
                    EntityMove.TryTranslate(clone, dx, dy);
                    unit.Record(baseIndex + created.Count, clone);
                    created.Add(clone);
                }
            }
        }

        unit.Apply(_scene, undo: false);
        _editHistory.Push(unit);

        // 阵列后把原对象与全部副本一起选上：接着可以整体 MOVE/改色/再阵列
        var all = new List<DwgEntity>(created.Count + targets.Count);
        all.AddRange(targets);
        all.AddRange(created);
        _canvas.SelectEntities(all, false);

        RefreshEntityList(); // 结构变更：必须整表重建
        _canvas.InvalidateRender();
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        _statusCursor.Text = $"{cmd}：已生成 {rows}×{columns} 阵列（{unit.Affected.Count} 个副本）"
            + (unsupported > 0 ? $"，跳过不支持 {unsupported} 个" : "")
            + (locked > 0 ? $"，跳过锁定层 {locked} 个" : "")
            + "（Ctrl+Z 可撤销）";
    }

    /// <summary>选中集的联合世界包围盒；全部退化时返回 null（此时默认间距退回 1）。</summary>
    private Bounds2? SelectionBounds(IReadOnlyList<DwgEntity> entities)
    {
        if (_scene == null || entities.Count == 0) return null;

        double minX = double.MaxValue, minY = double.MaxValue;
        double maxX = double.MinValue, maxY = double.MinValue;
        bool any = false;
        foreach (var e in entities)
        {
            var b = _scene.BoundsOf(e);
            if (!b.IsFinite) continue;
            any = true;
            minX = Math.Min(minX, b.MinX);
            minY = Math.Min(minY, b.MinY);
            maxX = Math.Max(maxX, b.MaxX);
            maxY = Math.Max(maxY, b.MaxY);
        }
        return any ? new Bounds2(minX, minY, maxX, maxY) : null;
    }
}