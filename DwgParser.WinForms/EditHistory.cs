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

    /// <summary>
    /// 是否改变了实体集合本身（增删）。属性类编辑只需逐行刷列表，
    /// 结构变更必须整表重建——索引已变，逐行刷会把内容写到错的行上。
    /// </summary>
    public virtual bool StructuralChange => false;

    /// <summary>undo=true 回退到编辑前，undo=false 重放到编辑后。</summary>
    public abstract void Apply(DwgScene scene, bool undo);
}

/// <summary>批量改色单元。</summary>
internal sealed class ColorEditUnit : EditUnit
{
    private readonly short _newAci;
    private readonly string _target;
    private readonly List<DwgEntity> _entities = new();
    private readonly List<short> _oldAci = new();
    private readonly List<bool> _oldHasTrue = new();
    private readonly List<uint> _oldTrue = new();

    public ColorEditUnit(short newAci, string target)
    {
        _newAci = newAci;
        _target = target;
    }

    public override string Label => $"改色 → {_target}（{_entities.Count} 个实体）";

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
    private readonly string _target;
    private readonly List<DwgEntity> _entities = new();
    private readonly List<ulong> _oldLayer = new();

    public LayerEditUnit(ulong newLayer, string target)
    {
        _newLayer = newLayer;
        _target = target;
    }

    public override string Label => $"改层 → {_target}（{_entities.Count} 个实体）";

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
/// 删除单元（ERASE）。记下每个实体删除前的索引，撤销即可原位插回——
/// 顺序与序列化序一致，不会因为一次 Ctrl+Z 把图元顺序打乱。
/// </summary>
internal sealed class EraseEditUnit : EditUnit
{
    private readonly List<DwgEntity> _entities = new();
    private readonly List<int> _indices = new();

    public override string Label => $"删除 {_entities.Count} 个实体";

    public override IReadOnlyList<DwgEntity> Affected => _entities;

    public override bool StructuralChange => true;

    /// <summary>索引已不可用（-1）则不记——那说明实体本来就不在场景里。</summary>
    public bool Record(DwgEntity entity, int index)
    {
        if (index < 0) return false;
        _entities.Add(entity);
        _indices.Add(index);
        return true;
    }

    public override void Apply(DwgScene scene, bool undo)
    {
        if (undo) scene.RestoreEntities(_entities, _indices);
        else scene.RemoveEntities(_entities);
    }
}

/// <summary>
/// 移动单元（MOVE）。只记位移向量，撤销时反向平移——
/// 浮点往返有极小误差，但前端编辑仅本会话有效、不写回 DWG，可接受；
/// 每次重放都要清实体包围盒缓存，否则选择框/适应窗口会停在旧位置。
/// </summary>
internal sealed class MoveEditUnit : EditUnit
{
    private readonly List<DwgEntity> _entities = new();
    private readonly double _dx;
    private readonly double _dy;

    public MoveEditUnit(double dx, double dy)
    {
        _dx = dx;
        _dy = dy;
    }

    public override string Label =>
        $"移动 {_entities.Count} 个实体（ΔX = {_dx:0.###}, ΔY = {_dy:0.###}）";

    public override IReadOnlyList<DwgEntity> Affected => _entities;

    public bool Record(DwgEntity entity)
    {
        if (!EntityMove.CanTranslate(entity)) return false;
        _entities.Add(entity);
        return true;
    }

    public override void Apply(DwgScene scene, bool undo)
    {
        double dx = undo ? -_dx : _dx;
        double dy = undo ? -_dy : _dy;

        foreach (var e in _entities)
        {
            EntityMove.TryTranslate(e, dx, dy);
            scene.InvalidateBounds(e);
        }

        // 移动不改变可见性，但会改变可见包围盒：走一次重算让 Fit 用的是新位置
        scene.RefreshVisibility();
    }
}

/// <summary>
/// 旋转单元：只存基点与角度，撤销传反角——旋转是刚体变换，反角即精确复原，
/// 与 MOVE 一样不存坐标快照，免得撤销栈为每个顶点留一份旧坐标。
/// </summary>
internal sealed class RotateEditUnit : EditUnit
{
    private readonly List<DwgEntity> _entities = new();
    private readonly double _bx;
    private readonly double _by;
    private readonly double _angle;

    public RotateEditUnit(double bx, double by, double angle)
    {
        _bx = bx;
        _by = by;
        _angle = angle;
    }

    public override string Label => string.Format(System.Globalization.CultureInfo.InvariantCulture,
        "旋转 {0} 个实体（{1:0.##} 度，基点 {2:0.###}, {3:0.###}）",
        _entities.Count, _angle * 180.0 / Math.PI, _bx, _by);

    public override IReadOnlyList<DwgEntity> Affected => _entities;

    public bool Record(DwgEntity entity)
    {
        if (!EntityRotate.CanRotate(entity)) return false;
        _entities.Add(entity);
        return true;
    }

    public override void Apply(DwgScene scene, bool undo)
    {
        double angle = undo ? -_angle : _angle;
        foreach (var e in _entities)
        {
            EntityRotate.TryRotate(e, _bx, _by, angle);
            scene.InvalidateBounds(e);
        }

        scene.RefreshVisibility();
    }
}

/// <summary>
/// 缩放单元：只存基点与比例，撤销传 1/k——只要 k > 0，逆系数就是精确复原，
/// 同样不必为每个顶点留旧坐标。
/// </summary>
internal sealed class ScaleEditUnit : EditUnit
{
    private readonly List<DwgEntity> _entities = new();
    private readonly double _bx;
    private readonly double _by;
    private readonly double _k;

    public ScaleEditUnit(double bx, double by, double k)
    {
        _bx = bx;
        _by = by;
        _k = k;
    }

    public override string Label => string.Format(System.Globalization.CultureInfo.InvariantCulture,
        "缩放 {0} 个实体（k = {1:0.###}，基点 {2:0.###}, {3:0.###}）",
        _entities.Count, _k, _bx, _by);

    public override IReadOnlyList<DwgEntity> Affected => _entities;

    public bool Record(DwgEntity entity)
    {
        if (!EntityScale.CanScale(entity)) return false;
        _entities.Add(entity);
        return true;
    }

    public override void Apply(DwgScene scene, bool undo)
    {
        double k = undo ? 1.0 / _k : _k;
        foreach (var e in _entities)
        {
            EntityScale.TryScale(e, _bx, _by, k);
            scene.InvalidateBounds(e);
        }

        scene.RefreshVisibility();
    }
}

/// <summary>
/// 镜像单元：只存镜像线两点，撤销用同一条线再反射一次——反射是对合变换，
/// 逆变换就是它本身，与 MOVE 的反向平移、ROTATE 的反角同一思路，不存坐标快照。
/// </summary>
internal sealed class MirrorEditUnit : EditUnit
{
    private readonly List<DwgEntity> _entities = new();
    private readonly double _x1;
    private readonly double _y1;
    private readonly double _x2;
    private readonly double _y2;

    public MirrorEditUnit(double x1, double y1, double x2, double y2)
    {
        _x1 = x1;
        _y1 = y1;
        _x2 = x2;
        _y2 = y2;
    }

    public override string Label => string.Format(System.Globalization.CultureInfo.InvariantCulture,
        "镜像 {0} 个实体（轴线 {1:0.###}, {2:0.###} → {3:0.###}, {4:0.###}）",
        _entities.Count, _x1, _y1, _x2, _y2);

    public override IReadOnlyList<DwgEntity> Affected => _entities;

    public bool Record(DwgEntity entity)
    {
        if (!EntityMirror.CanMirror(entity)) return false;
        _entities.Add(entity);
        return true;
    }

    public override void Apply(DwgScene scene, bool undo)
    {
        // 撤销与重放走同一支反射：反射两次即回到原位，不需要分支里写反变换
        foreach (var e in _entities)
        {
            EntityMirror.TryMirror(e, _x1, _y1, _x2, _y2);
            scene.InvalidateBounds(e);
        }

        scene.RefreshVisibility();
    }
}

/// <summary>
/// 新增实体单元（COPY 的副本、LINE/CIRCLE/ARC 画出的对象共用）。
/// 新对象按「追加到末尾」的索引登记：撤销按索引降序移除、重做按索引升序插回，
/// 与 ERASE 共用同一套索引语义——不必为「新增」另发明一套增删协议。
/// 不存几何快照：几何在创建/克隆时已定死，重放只需挪动集合成员。
/// </summary>
internal sealed class AppendEditUnit : EditUnit
{
    private readonly List<DwgEntity> _created = new();
    private readonly List<int> _indices = new();
    private readonly string _label;

    public AppendEditUnit(string label) => _label = label;

    public override string Label => $"{_label}（{_created.Count} 个实体）";

    public override IReadOnlyList<DwgEntity> Affected => _created;

    /// <summary>增删了实体，撤销/重做必须整表重建列表。</summary>
    public override bool StructuralChange => true;

    /// <summary>登记一个副本及其落位索引（调用方按追加顺序递增）。</summary>
    public void Record(int index, DwgEntity created)
    {
        _indices.Add(index);
        _created.Add(created);
    }

    public override void Apply(DwgScene scene, bool undo)
    {
        if (undo) scene.RemoveEntities(_created);
        else scene.RestoreEntities(_created, _indices);

        foreach (var e in _created) scene.InvalidateBounds(e);
    }
}

/// <summary>
/// 复合单元：把一条命令里的多个动作合成一个撤销步。典型场景是 MIRROR 勾选「删除源对象」——
/// 语义上是「新建镜像副本」+「删除源」两件事，但用户心里的撤销步只有一个。
///
/// 撤销按逆序、重放按正序：顺序反了会让删除先于恢复执行，源实体在中间态里既不在集合里
/// 也不在恢复列表里。任一子单元声明结构变更即整体按结构变更处理（列表必须整表重建）。
/// </summary>
internal sealed class CompositeEditUnit : EditUnit
{
    private readonly List<EditUnit> _units = new();
    private readonly string _label;
    private List<DwgEntity>? _affected;

    public CompositeEditUnit(string label) => _label = label;

    public override string Label => $"{_label}（{_units.Count} 步）";

    /// <summary>各子单元 Affected 的并集（按引用去重）；缓存一次，免得每次刷列表都重算。</summary>
    public override IReadOnlyList<DwgEntity> Affected
    {
        get
        {
            if (_affected != null) return _affected;

            var seen = new HashSet<DwgEntity>();
            var list = new List<DwgEntity>();
            foreach (var unit in _units)
            {
                foreach (var e in unit.Affected)
                    if (seen.Add(e)) list.Add(e);
            }
            _affected = list;
            return list;
        }
    }

    public override bool StructuralChange
    {
        get
        {
            foreach (var unit in _units)
                if (unit.StructuralChange) return true;
            return false;
        }
    }

    public void Add(EditUnit unit) => _units.Add(unit);

    public override void Apply(DwgScene scene, bool undo)
    {
        if (undo)
        {
            for (int i = _units.Count - 1; i >= 0; i--) _units[i].Apply(scene, true);
        }
        else
        {
            foreach (var unit in _units) unit.Apply(scene, false);
        }
    }
}

/// <summary>
/// 直线端点改写单元（CHAMFER 这类「只挪端点」的命令）。存旧/新端点坐标，撤销写旧、重做写新。
/// 与 GripEditUnit 的差别：夹点走「夹点索引 + TryDrag」语义（拖动结果由几何层决定），
/// 这里直接给定新端点——倒角点由几何求解得出，不是拖出来的，再绕一层夹点语义反而易错。
/// </summary>
internal sealed class LineEndpointEditUnit : EditUnit
{
    private readonly List<DwgEntity> _entities = new();
    private readonly List<(Vec2 Start, Vec2 End)> _old = new();
    private readonly List<(Vec2 Start, Vec2 End)> _new = new();

    public override string Label => $"改写端点 {_entities.Count} 条直线";

    public override IReadOnlyList<DwgEntity> Affected => _entities;

    public bool Record(DwgEntity entity, Vec2 oldStart, Vec2 oldEnd, Vec2 newStart, Vec2 newEnd)
    {
        if (entity.Kind != DwgEntityType.Line) return false;
        _entities.Add(entity);
        _old.Add((oldStart, oldEnd));
        _new.Add((newStart, newEnd));
        return true;
    }

    public override void Apply(DwgScene scene, bool undo)
    {
        for (int i = 0; i < _entities.Count; i++)
        {
            var e = _entities[i];
            var p = undo ? _old[i] : _new[i];
            e.Start = p.Start;
            e.End = p.End;
            scene.InvalidateBounds(e);
        }
    }
}

/// <summary>
/// 圆弧起止角编辑单元（EXTEND 用）。直线的延伸能用 <see cref="LineEndpointEditUnit"/> 记端点，
/// 圆弧没有端点坐标、只有起止角，所以要单独存角度：撤销写回旧角、重做写回新角。
/// 存角度而不是「圆心+半径+端点」三件套，因为延伸只改扫角，圆心与半径不变，
/// 记录面越小，撤销就越不可能把别的属性一起冲掉。
/// </summary>
internal sealed class ArcAngleEditUnit : EditUnit
{
    private readonly List<DwgEntity> _entities = new();
    private readonly List<(double Start, double End)> _old = new();
    private readonly List<(double Start, double End)> _new = new();

    public override string Label => $"延伸圆弧 {_entities.Count} 段";

    public override IReadOnlyList<DwgEntity> Affected => _entities;

    public bool Record(DwgEntity entity, double oldStart, double oldEnd, double newStart, double newEnd)
    {
        if (entity.Kind != DwgEntityType.Arc) return false;
        _entities.Add(entity);
        _old.Add((oldStart, oldEnd));
        _new.Add((newStart, newEnd));
        return true;
    }

    public override void Apply(DwgScene scene, bool undo)
    {
        for (int i = 0; i < _entities.Count; i++)
        {
            var e = _entities[i];
            var p = undo ? _old[i] : _new[i];
            e.StartAngle = p.Start;
            e.EndAngle = p.End;
            scene.InvalidateBounds(e);
        }
    }
}

/// <summary>
/// 多段线顶点单元（POLYVERTEX）。延伸多段线的端段时，顶点坐标与凸度要**成对**改动：
/// 弧段端点挪了，扫角就变了，凸度不跟着重算，这段弧的圆心会当场跳位。
/// 因此不用 GripEditUnit（它只存坐标、不存凸度），单独记录「顶点旧/新坐标 + 凸度旧/新值」。
/// <see cref="BulgeIndex"/> 允许为 -1：直线端段延伸只改坐标，凸度保持原值。
/// </summary>
internal sealed class PolyVertexEditUnit : EditUnit
{
    private readonly List<DwgEntity> _entities = new();
    private readonly List<int> _vertexIndices = new();
    private readonly List<int> _bulgeIndices = new();
    private readonly List<Vec2> _oldPoints = new();
    private readonly List<Vec2> _newPoints = new();
    private readonly List<double> _oldBulges = new();
    private readonly List<double> _newBulges = new();

    public override string Label => $"多段线顶点 {_entities.Count} 处";

    public override IReadOnlyList<DwgEntity> Affected => _entities;

    public bool Record(
        DwgEntity entity, int vertexIndex, Vec2 oldPoint, Vec2 newPoint,
        int bulgeIndex, double oldBulge, double newBulge)
    {
        if (entity.Kind is not (DwgEntityType.LwPolyline or DwgEntityType.Polyline2D)) return false;
        if (vertexIndex < 0 || vertexIndex >= entity.Points.Count) return false;

        _entities.Add(entity);
        _vertexIndices.Add(vertexIndex);
        _bulgeIndices.Add(bulgeIndex);
        _oldPoints.Add(oldPoint);
        _newPoints.Add(newPoint);
        _oldBulges.Add(oldBulge);
        _newBulges.Add(newBulge);
        return true;
    }

    public override void Apply(DwgScene scene, bool undo)
    {
        for (int i = 0; i < _entities.Count; i++)
        {
            var e = _entities[i];
            int vi = _vertexIndices[i];
            if (vi >= 0 && vi < e.Points.Count)
                e.Points[vi] = undo ? _oldPoints[i] : _newPoints[i];

            int bi = _bulgeIndices[i];
            if (bi >= 0 && bi < e.Bulges.Count)
                e.Bulges[bi] = undo ? _oldBulges[i] : _newBulges[i];

            scene.InvalidateBounds(e);
        }

        scene.RefreshVisibility();
    }
}

/// <summary>
/// 夹点拖动单元（GRIP）。记录每个被拖夹点的旧/新世界坐标，撤销写回旧点、重做写回新点。
/// 用坐标快照而不是「反算位移」：同一单元里可以混着不同语义的夹点——线端点是拉伸一端、
/// 圆/弧是移圆心、多段线是挪单个顶点，位移在这些场景里含义各不相同。
/// 写回语义统一由 EntityGrip.TryDrag 决定，保证撤销/重做与拖动走同一条路径。
/// </summary>
internal sealed class GripEditUnit : EditUnit
{
    private readonly List<DwgEntity> _entities = new();
    private readonly List<int> _grips = new();
    private readonly List<Vec2> _oldPoints = new();
    private readonly List<Vec2> _newPoints = new();

    public override string Label => $"夹点拉伸 {_entities.Count} 处";

    public override IReadOnlyList<DwgEntity> Affected => _entities;

    public void Record(DwgEntity entity, int gripIndex, Vec2 oldPoint, Vec2 newPoint)
    {
        _entities.Add(entity);
        _grips.Add(gripIndex);
        _oldPoints.Add(oldPoint);
        _newPoints.Add(newPoint);
    }

    public override void Apply(DwgScene scene, bool undo)
    {
        for (int i = 0; i < _entities.Count; i++)
        {
            var e = _entities[i];
            EntityGrip.TryDrag(e, _grips[i], undo ? _oldPoints[i] : _newPoints[i]);
            scene.InvalidateBounds(e);
        }

        // 实体个数没变，但几何变了：可见包围盒与 Fit 都要按新位置算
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

    /// <summary>撤销栈内容，旧→新；历史面板按倒序展示。</summary>
    public IReadOnlyList<EditUnit> UndoItems => _undo;

    /// <summary>重做栈内容，末尾是下一个可重做项。</summary>
    public IReadOnlyList<EditUnit> RedoItems => _redo;

    public EditUnit? StepUndo(DwgScene scene)
    {
        var applied = StepUndoMany(scene, 1);
        return applied.Count > 0 ? applied[0] : null;
    }

    public EditUnit? StepRedo(DwgScene scene)
    {
        var applied = StepRedoMany(scene, 1);
        return applied.Count > 0 ? applied[0] : null;
    }

    /// <summary>
    /// 连续撤销 count 步。只重放、不刷 UI——收尾交给调用方统一做，
    /// 否则点「退 5 步」会在中途触发 5 次重绘与列表重建。
    /// </summary>
    public List<EditUnit> StepUndoMany(DwgScene scene, int count)
    {
        var applied = new List<EditUnit>();
        for (int i = 0; i < count && _undo.Count > 0; i++)
        {
            var unit = _undo[^1];
            _undo.RemoveAt(_undo.Count - 1);
            unit.Apply(scene, undo: true);
            _redo.Add(unit);
            applied.Add(unit);
        }
        return applied;
    }

    public List<EditUnit> StepRedoMany(DwgScene scene, int count)
    {
        var applied = new List<EditUnit>();
        for (int i = 0; i < count && _redo.Count > 0; i++)
        {
            var unit = _redo[^1];
            _redo.RemoveAt(_redo.Count - 1);
            unit.Apply(scene, undo: false);
            _undo.Add(unit);
            applied.Add(unit);
        }
        return applied;
    }

    /// <summary>换图时清空：旧图的实体引用不能留到新图里。</summary>
    public void Clear()
    {
        _undo.Clear();
        _redo.Clear();
    }
}