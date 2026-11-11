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

    /// <summary>
    /// 环形阵列（AutoCAD ARRAYPOLAR）。与矩形分支共用同一套「克隆 + AppendEditUnit」：
    /// 差别只在副本落位方式——绕圆心转角度。
    ///
    /// 步距语义按 AutoCAD 分两种：填充 360 度时步距 = 360/总数（首尾不重叠，转满一圈），
    /// 小于 360 度时步距 = 角度/(总数-1)（首末两项分别落在起止边上）。
    /// 若统一用 360/总数，填 90 度会得到「只铺了 3/4 圈」的结果，与用户看到的填充角度对不上。
    ///
    /// 「旋转副本」开关：勾选时直接对副本绕圆心做 TryRotate，方向与位置一起转（精确）；
    /// 不勾选时只挪位置——按对象的包围盒中心绕圆心旋转算位移再平移，方向字段保持不变。
    /// 用包围盒中心而不是各族的插入点，是因为插入点字段在 Text/Insert 上语义不一，
    /// 而阵列副本的位置精确到包围盒中心已足够，代价是不规则形状的偏移会有点微小漂移。
    /// </summary>
    private void BeginPolarArray()
    {
        const string cmd = "ARRAYPOLAR";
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

        // 圆心默认取选中集包围盒中心：多数场景下用户想绕的就是对象自己的中心
        var box = SelectionBounds(targets);
        if (box is not { } bounds)
        {
            _statusCursor.Text = $"{cmd}：选中对象没有有效范围，无法确定阵列中心";
            return;
        }
        double cx = (bounds.MinX + bounds.MaxX) * 0.5;
        double cy = (bounds.MinY + bounds.MaxY) * 0.5;

        using var dlg = new PolarArrayDialog(6, 360.0, true);
        if (dlg.ShowDialog(this) != DialogResult.OK)
        {
            _statusCursor.Text = $"{cmd}：已取消";
            return;
        }

        int count = dlg.Count;
        double fillAngle = dlg.FillAngle;
        bool rotateItems = dlg.RotateItems;

        long copies = (long)(count - 1) * targets.Count;
        if (copies <= 0)
        {
            _statusCursor.Text = $"{cmd}：项目总数至少为 2，未做改动";
            return;
        }
        if (copies > MaxArrayCopies)
        {
            _statusCursor.Text = $"{cmd}：需要生成 {copies} 个副本，超过上限 {MaxArrayCopies}；请减少项目总数";
            return;
        }

        double step = fillAngle >= 359.9999
            ? 360.0 / count
            : fillAngle / Math.Max(count - 1, 1);
        if (!double.IsFinite(step) || Math.Abs(step) < 1e-12)
        {
            _statusCursor.Text = $"{cmd}：填充角度与项目总数得到 0 度步距，未做改动";
            return;
        }

        int baseIndex = _scene.AllEntities.Count;
        var unit = new AppendEditUnit($"环形阵列 {count} 项");
        var created = new List<DwgEntity>();
        double radPerDeg = Math.PI / 180.0;

        for (int i = 1; i < count; i++)
        {
            double angle = step * i;
            double rad = angle * radPerDeg;
            double cos = Math.Cos(rad), sin = Math.Sin(rad);

            foreach (var source in targets)
            {
                var clone = source.Clone();
                if (rotateItems)
                {
                    EntityRotate.TryRotate(clone, cx, cy, angle);
                }
                else
                {
                    // 只挪位置：绕圆心的旋转折算成平移量 (R·(p-c)+c) - p
                    var b = _scene.BoundsOf(clone);
                    var anchor = b.IsFinite
                        ? new Vec2((b.MinX + b.MaxX) * 0.5, (b.MinY + b.MaxY) * 0.5)
                        : clone.Start;
                    double dx = (anchor.X - cx) * cos - (anchor.Y - cy) * sin + cx - anchor.X;
                    double dy = (anchor.X - cx) * sin + (anchor.Y - cy) * cos + cy - anchor.Y;
                    EntityMove.TryTranslate(clone, dx, dy);
                }

                unit.Record(baseIndex + created.Count, clone);
                created.Add(clone);
            }
        }

        unit.Apply(_scene, undo: false);
        _editHistory.Push(unit);

        var all = new List<DwgEntity>(created.Count + targets.Count);
        all.AddRange(targets);
        all.AddRange(created);
        _canvas.SelectEntities(all, false);

        RefreshEntityList();
        _canvas.InvalidateRender();
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        _statusCursor.Text = $"{cmd}：已生成 {count} 项环形阵列（{unit.Affected.Count} 个副本，"
            + $"填充 {fillAngle:0.#} 度，步距 {step:0.###} 度"
            + (rotateItems ? "，副本随角旋转" : "，副本只挪位置")
            + "）（Ctrl+Z 可撤销）";
    }
}