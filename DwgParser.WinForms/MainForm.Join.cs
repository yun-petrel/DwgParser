// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 合并命令（AutoCAD JOIN 的「直线族」分支）：把选中且首尾相接的直线 / 全直线段多段线串成一条。
///
/// 一次合并 = 删掉所有源对象 + 追加一条新对象，用户心里是一步，
/// 因此用 CompositeEditUnit 合成单个撤销步：撤销按逆序先删新对象、再恢复全部源对象，
/// 形状与编号都回到合并前。新对象属性（图层/颜色）取自第一个源：
/// 合并是「把几段本来就属于同一构件的东西合成一条」，不该跳到当前图层。
///
/// 与 JOIN 的交互保持一致：只接受一条连续链。判断交给 EntityJoin，这里只负责选择集校验、
/// 拒绝原因的转述，以及撤销单元的组织。
/// </summary>
internal sealed partial class MainForm
{
    private void BeginJoin()
    {
        const string cmd = "JOIN";
        if (_scene == null)
        {
            _statusCursor.Text = $"{cmd}：当前没有打开的图纸";
            return;
        }

        var sources = new List<DwgEntity>();
        int locked = 0, unsupported = 0;
        foreach (var e in _canvas.SelectedEntities)
        {
            if (!_scene.IsEditable(e)) { locked++; continue; }
            if (!EntityJoin.IsJoinable(e)) { unsupported++; continue; }
            sources.Add(e);
        }

        if (sources.Count < 2)
        {
            _statusCursor.Text = sources.Count == 0
                ? $"{cmd}：请先选中至少两个对象"
                  + (unsupported > 0 ? $"（{unsupported} 个对象类型不支持合并）" : "")
                  + (locked > 0 ? $"（{locked} 个锁定层对象不可编辑）" : "")
                : $"{cmd}：至少需要两个对象才能合并（当前 {sources.Count} 个）"
                  + (unsupported > 0 ? $"，已跳过不支持 {unsupported} 个" : "")
                  + (locked > 0 ? $"，已跳过锁定层 {locked} 个" : "");
            return;
        }

        if (!EntityJoin.TryJoin(sources, out var merged, out string reason) || merged is null)
        {
            _statusCursor.Text = $"{cmd}：{reason}";
            return;
        }

        var eraseUnit = new EraseEditUnit();
        int erased = 0;
        foreach (var e in sources)
        {
            if (eraseUnit.Record(e, _scene.IndexOfEntity(e))) erased++;
        }
        if (erased == 0)
        {
            _statusCursor.Text = $"{cmd}：源对象已不在场景中，未做改动";
            return;
        }

        // 追加索引取「删除之后」的末尾：Composite 正序先删后加，撤销时逆序先删新对象
        var appendUnit = new AppendEditUnit("合并结果");
        appendUnit.Record(_scene.AllEntities.Count - erased, merged);

        var composite = new CompositeEditUnit($"{cmd} 合并 {erased} 个对象");
        composite.Add(eraseUnit);
        composite.Add(appendUnit);

        composite.Apply(_scene, undo: false);
        _editHistory.Push(composite);

        _canvas.SelectEntities(new List<DwgEntity> { merged }, false);
        RefreshEntityList(); // 增删实体：结构变更，整表重建
        _canvas.InvalidateRender();
        RefreshProperties();
        RefreshStatus();
        UpdateEditMenuState();

        string kind = merged.Kind switch
        {
            DwgEntityType.Line => "直线",
            _ when merged.Closed => "闭合多段线",
            _ => "多段线"
        };
        _statusCursor.Text = $"{cmd}：已把 {erased} 个对象合并为 1 条{kind}（Ctrl+Z 可撤销）";
    }
}