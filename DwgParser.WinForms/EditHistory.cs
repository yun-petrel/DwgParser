// AI生成
using DwgParser.Core.Objects;

namespace DwgParser.WinForms;

/// <summary>
/// 一次可撤销的编辑单元。AutoCAD 的 U 以「一次命令」为一个单元，
/// 所以批量改色/改层必须整体入栈，不能逐实体记一条——否则一次 Ctrl+Z 只退一个实体，
/// 与用户心智模型不符。
/// </summary>
internal abstract class EditUnit
{
    /// <summary>状态栏与菜单回显用的一句话描述。</summary>
    public abstract string Label { get; }

    /// <summary>受影响实体；撤销/重做后据此重建选择集。</summary>
    public abstract IReadOnlyList<DwgEntity> Affected { get; }

    /// <summary>undo=true 回退到编辑前，undo=false 重放到编辑后。</summary>
    public abstract void Apply(DwgScene scene, bool undo);
}

/// <summary>批量改色单元。</summary>
internal sealed class ColorEditUnit : EditUnit
{
    private readonly short _newAci;
    private readonly List<DwgEntity> _entities = new();
    private readonly List<short> _oldAci = new();
    private readonly List<bool> _oldHasTrue = new();
    private readonly List<uint> _oldTrue = new();

    public ColorEditUnit(short newAci) => _newAci = newAci;

    public override string Label => $"{_entities.Count} 个实体改色";

    public override IReadOnlyList<DwgEntity> Affected => _entities;

    /// <summary>
    /// 记下改色前的完整颜色状态（ACI + 真彩三件套）。
    /// 判据与 DwgScene.SetEntityColor 保持一致：颜色相同且无真彩则不算改动，不入栈。
    /// </summary>
    public bool Record(DwgEntity entity)
    {
        if (entity.ColorIndex == _newAci && !entity.HasTrueColor) return false;
        _entities.Add(entity);
        _oldAci.Add(entity.ColorIndex);
        _oldHasTrue.Add(entity.HasTrueColor);
        _oldTrue.Add(entity.TrueColor);
        return true;
    }

    public override void Apply(DwgScene scene, bool undo)
    {
        for (int i = 0; i < _entities.Count; i++)
        {
            var e = _entities[i];
            if (undo)
            {
                e.ColorIndex = _oldAci[i];
                e.HasTrueColor = _oldHasTrue[i];
                e.TrueColor = _oldTrue[i];
            }
            else
            {
                e.ColorIndex = _newAci;
                e.HasTrueColor = false; // 真彩不清则渲染仍走真彩分支，改色等于没改
                e.TrueColor = 0;
            }
        }
    }
}

/// <summary>批量改层单元。改层会改变可见性，因此重放时必须重算可见集。</summary>
internal sealed class LayerEditUnit : EditUnit
{
    private readonly ulong _newLayer;
    private readonly List<DwgEntity> _entities = new();
    private readonly List<ulong> _oldLayer = new();

    public LayerEditUnit(ulong newLayer) => _newLayer = newLayer;

    public override string Label => $"{_entities.Count} 个实体改层";

    public override IReadOnlyList<DwgEntity> Affected => _entities;

    /// <summary>层句柄未变则不入栈。</summary>
    public bool Record(DwgEntity entity)
    {
        if (entity.LayerHandle == _newLayer) return false;
        _entities.Add(entity);
        _oldLayer.Add(entity.LayerHandle);
        return true;
    }

    public override void Apply(DwgScene scene, bool undo)
    {
        for (int i = 0; i < _entities.Count; i++)
            _entities[i].LayerHandle = undo ? _oldLayer[i] : _newLayer;
        scene.RefreshVisibility();
    }
}

/// <summary>
/// 撤销/重做双栈。新编辑一律清空重做链（与 AutoCAD 行为一致：撤销后再改一次，
/// 原来的重做分支就作废）。
/// </summary>
internal sealed class EditHistory
{
    private const int MaxDepth = 100;

    private readonly List<EditUnit> _undo = new();
    private readonly List<EditUnit> _redo = new();

    public bool CanUndo => _undo.Count > 0;

    public bool CanRedo => _redo.Count > 0;

    public int UndoDepth => _undo.Count;

    public int RedoDepth => _redo.Count;

    public void Push(EditUnit unit)
    {
        if (unit.Affected.Count == 0) return;
        _undo.Add(unit);
        if (_undo.Count > MaxDepth) _undo.RemoveAt(0);
        _redo.Clear();
    }

    public EditUnit? StepUndo(DwgScene scene)
    {
        if (_undo.Count == 0) return null;
        var unit = _undo[^1];
        _undo.RemoveAt(_undo.Count - 1);
        unit.Apply(scene, undo: true);
        _redo.Add(unit);
        return unit;
    }

    public EditUnit? StepRedo(DwgScene scene)
    {
        if (_redo.Count == 0) return null;
        var unit = _redo[^1];
        _redo.RemoveAt(_redo.Count - 1);
        unit.Apply(scene, undo: false);
        _undo.Add(unit);
        return unit;
    }

    /// <summary>换图时清空：旧图的实体引用不能留到新图里。</summary>
    public void Clear()
    {
        _undo.Clear();
        _redo.Clear();
    }
}