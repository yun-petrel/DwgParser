// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 镜像（AutoCAD MIRROR）：两次取点定镜像线，第二点落定即反射。
///
/// 语义按 AutoCAD 走：**保留源对象，新增镜像副本**（此前实现是原地反射源对象，
/// 镜像后就再也拿不回原件，与「镜像」这个词的直觉相反）。「删除源对象」做成交互选项，
/// 默认不删，与 AutoCAD 追问「是否删除源对象」的默认回答 N 一致。
///
/// 删除源时用 <see cref="CompositeEditUnit"/> 把「新增副本」与「删除源」合成一个撤销步——
/// 用户按一次 Ctrl+Z 应该两个动作一起回退，而不是先退回副本、再按一次才把原件找回来。
/// </summary>
internal sealed partial class MainForm
{
    private List<DwgEntity>? _mirrorTargets;
    private bool _mirrorDeleteSource;

    /// <summary>
    /// 镜像选中对象。先问「是否删除源对象」，再进取点——取点中弹窗会打断取点状态，
    /// 用户还得回头确认，不如一次问清。
    /// </summary>
    private void BeginMirror()
    {
        if (_scene == null)
        {
            _statusCursor.Text = "MIRROR：当前没有打开的图纸";
            return;
        }
        if (_canvas.SelectionCount == 0)
        {
            _statusCursor.Text = "MIRROR：请先选择对象";
            return;
        }

        var targets = new List<DwgEntity>();
        int locked = 0, unsupported = 0;
        foreach (var e in _canvas.SelectedEntities)
        {
            if (!_scene.IsEditable(e)) { locked++; continue; }
            if (!EntityMirror.CanMirror(e)) { unsupported++; continue; }
            targets.Add(e);
        }

        if (targets.Count == 0)
        {
            _statusCursor.Text = locked > 0
                ? $"MIRROR：{locked} 个对象位于锁定层，不可镜像"
                : $"MIRROR：选中的 {unsupported} 个对象类型暂不支持镜像";
            return;
        }

        using var options = new MirrorOptionsDialog();
        if (options.ShowDialog(this) != DialogResult.OK)
        {
            _statusCursor.Text = "MIRROR：已取消";
            return;
        }

        _mirrorTargets = targets;
        _mirrorDeleteSource = options.DeleteSource;
        _btnMeasure.Checked = false;
        _canvas.MoveActive = false;
        _canvas.RotateActive = false;
        _canvas.ScaleActive = false;
        _canvas.MirrorActive = true;
        _statusCursor.Text = $"MIRROR：指定镜像线第一点（{targets.Count} 个对象"
            + (unsupported > 0 ? $"，{unsupported} 个类型不支持已跳过" : "")
            + (locked > 0 ? $"，{locked} 个锁定已跳过" : "")
            + (_mirrorDeleteSource ? "；完成后删除源对象" : "；源对象保留")
            + "；Esc 取消）";
    }

    private void CompleteMirror(Vec2 lineStart, Vec2 lineEnd)
    {
        var targets = _mirrorTargets;
        bool deleteSource = _mirrorDeleteSource;
        _mirrorTargets = null;
        _mirrorDeleteSource = false;
        if (_scene == null || targets is not { Count: > 0 }) return;

        // 副本落位索引取「当前末尾 + 序号」，与 COPY / ARRAY 同一套增删协议
        int baseIndex = _scene.AllEntities.Count;
        var append = new AppendEditUnit($"镜像 {targets.Count} 个实体");
        var created = new List<DwgEntity>();

        foreach (var source in targets)
        {
            var clone = source.Clone();
            if (!EntityMirror.TryMirror(clone, lineStart.X, lineStart.Y, lineEnd.X, lineEnd.Y)) continue;
            append.Record(baseIndex + created.Count, clone);
            created.Add(clone);
        }

        if (created.Count == 0)
        {
            _statusCursor.Text = "MIRROR：没有可镜像的对象";
            return;
        }

        EditUnit unit;
        if (deleteSource)
        {
            var erase = new EraseEditUnit();
            foreach (var e in targets) erase.Record(e, _scene.IndexOfEntity(e));

            var composite = new CompositeEditUnit($"镜像 {created.Count} 个实体并删除源");
            composite.Add(append);
            if (erase.Affected.Count > 0) composite.Add(erase);
            unit = composite;
        }
        else
        {
            unit = append;
        }

        unit.Apply(_scene, undo: false);
        _editHistory.Push(unit);

        _canvas.SelectEntities(created, false);
        RefreshEntityList(); // 结构变更（新增副本，删源时还少了源）：必须整表重建
        _canvas.InvalidateRender();
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        _statusCursor.Text = $"MIRROR：已生成 {created.Count} 个镜像副本"
            + (deleteSource ? "，并删除对应源对象" : "（源对象保留）")
            + "（Ctrl+Z 可撤销）";
    }

    private void CancelMirror()
    {
        _mirrorTargets = null;
        _mirrorDeleteSource = false;
        _statusCursor.Text = "MIRROR：已取消";
    }
}