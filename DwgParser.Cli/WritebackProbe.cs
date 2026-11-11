// AI生成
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

        Console.WriteLine();
        Console.WriteLine("  写回前提：");
        Console.WriteLine(string.Format("    [1] 句柄空间      : {0}",
            hexDigits > 5
                ? "超过 5 位十六进制，AC1015 链首引用宽度需按 BlockHeaderOwnedSync.ChainHeadRefWidth 实测"
                : "5 位十六进制以内，链首宽度大概率装得下（仍以实测为准）"));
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
}