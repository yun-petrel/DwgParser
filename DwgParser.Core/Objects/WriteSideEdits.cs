// AI生成
﻿namespace DwgParser.Core.Objects;

internal static class WriteSideEdits
{
    public static bool ObjectStreamEdited { get; private set; }

    public static readonly HashSet<ulong> DroppedHandles = new();

    public static bool IsDropped(ulong handle)
        => DroppedHandles.Contains(handle) || OracleFrameBypass.DropHandles.Contains(handle);

    public static IEnumerable<ulong> AllDropped()
    {
        foreach (var h in DroppedHandles) yield return h;
        foreach (var h in OracleFrameBypass.DropHandles)
            if (!DroppedHandles.Contains(h)) yield return h;
    }

    public static void MarkDropped(ulong handle) => DroppedHandles.Add(handle);

    public static bool HasPendingChanges
        => ObjectStreamEdited || OracleFrameBypass.HasPendingDrops
           || DroppedHandles.Count > 0 || AttributeEdits.Count > 0
           || GeometryEdits.Count > 0 || MTextInsertEdits.Count > 0;

    /// <summary>
    /// 既有实体的几何段整段替换登记：写侧在重编码 body 时用它取代源几何搬运，
    /// 其余段（own handle / EED / common entity data）仍按原口径搬运，故帧内其它位不变。
    /// 仅接受无字符串流的 Line/Circle/Arc/LwPolyline（见 <see cref="GeometryEdit"/>）。
    /// </summary>
    public sealed record GeometryEdit(SynthEntityKind Kind, SyntheticLine? Line,
        SyntheticCircle? Circle, SyntheticArc? Arc, SyntheticPolyline? Polyline = null);

    private static readonly Dictionary<ulong, GeometryEdit> GeometryEdits = new();

    public static bool HasGeometryEdits => GeometryEdits.Count > 0;

    public static void MarkGeometryEdited(ulong handle, GeometryEdit edit)
        => GeometryEdits[handle] = edit;

    public static GeometryEdit? GeometryEditFor(ulong handle)
        => GeometryEdits.TryGetValue(handle, out var e) ? e : null;

    public static void ConsumeGeometryEdit(ulong handle) => GeometryEdits.Remove(handle);

    public static IReadOnlyCollection<ulong> UnappliedGeometryEdits => GeometryEdits.Keys;

    public static void ClearGeometryEdits() => GeometryEdits.Clear();

    /// <summary>
    /// 既有 MTEXT 的插入点改写登记（setMTextInsert 用）。与 <see cref="GeometryEdit"/> 分开：
    /// 几何段替换通路按「无字符串流」闸拒绝，而 MTEXT 必有正文串，只能走 body 整段重编码那一支；
    /// 这里只存新插入点的 X/Y，Z 由写侧从源记录原样带走。
    /// </summary>
    public sealed record MTextInsertEdit(double X, double Y);

    private static readonly Dictionary<ulong, MTextInsertEdit> MTextInsertEdits = new();

    public static bool HasMTextInsertEdits => MTextInsertEdits.Count > 0;

    public static void MarkMTextInsertEdited(ulong handle, MTextInsertEdit edit)
        => MTextInsertEdits[handle] = edit;

    public static MTextInsertEdit? MTextInsertEditFor(ulong handle)
        => MTextInsertEdits.TryGetValue(handle, out var e) ? e : null;

    public static void ConsumeMTextInsertEdit(ulong handle) => MTextInsertEdits.Remove(handle);

    public static IReadOnlyCollection<ulong> UnappliedMTextInsertEdits => MTextInsertEdits.Keys;


    public sealed record StringFieldEdit(int FieldIndex, string Value);

    private static readonly Dictionary<ulong, List<StringFieldEdit>> AttributeEdits = new();

    public static bool HasAttributeEdits => AttributeEdits.Count > 0;

    public static void MarkAttributeEdited(ulong handle, IReadOnlyList<StringFieldEdit> edits)
        => AttributeEdits[handle] = new List<StringFieldEdit>(edits);

    public static IReadOnlyList<StringFieldEdit> AttributeEditsFor(ulong handle)
        => AttributeEdits.TryGetValue(handle, out var e) ? e : Array.Empty<StringFieldEdit>();

    public static void NoteFieldEmitted(ulong handle, int fieldIndex)
    {
        if (!AttributeEdits.TryGetValue(handle, out var list)) return;
        list.RemoveAll(e => e.FieldIndex == fieldIndex);
        if (list.Count == 0) AttributeEdits.Remove(handle);
    }

    public static void ConsumeAttributeEdit(ulong handle) => AttributeEdits.Remove(handle);

    public static IReadOnlyCollection<ulong> UnappliedAttributeEdits => AttributeEdits.Keys;

    public static void ClearAttributeEdits() => AttributeEdits.Clear();

    public static void MarkObjectStreamEdited() => ObjectStreamEdited = true;

    public static DwgObjectReader.WalkResult? EditedWalk { get; private set; }

    public static void SetEditedWalk(DwgObjectReader.WalkResult walk) => EditedWalk = walk;

    public static void Reset()
    {
        ObjectStreamEdited = false;
        EditedWalk = null;
        AttributeEdits.Clear();
        GeometryEdits.Clear();
        MTextInsertEdits.Clear();
        DroppedHandles.Clear();
    }
}
