// AI生成
using DwgParser.Core.IO;

namespace DwgParser.Core.Objects;

public static partial class DwgObjectStreamWriter
{
    private const short TypeArcCode = 0x11;
    private const short TypeCircleCode = 0x12;
    private const short TypeLwPolylineCode = 0x4D;

    /// <summary>
    /// 既有实体的几何段整段替换（moveEntity / setRadius / setEndpoint / movePolylineVertex 用）。
    /// 命中且类型对得上时写新几何并返回 true，调用方随即跳过源几何搬运；未命中返回 false，仍走原 Carry 路径。
    /// 口径与合成帧几何 body 成对——Line/Circle/Arc/LwPolyline 四族共用同一套 writer，不引入第二套几何描述。
    /// 含字符串流的对象一律不替换：字符串段紧邻几何段，无法只换几何而保真。
    /// </summary>
    private static bool TryWriteReplacedGeometry(BitWriter body, DwgObjectRecord rec)
    {
        var g = WriteSideEdits.GeometryEditFor(rec.Handle);
        if (g is null) return false;
        if (rec.StringFields.Count > 0) return false;
        switch (g.Kind)
        {
            case SynthEntityKind.Line when rec.LogicalType == TypeLine && g.Line is { } ln:
                WriteSyntheticLineBody(body, ln);
                break;
            case SynthEntityKind.Circle when rec.LogicalType == TypeCircleCode && g.Circle is { } ci:
                WriteSyntheticCircleBody(body, ci);
                break;
            case SynthEntityKind.Arc when rec.LogicalType == TypeArcCode && g.Arc is { } ar:
                WriteSyntheticArcBody(body, ar);
                break;
            case SynthEntityKind.LwPolyline when rec.LogicalType == TypeLwPolylineCode
                                                  && g.Polyline is { } pl:
                WriteSyntheticPolylineBody(body, pl);
                break;
            default:
                return false;
        }
        WriteSideEdits.ConsumeGeometryEdit(rec.Handle);
        return true;
    }

    /// <summary>
    /// 允许对「既有实体」重编码几何段的前置条件：已完整解码、无字符串流、
    /// 且类型落在本轮实证过的四族（Line/Circle/Arc/LwPolyline）之内。
    /// 同版本也放行——这是几何替换唯一能落到帧上的通路（否则走原字节搬运）。
    /// </summary>
    private static bool CanReencodeGeometry(DwgObjectRecord rec)
        => rec.CanReencodeEntity && rec.StringFields.Count == 0
           && rec.LogicalType is TypeLine or TypeCircleCode or TypeArcCode or TypeLwPolylineCode;

    /// <summary>
    /// MTEXT 插入点改写的放行条件：已完整解码、类型确为 MTEXT、几何前缀与尾段都已捕获、
    /// 串捕获恰一枚（正文）。这四样齐了，整段 body 才有确定的读写成对口径；
    /// 缺任何一条都退回去走原字节搬运（宁可不落盘，也不赌段位）。
    /// </summary>
    private static bool CanReencodeMTextInsert(DwgObjectRecord rec)
        => rec.CanReencodeEntity && rec.LogicalType == TypeMText && rec.HasMTextPrefix
           && rec.MTextTailBitLen > 0 && rec.StringFields.Count == 1;
}