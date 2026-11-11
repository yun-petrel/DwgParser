// AI生成
using DwgParser.Core;
using DwgParser.Core.Format;
using DwgParser.Core.Objects;

namespace DwgParser.Cli;

/// <summary>
/// 只读「落盘可行性画像」：只回答「这份图纸若要把前端编辑写回 DWG，前提条件是否具备」，
/// 不写任何文件、不改任何状态。方案与依据见 docs/decisions/ADR-001-frontend-edits-writeback.md。
/// </summary>
internal static class WritebackProbe
{
    public static int Run(string path)
    {
        DwgDocument doc;
        try
        {
            doc = DwgDocument.Load(path);
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine("加载失败: " + ex.Message);
            return 1;
        }

        var records = doc.ObjectRecords;
        var entities = doc.Entities;

        ulong maxHandle = 0;
        foreach (var r in records)
            if (r.Handle > maxHandle) maxHandle = r.Handle;
        foreach (var e in entities)
            if (e.Handle > maxHandle) maxHandle = e.Handle;

        int bits = BitWidth(maxHandle);
        int hexDigits = (bits + 3) / 4;

        Console.WriteLine("落盘可行性画像: " + path);
        Console.WriteLine(new string('=', 72));
        Console.WriteLine("  版本              : " + doc.VersionName);
        Console.WriteLine("  记录数            : " + records.Count);
        Console.WriteLine("  已解码实体        : " + entities.Count);
        Console.WriteLine(string.Format("  最大句柄          : 0x{0:X}（{1} 位十六进制 / {2} bit）",
            maxHandle, hexDigits, bits));
        Console.WriteLine(string.Format("  追加对象句柄起点  : 0x{0:X}（最大句柄 + 1）", maxHandle + 1));

        PrintEntityKinds(entities);
        PrintRecordTypes(records);
        PrintChainHeadWidth(doc, maxHandle);

        Console.WriteLine();
        Console.WriteLine("  写回前提：");
        Console.WriteLine(string.Format("    [1] 句柄空间      : {0} 位十六进制（AC1015 的链首容量见上方实测行）",
            hexDigits));
        Console.WriteLine("    [2] 新对象 owned  : 缺口（新记录须登记 BlockHeaderOwnedSync，否则回读即判孤儿丢弃）");
        Console.WriteLine("    [3] 写侧补丁登记  : CLI 不可见（WriteSideEdits 为 internal），前端编辑不改变记录指纹");
        Console.WriteLine("    说明：本探针只读，不验证 [2][3] 是否已落地，仅报告现状所需的判断依据。");
        return 0;
    }

    private static void PrintEntityKinds(IReadOnlyList<IEntity> entities)
    {
        if (entities.Count == 0) return;
        var ranked = entities
            .GroupBy(e => e.Kind)
            .Select(g => new { Kind = g.Key, Count = g.Count() })
            .OrderByDescending(x => x.Count)
            .ThenBy(x => x.Kind.ToString())
            .Take(8)
            .ToList();

        Console.Write("  实体类型分布      : ");
        Console.WriteLine(string.Join("  ", ranked.Select(x => x.Kind + "=" + x.Count)));
    }

    private static void PrintRecordTypes(IReadOnlyList<DwgObjectRecord> records)
    {
        if (records.Count == 0) return;
        var ranked = records
            .GroupBy(r => r.TypeCode)
            .Select(g => new { Code = g.Key, Count = g.Count() })
            .OrderByDescending(x => x.Count)
            .ThenBy(x => x.Code)
            .Take(5)
            .ToList();

        Console.Write("  记录类型码(top5)  : ");
        Console.WriteLine(string.Join("  ", ranked.Select(x => x.Code + "=" + x.Count)));
    }

    private static int BitWidth(ulong value)
    {
        int bits = 0;
        while (value > 0)
        {
            bits++;
            value >>= 1;
        }
        return bits;
    }

    /// <summary>
    /// AC1015 块头 owned 向量的链首里，句柄引用字段的实际位宽——这是「新建对象能否落盘」的硬墙：
    /// 装不下新句柄时写侧 TryRetargetChainHead 返回 null，追加对象整体失败。
    /// 宽度按字节返回（BlockHeaderOwnedSync 的口径），这里换算成十六进制位数给人看。
    /// </summary>
    private static void PrintChainHeadWidth(DwgDocument doc, ulong maxHandle)
    {
        if (doc.Version != DwgVersion.AC1015)
        {
            Console.WriteLine("  链首宽度(AC1015)  : 不适用（仅 AC1015 的块头句柄流受此约束）");
            return;
        }

        var raw = doc.RawFile;
        if (raw is null || raw.Length == 0)
        {
            Console.WriteLine("  链首宽度(AC1015)  : 源字节为空，无法实测");
            return;
        }

        const short typeBlockHeader = 0x31;
        int count = 0, minBytes = int.MaxValue, maxBytes = 0;
        foreach (var r in doc.ObjectRecords)
        {
            if (r.LogicalType != typeBlockHeader) continue;

            int n = BlockHeaderOwnedSync.ChainHeadRefWidth(raw, r);
            if (n <= 0) continue;

            count++;
            if (n < minBytes) minBytes = n;
            if (n > maxBytes) maxBytes = n;
        }

        if (count == 0)
        {
            Console.WriteLine("  链首宽度(AC1015)  : 未找到可解析的块头句柄流");
            return;
        }

        ulong next = maxHandle + 1;
        bool fits = (next >> (maxBytes * 8)) == 0;
        Console.WriteLine(string.Format(
            "  链首宽度(AC1015)  : {0}..{1} 位十六进制（块头 {2} 个）",
            minBytes * 2, maxBytes * 2, count));
        Console.WriteLine(string.Format(
            "  追加起点可装下    : {0}（0x{1:X} 需 {2} 位，链首最多 {3} 位）",
            fits ? "是" : "否", next, HexDigits(next), maxBytes * 2));
    }

    private static int HexDigits(ulong value) => (BitWidth(value) + 3) / 4;
}