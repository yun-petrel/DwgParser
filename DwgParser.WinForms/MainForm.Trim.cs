// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 修剪命令（AutoCAD TRIM 的直线/圆/圆弧分支）。
///
/// 交互取「先定边界集，再连续点目标」：
/// - 有选中集时，边界 = 选中集里可求交的对象（锁定层跳过）；
/// - 没有选中集时，边界 = 全部可见且可编辑的对象——这是 CAD 的默认行为，
///   也是「随手清一段杂线」最省事的路径，不必先把边界逐个选出来。
/// 进入模式后单击目标即可连续修剪，Esc 退出。
///
/// 一次修剪 = 删源 + 追加剩余段，用 CompositeEditUnit 合成单个撤销步，
/// 与 BREAK 完全同一套写法：撤销先删新段、再按原索引插回源对象。
/// </summary>
internal sealed partial class MainForm
{
    /// <summary>进入修剪模式时定下的边界集；Esc 时清空。</summary>
    private List<DwgEntity>? _trimBoundaries;

    private void BeginTrim()
    {
        const string cmd = "TRIM";
        if (_scene == null)
        {
            _statusCursor.Text = $"{cmd}：当前没有打开的图纸";
            return;
        }

        var scene = _scene;
        var boundaries = new List<DwgEntity>();
        bool fromSelection = _canvas.SelectionCount > 0;

        if (fromSelection)
        {
            int skipped = 0;
            foreach (var e in _canvas.SelectedEntities)
            {
                if (!scene.IsEditable(e) || !EntityTrim.CanBeBoundary(e)) { skipped++; continue; }
                boundaries.Add(e);
            }
            if (boundaries.Count == 0)
            {
                _statusCursor.Text = $"{cmd}：选中的 {skipped} 个对象都不能作为剪切边"
                    + "（需为直线/多段线/圆/圆弧/椭圆）";
                return;
            }
        }
        else
        {
            foreach (var e in scene.VisibleEntities)
                if (scene.IsEditable(e) && EntityTrim.CanBeBoundary(e)) boundaries.Add(e);

            if (boundaries.Count == 0)
            {
                _statusCursor.Text = $"{cmd}：图上没有可用作剪切边的对象";
                return;
            }
        }

        _trimBoundaries = boundaries;
        _canvas.MoveActive = false;
        _canvas.BreakActive = false;
        _canvas.RotateActive = false;
        _canvas.ScaleActive = false;
        _canvas.OffsetActive = false;
        _canvas.MirrorActive = false;
        _canvas.TrimActive = true;

        _statusCursor.Text = fromSelection
            ? $"{cmd}：剪切边 {boundaries.Count} 个（来自选中集），点击要删掉的线段；Esc 退出"
            : $"{cmd}：剪切边为全部可见对象（{boundaries.Count} 个），点击要删掉的线段；Esc 退出";
    }

    /// <summary>单击命中目标：按当前边界集剪掉点击所在的那一段；模式保持，可连续修剪。</summary>
    private void CompleteTrim(DwgEntity target, Vec2 pick)
    {
        const string cmd = "TRIM";
        var scene = _scene;
        var boundaries = _trimBoundaries;
        if (scene is null || boundaries is null) return;

        if (!scene.IsEditable(target))
        {
            _statusCursor.Text = $"{cmd}：该对象位于锁定层，不可修剪";
            return;
        }

        if (!EntityTrim.TryTrim(target, pick, boundaries, out var pieces, out string reason))
        {
            _statusCursor.Text = $"{cmd}：{reason}";
            return;
        }

        var eraseUnit = new EraseEditUnit();
        int erased = eraseUnit.Record(target, scene.IndexOfEntity(target)) ? 1 : 0;
        if (erased == 0)
        {
            _statusCursor.Text = $"{cmd}：目标对象已不在场景中，未做改动";
            return;
        }

        int baseIndex = scene.AllEntities.Count - erased;
        var appendUnit = new AppendEditUnit("修剪结果");
        for (int i = 0; i < pieces.Count; i++) appendUnit.Record(baseIndex + i, pieces[i]);

        var composite = new CompositeEditUnit($"{cmd} 修剪 {target.Kind}");
        composite.Add(eraseUnit);
        composite.Add(appendUnit);

        composite.Apply(scene, undo: false);
        _editHistory.Push(composite);

        _canvas.SelectEntities(new List<DwgEntity>(pieces), false);
        RefreshEntityList(); // 增删实体：结构变更，整表重建
        _canvas.InvalidateRender();
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        _statusCursor.Text = pieces.Count == 1
            ? $"{cmd}：已剪掉一段，余 1 段（Ctrl+Z 可撤销；继续点击或 Esc 退出）"
            : $"{cmd}：已剪掉一段，余 {pieces.Count} 段（Ctrl+Z 可撤销；继续点击或 Esc 退出）";
    }

    private void CancelTrim()
    {
        _trimBoundaries = null;
        _statusCursor.Text = "TRIM：已退出修剪";
    }
}