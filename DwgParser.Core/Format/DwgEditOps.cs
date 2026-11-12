// AI生成
namespace DwgParser.Core.Format;

public abstract record EditOp(ulong? Target);

public sealed record SetTextOp(ulong Handle, string Value) : EditOp(Handle);

public sealed record SetAttribOp(ulong Handle, string? Text, string? Tag) : EditOp(Handle);

public sealed record DeleteOp(ulong Handle) : EditOp(Handle);

public sealed record AddMTextOp(double X, double Y, string Value, double Height,
    string? Layer) : EditOp((ulong?)null);

/// <summary>
/// 新增一枚多段线：Points 为逐点 X/Y（成对展开），Closed 定首末是否闭合。
/// 图层本轮不按名指定，新帧沿用图内既有层的取法（见 SyntheticDrawingBuilder.PickStyleAndLayer）。
/// </summary>
public sealed record AddPolylineOp(double[] X, double[] Y, bool Closed,
    string? Layer) : EditOp((ulong?)null);