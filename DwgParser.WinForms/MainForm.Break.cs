// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 打断命令（AutoCAD BREAK 的直线/圆/圆弧/多段线分支）：选中一个对象后在画布上点两个打断点，
/// 中间那段被删掉，剩下的部分保留为新对象。
///
/// 交互取「先选中一个对象 → 再点两个点」：本项目没有点选实体的画布状态机，
/// 而选择集已经能精确表达「对哪个对象操作」，比 CAD 的「点对象再点两个点」少一次点击，
/// 也避免在点第二个点时误触到别的对象。
///
/// 一次打断 = 删源 + 追加剩余段（可能 2 段、圆则 1 段），用 CompositeEditUnit 合成单个撤销步：
/// 撤销按逆序先删新段、再恢复源对象，形状与选中状态都回到打断前。
/// </summary>
internal sealed partial class MainForm
{
    /// <summary>当前等待两点取点的打断目标；Esc 或完成后清空。</summary>
    private DwgEntity? _breakTarget;

    private void BeginBreak()
    {
        const string cmd = "BREAK";
        if (_scene == null)
        {
            _statusCursor.Text = $"{cmd}：当前没有打开的图纸";
            return;
        }

        var candidates = new List<DwgEntity>(1);
        int locked = 0, unsupported = 0;
        foreach (var e in _canvas.SelectedEntities)
        {
            if (!_scene.IsEditable(e)) { locked++; continue; }
            if (!EntityBreak.CanBreak(e)) { unsupported++; continue; }
            candidates.Add(e);
        }

        if (candidates.Count != 1)
        {
            _statusCursor.Text = candidates.Count > 1
                ? $"{cmd}：请只选一个对象（当前选中 {candidates.Count} 个可打断对象）"
                : $"{cmd}：请先选中一个直线/圆/圆弧/多段线"
                  + (unsupported > 0 ? $"（{unsupported} 个对象类型不支持打断）" : "")
                  + (locked > 0 ? $"（{locked} 个锁定层对象不可编辑）" : "");
            return;
        }

        _breakTarget = candidates[0];
        _canvas.BreakActive = true;
        _statusCursor.Text = $"{cmd}：指定第一打断点（Esc 取消）";
    }

    /// <summary>两个打断点取齐：执行打断并把结果选中。</summary>
    private void CompleteBreak(Vec2 first, Vec2 second)
    {
        const string cmd = "BREAK";
        var target = _breakTarget;
        _breakTarget = null;
        if (_scene == null || target is null) return;

        if (!EntityBreak.TryBreak(target, first, second, out var pieces, out string reason))
        {
            _statusCursor.Text = $"{cmd}：{reason}";
            return;
        }

        var eraseUnit = new EraseEditUnit();
        int erased = eraseUnit.Record(target, _scene.IndexOfEntity(target)) ? 1 : 0;
        if (erased == 0)
        {
            _statusCursor.Text = $"{cmd}：源对象已不在场景中，未做改动";
            return;
        }

        // 追加索引按「删除之后」的末尾登记：Composite 正序先删后加，撤销逆序先删新段
        int baseIndex = _scene.AllEntities.Count - erased;
        var appendUnit = new AppendEditUnit("打断结果");
        for (int i = 0; i < pieces.Count; i++) appendUnit.Record(baseIndex + i, pieces[i]);

        var composite = new CompositeEditUnit($"{cmd} 打断 {target.Kind}");
        composite.Add(eraseUnit);
        composite.Add(appendUnit);

        composite.Apply(_scene, undo: false);
        _editHistory.Push(composite);

        _canvas.SelectEntities(new List<DwgEntity>(pieces), false);
        RefreshEntityList(); // 增删实体：结构变更，整表重建
        _canvas.InvalidateRender();
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        _statusCursor.Text = $"{cmd}：已打断为 {pieces.Count} 段（Ctrl+Z 可撤销）";
    }

    private void CancelBreak()
    {
        _breakTarget = null;
        _statusCursor.Text = "BREAK：已取消";
    }
}