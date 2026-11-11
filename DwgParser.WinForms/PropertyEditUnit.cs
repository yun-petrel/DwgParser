// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 属性面板改值单元（PROPERTIES 的 Ctrl+Z）。
///
/// 为什么不复用 Move/Grip 那类「显式字段快照」单元：属性面板的字段是逐族拼出来的
/// （直线是端点坐标、圆是半径、文字是字高/旋转……），要为每种字段写一份反向赋值路径，
/// 字段一加就得同步改单元，很容易漏。这里换个口径——**存显示文本**：
/// 行的 <c>Read</c> 与 <c>Value</c> 走同一份格式化，撤销就是把旧文本喂回同一行的 Apply，
/// 解析、单位换算、异常兜底全都还是原来那条路，单元只负责「谁、第几个子行、旧文本是啥」。
///
/// 多选批量时记录的是**子行**而不是合并行：合并行的 Apply 把同一个输入分发给全部实体，
/// 值不一致时它根本没有「旧值」可言；只有逐实体的子行才拿得回各自的旧文本。
/// </summary>
internal sealed class PropertyEditUnit : EditUnit
{
    private readonly string _name;
    private readonly string _newText;
    private readonly List<PropRow> _parts = new();
    private readonly List<string> _oldTexts = new();
    private readonly List<DwgEntity> _entities = new();

    public PropertyEditUnit(string name, IReadOnlyList<DwgEntity> entities, string newText)
    {
        _name = name;
        _newText = newText;
        foreach (var e in entities) _entities.Add(e);
    }

    public override string Label => _entities.Count <= 1
        ? $"改属性「{_name}」"
        : $"改属性「{_name}」×{_entities.Count}";

    public override IReadOnlyList<DwgEntity> Affected => _entities;

    /// <summary>登记一个子行与它的旧显示文本。顺序必须与 <see cref="Affected"/> 一致。</summary>
    public void Record(PropRow part, string oldText)
    {
        _parts.Add(part);
        _oldTexts.Add(oldText);
    }

    public override void Apply(DwgScene scene, bool undo)
    {
        RestoreTexts(undo);

        // 子行的 Apply 里已经各自刷过边界（Build 的包裹层会 Touch）。
        // 这里再刷一遍是给「没挂包裹层」的行兜底（例如外部直接构造的测试行），
        // 多刷一次只是重算包围盒，没有副作用。
        foreach (var e in _entities) scene.InvalidateBounds(e);
    }

    /// <summary>
    /// 只把文本写回去，不碰场景。拆出来是为了自检：验证撤销/重做的复原语义
    /// 不需要为了「刷一次包围盒」去造一个真 DwgScene（它是私有构造，只能从文件加载）。
    /// </summary>
    internal void RestoreTexts(bool undo)
    {
        for (int i = 0; i < _parts.Count; i++)
        {
            // 旧文本与新文本都来自属性面板，必然是这一行能吃的合法输入；
            // 真出错也不该炸掉整条撤销链，所以返回值只丢弃不处理。
            _parts[i].Apply?.Invoke(undo ? _oldTexts[i] : _newText);
        }
    }
}