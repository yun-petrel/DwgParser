// AI生成
using System.Reflection;
using DwgParser.Core;
using DwgParser.Core.Objects;
using DwgParser.Core.Format;
using DwgParser.Rendering;
using DwgParser.Core.Render;

if (args.Length >= 2 && args[0] == "hv")
{
    var doc = DwgParser.Core.Format.DwgDocument.Load(args[1]);
    var sec = doc.Sections.FirstOrDefault(s2 => (s2.Name == "Header" || s2.Name == "AcDb:Header") && s2.Data is { Length: > 32 });
    if (sec is null) { Console.WriteLine("无 Header 节"); return 1; }
    try
    {
        var v = DwgParser.Core.Format.HeaderVarsCodec.Decode(sec.Data!, doc.Version);
        foreach (var k in new[] { "LTSCALE", "CELTSCALE", "PSLTSCALE", "TEXTSIZE", "TRACEWID" })
            Console.WriteLine($"{k} = {v.GetValueOrDefault(k)}");
    }
    catch (Exception ex)
    {
        Console.WriteLine("解码失败: " + ex.Message);
        return 1;
    }
    return 0;
}

int _fail = 0, _total = 0;

void Ok(bool cond, string name)
{
    _total++;
    if (!cond) { _fail++; Console.WriteLine($"  [FAIL] {name}"); }
}

Console.WriteLine("== codec 注册表全量 ==");
var versions = Enum.GetValues<DwgVersion>();
short[] entityCodes =
[
    DwgObjectReader.TypeText, DwgObjectReader.TypeAttrib, DwgObjectReader.TypeAttDef,
    DwgObjectReader.TypeBlockEntity, DwgObjectReader.TypeEndBlk, DwgObjectReader.TypeSeqEnd,
    DwgObjectReader.TypeInsert, DwgObjectReader.TypeMInsert, DwgObjectReader.TypeVertex2D,
    DwgObjectReader.TypePolyline2D, DwgObjectReader.TypeArc, DwgObjectReader.TypeCircle,
    DwgObjectReader.TypeLine, DwgObjectReader.TypePoint, DwgObjectReader.Type3dFace,
    DwgObjectReader.TypeSolid, DwgObjectReader.TypeTrace, DwgObjectReader.TypeMText,
    DwgObjectReader.TypeDimOrdinate, DwgObjectReader.TypeDimLinear, DwgObjectReader.TypeDimAligned,
    DwgObjectReader.TypeDimAng3pt, DwgObjectReader.TypeDimAng2ln, DwgObjectReader.TypeDimRadius,
    DwgObjectReader.TypeDimDiameter, DwgObjectReader.TypeEllipse, DwgObjectReader.TypeSpline,
    DwgObjectReader.TypeRegion, DwgObjectReader.TypeSolid3d, DwgObjectReader.TypeBody,
    DwgObjectReader.TypeRay, DwgObjectReader.TypeXLine, DwgObjectReader.TypeLeader,
    DwgObjectReader.TypeTolerance, DwgObjectReader.TypeMline, DwgObjectReader.TypeViewport,
    DwgObjectReader.TypeLwPolyline, DwgObjectReader.TypeHatch, DwgObjectReader.TypeTable,
    DwgObjectReader.TypeMLeader,
];
foreach (var code in entityCodes)
    foreach (var v in versions)
        Ok(EntityCodecRegistry.Default.Resolve(code, v) is not null,
           $"0x{code:X} @ {v} 未注册 codec");

Console.WriteLine("== 渲染注册表全量表态 ==");
DwgEntityType[] rasterStructural =
    [DwgEntityType.Unknown, DwgEntityType.Vertex2D, DwgEntityType.SeqEnd,
     DwgEntityType.BlockHeader, DwgEntityType.EndBlk, DwgEntityType.Block, DwgEntityType.Insert];
DwgEntityType[] svgStructural =
    [.. rasterStructural, DwgEntityType.Point, DwgEntityType.Ellipse, DwgEntityType.Hatch,
     DwgEntityType.Table, DwgEntityType.MLeader, DwgEntityType.PointSequence];
foreach (DwgEntityType k in Enum.GetValues<DwgEntityType>())
{
    if (svgStructural.Contains(k))
        Ok(EntityRenderRegistry.ForSvg(k) is null, $"ForSvg({k}) 应为结构性 null");
    else
        Ok(EntityRenderRegistry.ForSvg(k) is not null, $"ForSvg({k}) 缺 renderer");
    if (rasterStructural.Contains(k))
        Ok(EntityRenderRegistry.For(k) is null, $"For({k}) 应为结构性 null");
    else
        Ok(EntityRenderRegistry.For(k) is not null, $"For({k}) 缺 renderer");
}

Console.WriteLine("== 实体集合语义 ==");
var owned = new EntityCollection();
var e1 = new DwgEntity { Handle = 0x11 };
var e2 = new DwgEntity { Handle = 0x22, OwnerHandle = 0x99 };
owned.Add(e1);
owned.Add(e2);
Ok(owned.Count == 2, "Add 后 Count");
Ok(owned.Find(0x11) == e1, "Find 命中");
Ok(owned.Find(0x33) is null, "Find 未命中");
var dup = new DwgEntity { Handle = 0x11 };
owned.Add(dup);
Ok(owned.Find(0x11) == e1 && owned.Count == 3, "句柄重复先登优先");
Ok(owned.Remove(0x11) && owned.Find(0x11) is null, "Remove 返回真并移除");
Ok(!owned.Remove(0x11), "重复 Remove 返回假");
Ok(owned.OfOwner(0x99).SequenceEqual([e2]), "OfOwner 分组");
owned.Invalidate();
Ok(owned.Find(0x22) is null && owned.Count == 2, "Invalidate 清派生索引");

var src = new List<IEntity>();
var attached = EntityCollection.Attach(src);
var a1 = new DwgEntity { Handle = 0xA1, OwnerHandle = 0x7 };
src.Add(a1);
Ok(attached.Find(0xA1) == a1, "附着: 源 Add 后 Find 可见");
var a2 = new DwgEntity { Handle = 0xA2, OwnerHandle = 0x7 };
src.Add(a2);
Ok(attached.Find(0xA2) == a2, "附着: 二次 Add 后脏检重建");
Ok(attached.Count == 2 && attached.Items.Count == 2, "附着 Items 即源列表");
src.RemoveAt(0);
Ok(attached.Find(0xA1) is null && attached.Count == 1, "附着: 源 Remove 后索引跟进");
Ok(attached.OfOwner(0x7).SequenceEqual([a2]), "附着 OfOwner 活分组");
try { attached.Add(new DwgEntity { Handle = 1 }); Ok(false, "附着 Add 应显式炸"); }
catch (InvalidOperationException) { Ok(true, "附着 Add 显式炸"); }
try { attached.Remove(0xA2); Ok(false, "附着 Remove 应显式炸"); }
catch (InvalidOperationException) { Ok(true, "附着 Remove 显式炸"); }

Console.WriteLine("== 族模型默认值（历史初始化器锁定） ==");
var de = new DwgEntity { Handle = 1 };
Ok(de.WidthFactor == 1.0, "WidthFactor=1.0");
Ok(de.ScaleX == 1.0 && de.ScaleY == 1.0 && de.ScaleZ == 1.0, "Scale*=1.0");
Ok(de.LineSpacingFactor == 1.0, "LineSpacingFactor=1.0");
Ok(de.AttIsLockedInBlock == -1 && de.AttKeepDuplicateRecords == -1 && de.AttMTextType == -1, "Att*=-1");
Ok(de.ColorIndex == 256 && de.ExtrusionZ == 1.0, "公共字段默认");
Ok(de.TextValue == "" && de.DimSubtype == "" && de.Name == "", "字符串默认空");
Ok(de.Points.Count == 0 && de.Bulges.Count == 0, "列表惰性空");
de.Points.Add(new Vec2(1, 2));
Ok(new DwgEntity { Handle = 2 }.Points.Count == 0, "实例间列表不共享");

Console.WriteLine("== 版本分派旗标（codec Create 抽查） ==");
var mt15 = EntityCodecRegistry.Default.Resolve(DwgObjectReader.TypeMText, DwgVersion.AC1015)!.Create(1, DwgObjectReader.TypeMText, DwgVersion.AC1015);
var mt32 = EntityCodecRegistry.Default.Resolve(DwgObjectReader.TypeMText, DwgVersion.AC1032)!.Create(2, DwgObjectReader.TypeMText, DwgVersion.AC1032);
Ok(mt15 is MTextAcR2000, "MText@AC1015 → MTextAcR2000");
Ok(mt32 is MTextAcR2018Plus, "MText@AC1032 → MTextAcR2018Plus");
var sp27 = EntityCodecRegistry.Default.Resolve(DwgObjectReader.TypeSpline, DwgVersion.AC1027)!.Create(3, DwgObjectReader.TypeSpline, DwgVersion.AC1027);
Ok(sp27 is SplineAcR2013Plus, "Spline@AC1027 → SplineAcR2013Plus");
var face = EntityCodecRegistry.Default.Resolve(DwgObjectReader.Type3dFace, DwgVersion.AC1015)!.Create(4, DwgObjectReader.Type3dFace, DwgVersion.AC1015);
var solid = EntityCodecRegistry.Default.Resolve(DwgObjectReader.TypeSolid, DwgVersion.AC1015)!.Create(5, DwgObjectReader.TypeSolid, DwgVersion.AC1015);
Ok(face is FaceEntity, "3dFace 分型正确");
Ok(face.Kind == DwgEntityType.Unknown, "约定: Kind 由 ReadBody/ReadGeometry 设置（创建态 Unknown）");
Ok(solid is SolidEntity, "Solid 分型正确");
var dim = EntityCodecRegistry.Default.Resolve(DwgObjectReader.TypeDimRadius, DwgVersion.AC1015)!.Create(6, DwgObjectReader.TypeDimRadius, DwgVersion.AC1015);
Ok(dim is DimensionRadius, "DIMENSION 子码 0x19 → DimensionRadius");

Console.WriteLine("== 编辑契约拒绝判据 ==");
DwgObjectRecord Rec(ulong h) { var r = new DwgObjectRecord(); r.Handle = h; return r; }
var walk = new DwgObjectReader.WalkResult();
var mtext = new DwgEntity { Handle = 0x101, Kind = DwgEntityType.MText, TextValue = "原文" };
var rec1 = Rec(0x101);
rec1.StringFields.Add(new DwgObjectRecord.StringField(0, 8, "原文"));
walk.Entities.Add(mtext);
walk.Records.Add(rec1);
Ok(DwgEditor.TextRejection(walk, 0x101, "新值") is null, "setText: MText+串捕获一致 → 放行");
Ok(DwgEditor.DeleteRejection(walk, 0x101) is null, "delete: 有记录无引用 → 放行");
Ok(DwgEditor.DeleteRejection(walk, 0x102) != null, "delete: 射程外句柄 → 拒");
Ok(DwgEditor.TextRejection(walk, 0x102, "x") != null, "setText: 射程外句柄 → 拒");
var line103 = new DwgEntity { Handle = 0x103, Kind = DwgEntityType.Line };
walk.Entities.Add(line103);
Ok(DwgEditor.TextRejection(walk, 0x103, "x") != null, "setText: 非 TEXT/MTEXT 族 → 拒");
var ins = new DwgEntity { Handle = 0x104, Kind = DwgEntityType.Insert };
walk.Entities.Add(ins);
walk.Records.Add(Rec(0x104));
Ok(DwgEditor.DeleteRejection(walk, 0x104) != null, "delete: 结构宿主（INSERT）→ 拒");
var erased = new DwgEntity { Handle = 0x105, Kind = DwgEntityType.MText, IsErased = true };
walk.Entities.Add(erased);
Ok(DwgEditor.DeleteRejection(walk, 0x105) != null, "delete: 已擦除实体 → 拒");
var m2 = new DwgEntity { Handle = 0x106, Kind = DwgEntityType.MText, TextValue = "正文A" };
var rec2 = Rec(0x106);
rec2.StringFields.Add(new DwgObjectRecord.StringField(0, 8, "正文B"));
walk.Entities.Add(m2);
walk.Records.Add(rec2);
Ok(DwgEditor.TextRejection(walk, 0x106, "x") != null, "setText: 串捕获与正文不一致（序位不可信）→ 拒");
var m3 = new DwgEntity { Handle = 0x107, Kind = DwgEntityType.MText, TextValue = "无记录" };
walk.Entities.Add(m3);
Ok(DwgEditor.TextRejection(walk, 0x107, "x") != null, "setText: 无对应记录 → 拒");
var attr = new DwgEntity { Handle = 0x108, Kind = DwgEntityType.Attrib, TextValue = "值1", Tag = "TAG1" };
var rec3 = Rec(0x108);
rec3.StringFields.Add(new DwgObjectRecord.StringField(0, 8, "值1"));
rec3.StringFields.Add(new DwgObjectRecord.StringField(8, 8, "TAG1"));
walk.Entities.Add(attr);
walk.Records.Add(rec3);
Ok(DwgEditor.AttribRejection(walk, 0x108) is null, "setAttrib: 正文+标记两枚捕获一致 → 放行");
Ok(DwgEditor.AttribRejection(walk, 0x101) != null, "setAttrib: 非 ATTRIB → 拒");
var rec4 = Rec(0x109);
rec4.StringFields.Add(new DwgObjectRecord.StringField(0, 8, "只有一枚"));
var attr2 = new DwgEntity { Handle = 0x109, Kind = DwgEntityType.Attrib, TextValue = "只有一枚" };
walk.Entities.Add(attr2);
walk.Records.Add(rec4);
Ok(DwgEditor.AttribRejection(walk, 0x109) != null, "setAttrib: 串捕获不足两枚 → 拒");
var host = new DwgEntity { Handle = 0x110, Kind = DwgEntityType.MText, TextValue = "被指向", OwnerHandle = 0x111 };
walk.Entities.Add(host);
walk.Records.Add(Rec(0x110));
var recH = Rec(0x111);
recH.BlockOwnedHandles = new List<ulong> { 0x110UL };
walk.Entities.Add(new DwgEntity { Handle = 0x111, Kind = DwgEntityType.Line });
walk.Records.Add(recH);
var recX = Rec(0x112);
recX.BlockOwnedHandles = new List<ulong> { 0x110UL };
walk.Entities.Add(new DwgEntity { Handle = 0x112, Kind = DwgEntityType.Line });
walk.Records.Add(recX);
Ok(DwgEditor.DeleteRejection(walk, 0x110) != null, "delete: 被非宿主 owned 向量指向 → 拒");
Ok(DwgEditor.DeleteRejection(walk, 0x113) != null, "delete: 无记录实体 → 拒（对照宿主向量豁免）");

Console.WriteLine("== SoftwareRasterizer 冒烟（painter 键全分派） ==");
var smoke = new List<IEntity>
{
    new DwgEntity { Handle = 1, Kind = DwgEntityType.Line, Start = new Vec2(10, 10), End = new Vec2(90, 90) },
    new DwgEntity { Handle = 2, Kind = DwgEntityType.Circle, Center = new Vec2(50, 50), Radius = 20 },
    new DwgEntity { Handle = 3, Kind = DwgEntityType.Arc, Center = new Vec2(50, 50), Radius = 15, StartAngle = 0, EndAngle = 1.5 },
    new DwgEntity { Handle = 4, Kind = DwgEntityType.Point, Start = new Vec2(30, 30) },
    new DwgEntity { Handle = 5, Kind = DwgEntityType.Solid, Corners = { new Vec2(10, 80), new Vec2(30, 80), new Vec2(30, 95), new Vec2(10, 95) } },
    new DwgEntity { Handle = 6, Kind = DwgEntityType.LwPolyline, Points = { new Vec2(5, 5), new Vec2(40, 8), new Vec2(45, 40) }, Closed = true },
    new DwgEntity { Handle = 7, Kind = DwgEntityType.PointSequence, Points = { new Vec2(60, 10), new Vec2(80, 30), new Vec2(70, 50) } },
    new DwgEntity { Handle = 8, Kind = DwgEntityType.Hatch, SolidFill = true, Points = { new Vec2(50, 60), new Vec2(90, 62), new Vec2(88, 90), new Vec2(52, 88) } },
    new DwgEntity { Handle = 9, Kind = DwgEntityType.Ellipse, Center = new Vec2(25, 50), Radius = 12, WidthFactor = 0.5 },
    new DwgEntity { Handle = 10, Kind = DwgEntityType.Viewport, Center = new Vec2(20, 20), Height = 10, VportWidth = 15 },
    new TableAcR2010Plus { Handle = 11, Kind = DwgEntityType.Table, Start = new Vec2(55, 55), TableRows = 1, TableColumns = 1 },
    new DwgEntity { Handle = 12, Kind = DwgEntityType.MLeader },
    new DwgEntity { Handle = 99 },
};
((TableEntity)smoke[10]).ColWidths.Add(20);
((TableEntity)smoke[10]).RowHeights.Add(10);
var rast = new SoftwareRasterizer(200, 200);
rast.Buffer.SetPixel(100, 100, 0, 0, 0);
int probe1 = rast.Buffer.Pixels.Count(b => b != 255);
rast.Render(smoke);
int probe2 = rast.Buffer.Pixels.Count(b => b != 255);
var solo = new SoftwareRasterizer(200, 200);
solo.Render(new List<IEntity> { smoke[0] });
var lineEnt = (DwgEntity)smoke[0];
var hex = RenderContext.Color(lineEnt);
var (pr, pg, pb) = PxMath.ParseColor(hex);
var (mr, mg, mb) = RenderInk.Map(pr, pg, pb);
var pf = typeof(SoftwareRasterizer).GetField("_painters", BindingFlags.NonPublic | BindingFlags.Instance);
var dict = (System.Collections.IDictionary)pf!.GetValue(solo)!;
var spType = typeof(SoftwareRasterizer).GetNestedType("SoftPaint", BindingFlags.NonPublic | BindingFlags.Instance)!;
var sp = Activator.CreateInstance(spType, lineEnt, null,
    (Func<double, double, double>)((x, y) => 100), (Func<double, double, double>)((x, y) => 100),
    2.0, (byte)0, (byte)0, (byte)0, 1);
((Delegate)dict[DwgEntityType.Line]!).DynamicInvoke(sp);
var mt = typeof(SoftwareRasterizer).GetMethod("MakeTransform", BindingFlags.NonPublic | BindingFlags.Instance);
var tup = mt!.Invoke(solo, new object[] { 5.0, 5.0, 90.0, 95.0 })!;
var (txF, tyF, scV) = ((Func<double, double, double>, Func<double, double, double>, double))tup;
var sp2 = Activator.CreateInstance(spType, lineEnt, null, txF, tyF, scV, (byte)0, (byte)0, (byte)0, 1);
((Delegate)dict[DwgEntityType.Line]!).DynamicInvoke(sp2);
var blank = new SoftwareRasterizer(200, 200);
blank.Render(new List<IEntity>());
int ink = 0;
for (int i = 0; i < rast.Buffer.Pixels.Length; i++)
    if (rast.Buffer.Pixels[i] != 255) ink++;
int blankInk = 0;
for (int i = 0; i < blank.Buffer.Pixels.Length; i++)
    if (blank.Buffer.Pixels[i] != 255) blankInk++;
Ok(blankInk == 0, "空列表渲染 = 纯白底");
Ok(ink > 1000, $"实体渲染有墨（非白字节 {ink} > 1000）");
Console.WriteLine("== 拾取几何（WinForms EntityHitTest.DistanceTo） ==");
var hl = new DwgEntity { Handle = 1, Kind = DwgEntityType.Line, Start = new Vec2(0, 0), End = new Vec2(10, 0) };
Ok(DwgParser.WinForms.EntityHitTest.DistanceTo(hl, 5, 0) == 0, "Line 线上点距离 0");
Ok(Math.Abs(DwgParser.WinForms.EntityHitTest.DistanceTo(hl, 5, 5) - 5) < 1e-9, "Line 中垂 5 单位");
Ok(Math.Abs(DwgParser.WinForms.EntityHitTest.DistanceTo(hl, -3, 0) - 3) < 1e-9, "Line 端外投影钳制");
var hp = new DwgEntity { Handle = 2, Kind = DwgEntityType.Point, Start = new Vec2(3, 4) };
Ok(Math.Abs(DwgParser.WinForms.EntityHitTest.DistanceTo(hp, 0, 0) - 5) < 1e-9, "Point 3-4-5");
var hc = new DwgEntity { Handle = 3, Kind = DwgEntityType.Circle, Center = new Vec2(0, 0), Radius = 10 };
Ok(DwgParser.WinForms.EntityHitTest.DistanceTo(hc, 10, 0) == 0, "Circle 圆周上 0");
Ok(Math.Abs(DwgParser.WinForms.EntityHitTest.DistanceTo(hc, 0, 0) - 10) < 1e-9, "Circle 圆心距离=半径");
var ha = new DwgEntity { Handle = 4, Kind = DwgEntityType.Arc, Center = new Vec2(0, 0), Radius = 10, StartAngle = 0, EndAngle = Math.PI / 2 };
Ok(DwgParser.WinForms.EntityHitTest.DistanceTo(ha, 10 * Math.Cos(0.5), 10 * Math.Sin(0.5)) < 1e-6, "Arc 弧上点 0");
Ok(DwgParser.WinForms.EntityHitTest.DistanceTo(ha, 10 * Math.Cos(3), 10 * Math.Sin(3)) > 1, "Arc 弧外同圆点不命中");
var hp2 = new DwgEntity { Handle = 5, Kind = DwgEntityType.LwPolyline, Points = { new Vec2(0, 0), new Vec2(10, 0), new Vec2(10, 10) } };
Ok(DwgParser.WinForms.EntityHitTest.DistanceTo(hp2, 10, 5) == 0, "LwPolyline 边上 0");
var hq = new DwgEntity { Handle = 6, Kind = DwgEntityType.PointSequence, Points = { new Vec2(0, 0), new Vec2(10, 10) } };
Ok(DwgParser.WinForms.EntityHitTest.DistanceTo(hq, 5, 5) < 1e-9, "PointSequence 段上 0");

Console.WriteLine("== 偏移几何（EntityOffset 含圆弧段多段线） ==");
// 全直线段回归：边长 10 的正方形向外偏 2，四个角点都应外移 2
var sq = new DwgEntity { Handle = 20, Kind = DwgEntityType.LwPolyline, Closed = true };
sq.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(10, 0), new Vec2(10, 10), new Vec2(0, 10) });
for (int i = 0; i < 4; i++) sq.Bulges.Add(0);
Ok(DwgParser.WinForms.EntityOffset.CanOffset(sq), "正方形：可偏移");
var offSq = DwgParser.WinForms.EntityOffset.Offset(sq, new Vec2(-2, -2));
Ok(offSq is not null, "正方形：返回副本");
Ok(offSq!.Points.Count == 4, "正方形：闭合仍为 4 顶点");
Ok(Math.Abs(offSq.Points[0].X + 2) < 1e-9 && Math.Abs(offSq.Points[0].Y + 2) < 1e-9, "正方形：左下角外移到 (-2,-2)");

// 含圆弧段：四条 90 度弧拼成的整圆（圆角矩形的极限形态），每段凸度 tan(45/2)
var ring = new DwgEntity { Handle = 21, Kind = DwgEntityType.LwPolyline, Closed = true };
ring.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(10, 0), new Vec2(10, 10), new Vec2(0, 10) });
double bulge90 = Math.Tan(Math.PI / 8);
for (int i = 0; i < 4; i++) ring.Bulges.Add(bulge90);
Ok(DwgParser.WinForms.EntityOffset.CanOffset(ring), "含弧多段线：可偏移");
double ringR = 10.0 / (2 * Math.Sin(Math.PI / 4));            // 每段 90 度弧的半径
var throughOnInner = new Vec2(5, 5 - (ringR - 1));             // 落在内偏 1 后的弧上
var offRing = DwgParser.WinForms.EntityOffset.Offset(ring, throughOnInner);
Ok(offRing is not null, "含弧多段线：返回副本");
Ok(offRing!.Points.Count == 4, "含弧多段线：顶点数不变");
bool radiusOk = true, bulgeOk = true;
foreach (var pt in offRing.Points)
{
    double d = Math.Sqrt((pt.X - 5) * (pt.X - 5) + (pt.Y - 5) * (pt.Y - 5));
    if (Math.Abs(d - (ringR - 1)) > 1e-6) radiusOk = false;
}
foreach (double b in offRing.Bulges)
    if (Math.Abs(b - bulge90) > 1e-9) bulgeOk = false;
Ok(radiusOk, "含弧多段线：内偏 1 后每个顶点仍在半径 r-1 的圆上");
Ok(bulgeOk, "含弧多段线：凸度原样保留（同心偏移扫角不变）");
Ok(DwgParser.WinForms.EntityOffset.DistanceTo(ring, new Vec2(5, 5)) is { } dt && Math.Abs(dt - ringR) < 1e-6,
   "含弧多段线：圆心处的预览距离 = 半径");

// 定向失败：重合点会让段数与凸度错位，整条拒绝而不是给半对结果
var dupPl = new DwgEntity { Handle = 22, Kind = DwgEntityType.LwPolyline };
dupPl.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(0, 0), new Vec2(10, 0) });
dupPl.Bulges.Add(0);
dupPl.Bulges.Add(0);
Ok(DwgParser.WinForms.EntityOffset.Offset(dupPl, new Vec2(0, 5)) is null, "含重合点：偏移返回 null");

// 「过点」不变量：副本必须真的过通过点。直线/射线/构造线分支曾用叉积取号（与左法向投影差一负号），
// 副本落到通过点的反侧、偏离 2 倍距离；多段线分支一直用投影。两侧对称 + 过点断言把这条口径钉住。
var ln0 = new DwgEntity { Handle = 23, Kind = DwgEntityType.Line, Start = new Vec2(0, 0), End = new Vec2(10, 0) };
var offLnPos = DwgParser.WinForms.EntityOffset.Offset(ln0, new Vec2(4, 3));
Ok(offLnPos is not null, "直线：返回副本");
Ok(DwgParser.WinForms.EntityOffset.DistanceTo(offLnPos!, new Vec2(4, 3)) is { } dLnPos && dLnPos < 1e-9,
   "直线：副本过通过点（y=3 侧，最近距离 0）");
Ok(Math.Abs(offLnPos!.Start.Y - 3) < 1e-9 && Math.Abs(offLnPos.End.Y - 3) < 1e-9,
   "直线：副本落在通过点所在一侧（y=3）");
Ok(Math.Abs(offLnPos.Start.X - ln0.Start.X) < 1e-9 && Math.Abs(offLnPos.End.X - ln0.End.X) < 1e-9,
   "直线：平移不改长度与方向");
var offLnNeg = DwgParser.WinForms.EntityOffset.Offset(ln0, new Vec2(4, -3));
Ok(offLnNeg is not null && Math.Abs(offLnNeg!.Start.Y + 3) < 1e-9
   && DwgParser.WinForms.EntityOffset.DistanceTo(offLnNeg, new Vec2(4, -3)) is { } dLnNeg && dLnNeg < 1e-9,
   "直线：负侧同样过点（y=-3），两侧对称");

var ray0 = new DwgEntity { Handle = 24, Kind = DwgEntityType.Ray, Start = new Vec2(0, 0), End = new Vec2(10, 0) };
var offRay = DwgParser.WinForms.EntityOffset.Offset(ray0, new Vec2(2, -5));
Ok(offRay is not null && Math.Abs(offRay!.Start.Y + 5) < 1e-9
   && DwgParser.WinForms.EntityOffset.DistanceTo(offRay, new Vec2(2, -5)) is { } dRay && dRay < 1e-9,
   "射线：副本过通过点（y=-5）");

var xln0 = new DwgEntity { Handle = 25, Kind = DwgEntityType.XLine, Start = new Vec2(0, 0), End = new Vec2(0, 10) };
var offXln = DwgParser.WinForms.EntityOffset.Offset(xln0, new Vec2(7, 2));
Ok(offXln is not null && Math.Abs(offXln!.Start.X - 7) < 1e-9
   && DwgParser.WinForms.EntityOffset.DistanceTo(offXln, new Vec2(7, 2)) is { } dXln && dXln < 1e-9,
   "构造线：副本过通过点（x=7）");

// 多段线口径同步：整圈外偏 2 后，通过点到副本的最近距离必须是 0
var offSq2 = DwgParser.WinForms.EntityOffset.Offset(sq, new Vec2(-2, 5));
Ok(offSq2 is not null
   && DwgParser.WinForms.EntityOffset.DistanceTo(offSq2!, new Vec2(-2, 5)) is { } dSq2 && dSq2 < 1e-9,
   "正方形：副本过通过点（最近距离 0）");

Console.WriteLine("== 角部几何（EntityChamfer / EntityFillet） ==");
// 直角两线：A 沿 +x、B 沿 +y，交点即原点。倒角/圆角此前只有 G10 的构建器自证，纯几何层零覆盖。
var cnA = new DwgEntity { Handle = 60, Kind = DwgEntityType.Line, Start = new Vec2(0, 0), End = new Vec2(10, 0) };
var cnB = new DwgEntity { Handle = 61, Kind = DwgEntityType.Line, Start = new Vec2(0, 0), End = new Vec2(0, 10) };
var cnC = new DwgEntity { Handle = 62, Kind = DwgEntityType.Circle, Center = new Vec2(0, 0), Radius = 5 };
Ok(DwgParser.WinForms.EntityChamfer.CanChamfer(cnA, cnB), "倒角：两条不同直线可倒角");
Ok(!DwgParser.WinForms.EntityChamfer.CanChamfer(cnA, cnA), "倒角：同一实体不成对");
Ok(!DwgParser.WinForms.EntityChamfer.CanChamfer(cnA, cnC), "倒角：非直线不参与");

bool cnOk = DwgParser.WinForms.EntityChamfer.TryChamfer(cnA, cnB, 2, 2,
    out var nCA, out var nCB, out var cnLine, out var cnWhy);
Ok(cnOk, "倒角：直角等距 2 可求解" + (cnOk ? "" : "（" + cnWhy + "）"));
Ok(Math.Abs(nCA.End.X - 2) < 1e-9 && Math.Abs(nCA.End.Y) < 1e-9, "倒角：A 近端挪到 (2,0)");
Ok(Math.Abs(nCA.Start.X - 10) < 1e-9, "倒角：A 远端不动 (10,0)");
Ok(Math.Abs(nCB.End.X) < 1e-9 && Math.Abs(nCB.End.Y - 2) < 1e-9, "倒角：B 近端挪到 (0,2)");
Ok(Math.Abs(cnLine.Start.X - 2) < 1e-9 && Math.Abs(cnLine.End.Y - 2) < 1e-9
   && Math.Abs(DwgParser.WinForms.EntityChamfer.Distance(cnLine.Start, cnLine.End) - Math.Sqrt(8)) < 1e-9,
   "倒角：倒角线连 (2,0)-(0,2)，长 √8");

bool cnOk2 = DwgParser.WinForms.EntityChamfer.TryChamfer(cnA, cnB, 3, 1.5,
    out var nCA2, out var nCB2, out _, out var cnWhy2);
Ok(cnOk2 && Math.Abs(nCA2.End.X - 3) < 1e-9 && Math.Abs(nCB2.End.Y - 1.5) < 1e-9,
   "倒角：不等距 3/1.5 分别落到 (3,0)/(0,1.5)" + (cnOk2 ? "" : "（" + cnWhy2 + "）"));

var cnPar = new DwgEntity { Handle = 63, Kind = DwgEntityType.Line, Start = new Vec2(0, 5), End = new Vec2(10, 5) };
Ok(!DwgParser.WinForms.EntityChamfer.TryChamfer(cnA, cnPar, 1, 1, out _, out _, out _, out var cnWhyP)
   && cnWhyP.Contains("平行"), "倒角：平行线被拒");
Ok(!DwgParser.WinForms.EntityChamfer.TryChamfer(cnA, cnB, 0, 1, out _, out _, out _, out _),
   "倒角：距离 0 被拒");

Ok(DwgParser.WinForms.EntityFillet.CanFillet(cnA, cnB), "圆角：两条不同直线可圆角");
bool flOk = DwgParser.WinForms.EntityFillet.TryFillet(cnA, cnB, 2,
    out var nFA, out var nFB, out var flArc, out var flWhy);
Ok(flOk, "圆角：直角 r=2 可求解" + (flOk ? "" : "（" + flWhy + "）"));
Ok(Math.Abs(flArc.Center.X - 2) < 1e-9 && Math.Abs(flArc.Center.Y - 2) < 1e-9,
   "圆角：圆心在 (2,2)（平分线距交点 r/sin45）");
Ok(Math.Abs(flArc.Radius - 2) < 1e-9, "圆角：半径原样");
Ok(Math.Abs(nFA.End.X - 2) < 1e-9 && Math.Abs(nFA.End.Y) < 1e-9
   && Math.Abs(nFB.End.Y - 2) < 1e-9, "圆角：切点 (2,0)/(0,2) 距交点 r/tan45");
Ok(Math.Abs(DwgParser.WinForms.EntityChamfer.Distance(flArc.Center, nFA.End) - 2) < 1e-9
   && Math.Abs(DwgParser.WinForms.EntityChamfer.Distance(flArc.Center, nFB.End) - 2) < 1e-9,
   "圆角：两切点都在弧上（距圆心=r）");
double flSweep = flArc.EndAngle - flArc.StartAngle;
while (flSweep < 0) flSweep += Math.PI * 2;
Ok(Math.Abs(flSweep - Math.PI / 2) < 1e-9, "圆角：直角弧扫角 = 90 度（逆时针小弧）");

// 半径大于线段长：按 AutoCAD 语义延长线段到切点，不拒绝
bool flBig = DwgParser.WinForms.EntityFillet.TryFillet(cnA, cnB, 20,
    out var nFA2, out var nFB2, out var flArc2, out var flWhy2);
Ok(flBig && Math.Abs(nFA2.End.X - 20) < 1e-9 && Math.Abs(nFB2.End.Y - 20) < 1e-9
   && Math.Abs(flArc2.Center.X - 20) < 1e-9,
   "圆角：r=20 超线段长时切点落在延长线 (20,0)/(0,20)" + (flBig ? "" : "（" + flWhy2 + "）"));
Ok(!DwgParser.WinForms.EntityFillet.TryFillet(cnA, cnPar, 2, out _, out _, out _, out var flWhyP)
   && flWhyP.Contains("平行"), "圆角：平行线被拒");
Ok(!DwgParser.WinForms.EntityFillet.TryFillet(cnA, cnB, 0, out _, out _, out _, out _),
   "圆角：半径 0 被拒");

bool crOk = DwgParser.WinForms.EntityFillet.TryCorner(cnA, cnB,
    out var nKrA, out var nKrB, out var crWhy);
Ok(crOk && Math.Abs(nKrA.End.X) < 1e-9 && Math.Abs(nKrA.End.Y) < 1e-9
   && Math.Abs(nKrB.End.X) < 1e-9 && Math.Abs(nKrB.End.Y) < 1e-9,
   "角接：两线近端都汇到交点 (0,0)" + (crOk ? "" : "（" + crWhy + "）"));
Ok(!DwgParser.WinForms.EntityFillet.TryCorner(cnA, cnPar, out _, out _, out var crWhyP)
   && crWhyP.Contains("平行"), "角接：平行线被拒（无交点）");

Console.WriteLine("== 镜像几何（EntityMirror 手性翻转） ==");
// 镜像线取 x=0 竖直轴：φ=π/2，反射 (x,y) -> (-x,y)，方向角 θ -> π-θ。
// 反射带手性翻转，最容易漏的三处：弧/椭圆起止角必须互换（否则得到补弧）、
// 多段线凸度取反（否则弧段弯到另一侧）、块参照 ScaleY 取负（否则块内非对称图形留在原位）。
// 期望值全部由公式独立算出（π-θ、端点镜像、2φ-θ 叠两次回到原值），不抄实现输出。
const double mrHalfPi = Math.PI / 2;
var mrLine = new DwgEntity { Handle = 70, Kind = DwgEntityType.Line, Start = new Vec2(0, 0), End = new Vec2(10, 0) };
Ok(DwgParser.WinForms.EntityMirror.CanMirror(mrLine), "镜像：直线可镜像");
Ok(DwgParser.WinForms.EntityMirror.TryMirror(mrLine, 0, 0, 0, 1), "镜像：竖直轴求解成功");
Ok(Math.Abs(mrLine.End.X + 10) < 1e-9 && Math.Abs(mrLine.End.Y) < 1e-9,
   "镜像：直线 (0,0)-(10,0) 关于 x=0 变成 (0,0)-(-10,0)");
Ok(Math.Abs(mrLine.Start.X) < 1e-9 && Math.Abs(mrLine.Start.Y) < 1e-9, "镜像：落在轴上的端点不动");

var mrCircle = new DwgEntity { Handle = 71, Kind = DwgEntityType.Circle, Center = new Vec2(3, 4), Radius = 5 };
Ok(DwgParser.WinForms.EntityMirror.TryMirror(mrCircle, 0, 0, 0, 1)
   && Math.Abs(mrCircle.Center.X + 3) < 1e-9 && Math.Abs(mrCircle.Center.Y - 4) < 1e-9
   && Math.Abs(mrCircle.Radius - 5) < 1e-9, "镜像：圆心 (3,4) -> (-3,4)，半径不变");

// 弧 CCW 0 -> π/2，端点 (5,0) 与 (2,3)。镜像后两端点落到 (-5,0) 与 (-2,3)，
// 而 CCW 从 (-2,3) 走到 (-5,0) 才是同一段弧 => start=π/2、end=π。
// 若只做 2φ-θ 不互换起止，会得到从 π 走到 π/2 的补弧（画出另一侧的 3/4 圆）。
var mrArc = new DwgEntity { Handle = 72, Kind = DwgEntityType.Arc,
    Center = new Vec2(2, 0), Radius = 3, StartAngle = 0, EndAngle = mrHalfPi };
Ok(DwgParser.WinForms.EntityMirror.TryMirror(mrArc, 0, 0, 0, 1), "镜像：圆弧求解成功");
Ok(Math.Abs(mrArc.Center.X + 2) < 1e-9, "镜像：弧心 (2,0) -> (-2,0)");
Ok(Math.Abs(mrArc.StartAngle - mrHalfPi) < 1e-9 && Math.Abs(mrArc.EndAngle - Math.PI) < 1e-9,
   "镜像：弧起止互换再取 π-θ => start=π/2、end=π（不是补弧 π..π/2）");
Ok(Math.Abs(mrArc.Center.X + 3 * Math.Cos(mrArc.StartAngle) + 2) < 1e-9
   && Math.Abs(mrArc.Center.Y + 3 * Math.Sin(mrArc.StartAngle) - 3) < 1e-9,
   "镜像：新弧起点 = 原终点的镜像 (-2,3)");
Ok(Math.Abs(mrArc.Center.X + 3 * Math.Cos(mrArc.EndAngle) + 5) < 1e-9
   && Math.Abs(mrArc.Center.Y + 3 * Math.Sin(mrArc.EndAngle)) < 1e-9,
   "镜像：新弧终点 = 原起点的镜像 (-5,0)，扫角仍 90 度");

var mrPoly = new DwgEntity { Handle = 73, Kind = DwgEntityType.LwPolyline };
mrPoly.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(10, 0), new Vec2(10, 10) });
mrPoly.Bulges.Add(1.0);
mrPoly.Bulges.Add(-0.5);
Ok(DwgParser.WinForms.EntityMirror.TryMirror(mrPoly, 0, 0, 0, 1), "镜像：多段线求解成功");
Ok(Math.Abs(mrPoly.Points[1].X + 10) < 1e-9 && Math.Abs(mrPoly.Points[2].X + 10) < 1e-9
   && Math.Abs(mrPoly.Points[2].Y - 10) < 1e-9, "镜像：顶点 (10,0)/(10,10) -> (-10,0)/(-10,10)");
Ok(Math.Abs(mrPoly.Bulges[0] + 1.0) < 1e-9 && Math.Abs(mrPoly.Bulges[1] - 0.5) < 1e-9,
   "镜像：凸度整体取反（1 -> -1、-0.5 -> 0.5），弧段不留在弦的另一侧");

var mrText = new DwgEntity { Handle = 74, Kind = DwgEntityType.Text, Start = new Vec2(1, 2),
    Rotation = Math.PI / 6, AlignmentPoint = new Vec2(99, 99) };
Ok(DwgParser.WinForms.EntityMirror.TryMirror(mrText, 0, 0, 0, 1), "镜像：文字求解成功");
Ok(Math.Abs(mrText.Start.X + 1) < 1e-9 && Math.Abs(mrText.Start.Y - 2) < 1e-9, "镜像：文字插入点 (1,2) -> (-1,2)");
Ok(Math.Abs(mrText.Rotation - 5 * Math.PI / 6) < 1e-9, "镜像：字向 π/6 -> 5π/6（2φ-θ）");
Ok(Math.Abs(mrText.AlignmentPoint.X - 99) < 1e-9 && Math.Abs(mrText.AlignmentPoint.Y - 99) < 1e-9,
   "镜像：未用对齐（HorizMode=0）时对齐点不动");

var mrTextJ = new DwgEntity { Handle = 75, Kind = DwgEntityType.Text, Start = new Vec2(1, 2),
    Rotation = 0, HorizMode = 2, AlignmentPoint = new Vec2(7, 8) };
Ok(DwgParser.WinForms.EntityMirror.TryMirror(mrTextJ, 0, 0, 0, 1)
   && Math.Abs(mrTextJ.AlignmentPoint.X + 7) < 1e-9 && Math.Abs(mrTextJ.AlignmentPoint.Y - 8) < 1e-9,
   "镜像：justified 文字的对齐点跟着反射 (7,8) -> (-7,8)");

var mrIns = new DwgEntity { Handle = 76, Kind = DwgEntityType.Insert, Start = new Vec2(1, 2),
    Rotation = Math.PI / 6, ScaleX = 2, ScaleY = 3, ScaleZ = 1 };
Ok(DwgParser.WinForms.EntityMirror.TryMirror(mrIns, 0, 0, 0, 1), "镜像：块参照求解成功");
Ok(Math.Abs(mrIns.Start.X + 1) < 1e-9 && Math.Abs(mrIns.Rotation - 5 * Math.PI / 6) < 1e-9
   && Math.Abs(mrIns.ScaleY + 3) < 1e-9 && Math.Abs(mrIns.ScaleX - 2) < 1e-9 && Math.Abs(mrIns.ScaleZ - 1) < 1e-9,
   "镜像：块插入点 (-1,2)、角度 5π/6、ScaleY 3 -> -3（ScaleX/ScaleZ 不动）");

var mrEll = new DwgEntity { Handle = 77, Kind = DwgEntityType.Ellipse, Center = new Vec2(4, 0),
    Start = new Vec2(2, 0), StartAngle = 0, EndAngle = Math.PI };
Ok(DwgParser.WinForms.EntityMirror.TryMirror(mrEll, 0, 0, 0, 1), "镜像：椭圆求解成功");
Ok(Math.Abs(mrEll.Center.X + 4) < 1e-9 && Math.Abs(mrEll.Start.X + 2) < 1e-9 && Math.Abs(mrEll.Start.Y) < 1e-9,
   "镜像：椭圆圆心 (4,0) -> (-4,0)，长轴向量 (2,0) -> (-2,0)");
Ok(Math.Abs(mrEll.Center.X + mrEll.Start.X + 6) < 1e-9, "镜像：椭圆长轴端点 (6,0) -> (-6,0)");

var mrPt = new DwgEntity { Handle = 78, Kind = DwgEntityType.Point, Start = new Vec2(3, 4) };
Ok(DwgParser.WinForms.EntityMirror.TryMirror(mrPt, 0, 0, 0, 1)
   && Math.Abs(mrPt.Start.X + 3) < 1e-9 && Math.Abs(mrPt.Start.Y - 4) < 1e-9, "镜像：点 (3,4) -> (-3,4)");

var mrSl = new DwgEntity { Handle = 79, Kind = DwgEntityType.Solid, SolidFill = true };
mrSl.Corners.AddRange(new[] { new Vec2(0, 0), new Vec2(4, 0), new Vec2(4, 4) });
Ok(DwgParser.WinForms.EntityMirror.TryMirror(mrSl, 0, 0, 0, 1)
   && Math.Abs(mrSl.Corners[1].X + 4) < 1e-9 && Math.Abs(mrSl.Corners[2].X + 4) < 1e-9
   && Math.Abs(mrSl.Corners[2].Y - 4) < 1e-9,
   "镜像：实心面全部角点反射（顶点序不动，绕序由几何翻转）");

// 斜轴 y=x（过 (1,1)-(3,3)）：φ=π/4，反射即交换 x/y
var mrDiag = new DwgEntity { Handle = 80, Kind = DwgEntityType.Line, Start = new Vec2(0, 0), End = new Vec2(10, 0) };
Ok(DwgParser.WinForms.EntityMirror.TryMirror(mrDiag, 1, 1, 3, 3)
   && Math.Abs(mrDiag.End.X) < 1e-9 && Math.Abs(mrDiag.End.Y - 10) < 1e-9,
   "镜像：关于 y=x 斜轴，(0,0)-(10,0) -> (0,0)-(0,10)");

// 对合性：反射的逆就是它自己，撤销 = 同一线再镜像一次；两次叠必须回到原值
var mrTwice = new DwgEntity { Handle = 81, Kind = DwgEntityType.Arc,
    Center = new Vec2(2, 1), Radius = 3, StartAngle = 0.3, EndAngle = 1.7 };
Ok(DwgParser.WinForms.EntityMirror.TryMirror(mrTwice, 1, 1, 3, 5), "镜像：斜轴求解成功（对合性用例）");
Ok(DwgParser.WinForms.EntityMirror.TryMirror(mrTwice, 1, 1, 3, 5), "镜像：同一线再镜像一次（撤销路径）");
Ok(Math.Abs(mrTwice.Center.X - 2) < 1e-9 && Math.Abs(mrTwice.Center.Y - 1) < 1e-9
   && Math.Abs(mrTwice.StartAngle - 0.3) < 1e-9 && Math.Abs(mrTwice.EndAngle - 1.7) < 1e-9,
   "镜像：两次镜像回到原值（起止角 2φ-(2φ-θ) = θ）");

var mrKeep = new DwgEntity { Handle = 82, Kind = DwgEntityType.Line, Start = new Vec2(0, 0), End = new Vec2(10, 0) };
Ok(!DwgParser.WinForms.EntityMirror.TryMirror(mrKeep, 2, 2, 2, 2), "镜像：退化镜像线（两点重合）被拒");
Ok(Math.Abs(mrKeep.End.X - 10) < 1e-9 && Math.Abs(mrKeep.Start.X) < 1e-9, "镜像：被拒时实体一个坐标都不动");
var mrHatch = new DwgEntity { Handle = 83, Kind = DwgEntityType.Hatch };
Ok(!DwgParser.WinForms.EntityMirror.CanMirror(mrHatch)
   && !DwgParser.WinForms.EntityMirror.TryMirror(mrHatch, 0, 0, 0, 1),
   "镜像：填充不参与（几何来自边界段，改锚点不等于反射）");
var mrDim = new DwgEntity { Handle = 84, Kind = DwgEntityType.Dimension };
Ok(!DwgParser.WinForms.EntityMirror.CanMirror(mrDim), "镜像：标注不参与（显示内容由匿名块渲染）");

Console.WriteLine("== 旋转几何（EntityRotate） ==");
// 绕原点逆时针转 π/2：Spin(x,y) -> (-y,x)。弧/椭圆的起止角是绝对角，圆心转过去后角度要整体 +θ；
// 撤销 = 传 -θ（刚体变换的反角即精确复原，不必存坐标快照）。
const double rtHalfPi = Math.PI / 2;
var rtLine = new DwgEntity { Handle = 90, Kind = DwgEntityType.Line, Start = new Vec2(2, 0), End = new Vec2(6, 0) };
Ok(DwgParser.WinForms.EntityRotate.CanRotate(rtLine), "旋转：直线可旋转");
Ok(DwgParser.WinForms.EntityRotate.TryRotate(rtLine, 0, 0, rtHalfPi), "旋转：绕原点转 90 度成功");
Ok(Math.Abs(rtLine.Start.X) < 1e-9 && Math.Abs(rtLine.Start.Y - 2) < 1e-9
   && Math.Abs(rtLine.End.X) < 1e-9 && Math.Abs(rtLine.End.Y - 6) < 1e-9,
   "旋转：直线 (2,0)-(6,0) -> (0,2)-(0,6)");

var rtLineB = new DwgEntity { Handle = 91, Kind = DwgEntityType.Line, Start = new Vec2(2, 0), End = new Vec2(6, 0) };
Ok(DwgParser.WinForms.EntityRotate.TryRotate(rtLineB, 1, 0, rtHalfPi)
   && Math.Abs(rtLineB.Start.X - 1) < 1e-9 && Math.Abs(rtLineB.Start.Y - 1) < 1e-9
   && Math.Abs(rtLineB.End.X - 1) < 1e-9 && Math.Abs(rtLineB.End.Y - 5) < 1e-9,
   "旋转：基点 (1,0) 时端点 (1,1)-(1,5)（相对基点旋转而非绕原点）");

var rtCircle = new DwgEntity { Handle = 92, Kind = DwgEntityType.Circle, Center = new Vec2(2, 0), Radius = 3 };
Ok(DwgParser.WinForms.EntityRotate.TryRotate(rtCircle, 0, 0, rtHalfPi)
   && Math.Abs(rtCircle.Center.X) < 1e-9 && Math.Abs(rtCircle.Center.Y - 2) < 1e-9
   && Math.Abs(rtCircle.Radius - 3) < 1e-12, "旋转：圆心 (2,0) -> (0,2)，半径不变");

var rtArc = new DwgEntity { Handle = 93, Kind = DwgEntityType.Arc,
    Center = new Vec2(2, 0), Radius = 3, StartAngle = 0, EndAngle = rtHalfPi };
Ok(DwgParser.WinForms.EntityRotate.TryRotate(rtArc, 0, 0, rtHalfPi), "旋转：圆弧成功");
Ok(Math.Abs(rtArc.Center.X) < 1e-9 && Math.Abs(rtArc.Center.Y - 2) < 1e-9, "旋转：弧心 (2,0) -> (0,2)");
Ok(Math.Abs(rtArc.StartAngle - rtHalfPi) < 1e-12 && Math.Abs(rtArc.EndAngle - Math.PI) < 1e-12,
   "旋转：绝对角整体 +π/2 => start=π/2、end=π（扫角仍是 90 度）");
Ok(Math.Abs(rtArc.Center.X + 3 * Math.Cos(rtArc.StartAngle)) < 1e-9
   && Math.Abs(rtArc.Center.Y + 3 * Math.Sin(rtArc.StartAngle) - 5) < 1e-9,
   "旋转：新弧起点 (0,5) = 原起点 (5,0) 转 90 度");

var rtPoly = new DwgEntity { Handle = 94, Kind = DwgEntityType.LwPolyline };
rtPoly.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(4, 0), new Vec2(4, 3) });
rtPoly.Bulges.Add(0.5);
rtPoly.Bulges.Add(-0.25);
Ok(DwgParser.WinForms.EntityRotate.TryRotate(rtPoly, 0, 0, rtHalfPi)
   && Math.Abs(rtPoly.Points[1].X) < 1e-9 && Math.Abs(rtPoly.Points[1].Y - 4) < 1e-9
   && Math.Abs(rtPoly.Points[2].X + 3) < 1e-9 && Math.Abs(rtPoly.Points[2].Y - 4) < 1e-9,
   "旋转：多段线顶点 (4,0)/(4,3) -> (0,4)/(-3,4)");
Ok(Math.Abs(rtPoly.Bulges[0] - 0.5) < 1e-15 && Math.Abs(rtPoly.Bulges[1] + 0.25) < 1e-15,
   "旋转：凸度不变（旋转只改朝向，不改弧段弯曲）");

var rtText = new DwgEntity { Handle = 95, Kind = DwgEntityType.Text, Start = new Vec2(2, 0),
    Rotation = 0, AlignmentPoint = new Vec2(77, 88) };
Ok(DwgParser.WinForms.EntityRotate.TryRotate(rtText, 0, 0, rtHalfPi)
   && Math.Abs(rtText.Start.X) < 1e-9 && Math.Abs(rtText.Start.Y - 2) < 1e-9
   && Math.Abs(rtText.Rotation - rtHalfPi) < 1e-12,
   "旋转：文字插入点 (2,0) -> (0,2)，字向 0 -> π/2");
Ok(Math.Abs(rtText.AlignmentPoint.X - 77) < 1e-9 && Math.Abs(rtText.AlignmentPoint.Y - 88) < 1e-9,
   "旋转：未用对齐（HorizMode=0）时对齐点不动");

var rtIns = new DwgEntity { Handle = 96, Kind = DwgEntityType.Insert, Start = new Vec2(2, 0),
    Rotation = 0, ScaleX = 2, ScaleY = 3 };
Ok(DwgParser.WinForms.EntityRotate.TryRotate(rtIns, 0, 0, rtHalfPi)
   && Math.Abs(rtIns.Start.Y - 2) < 1e-9 && Math.Abs(rtIns.Rotation - rtHalfPi) < 1e-12
   && Math.Abs(rtIns.ScaleX - 2) < 1e-12 && Math.Abs(rtIns.ScaleY - 3) < 1e-12,
   "旋转：块插入点转过、角度 +π/2，比例不动");

var rtEll = new DwgEntity { Handle = 97, Kind = DwgEntityType.Ellipse, Center = new Vec2(2, 0),
    Start = new Vec2(3, 0), StartAngle = 0, EndAngle = Math.PI };
Ok(DwgParser.WinForms.EntityRotate.TryRotate(rtEll, 0, 0, rtHalfPi), "旋转：椭圆成功");
Ok(Math.Abs(rtEll.Center.Y - 2) < 1e-9 && Math.Abs(rtEll.Start.X) < 1e-9 && Math.Abs(rtEll.Start.Y - 3) < 1e-9,
   "旋转：椭圆圆心 (0,2)、长轴向量 (3,0) -> (0,3)（向量只转不平移）");
Ok(Math.Abs(rtEll.StartAngle - rtHalfPi) < 1e-12 && Math.Abs(rtEll.EndAngle - 3 * rtHalfPi) < 1e-12,
   "旋转：椭圆参数角整体 +π/2（0 -> π/2、π -> 3π/2）");

var rtUndo = new DwgEntity { Handle = 98, Kind = DwgEntityType.Line, Start = new Vec2(2, 1), End = new Vec2(7, 4) };
Ok(DwgParser.WinForms.EntityRotate.TryRotate(rtUndo, 1, 1, Math.PI / 3), "旋转：斜角 π/3 成功（撤销用例）");
Ok(DwgParser.WinForms.EntityRotate.TryRotate(rtUndo, 1, 1, -Math.PI / 3), "旋转：再传反角 -π/3");
Ok(Math.Abs(rtUndo.Start.X - 2) < 1e-9 && Math.Abs(rtUndo.Start.Y - 1) < 1e-9
   && Math.Abs(rtUndo.End.X - 7) < 1e-9 && Math.Abs(rtUndo.End.Y - 4) < 1e-9,
   "旋转：撤销 = 传 -θ，端点精确回原");

var rtZero = new DwgEntity { Handle = 99, Kind = DwgEntityType.Line, Start = new Vec2(2, 1), End = new Vec2(7, 4) };
Ok(DwgParser.WinForms.EntityRotate.TryRotate(rtZero, 0, 0, 0)
   && Math.Abs(rtZero.Start.X - 2) < 1e-15 && Math.Abs(rtZero.End.Y - 4) < 1e-15,
   "旋转：角度 0 直接放行且不改动");
var rtHatch = new DwgEntity { Handle = 100, Kind = DwgEntityType.Hatch };
Ok(!DwgParser.WinForms.EntityRotate.CanRotate(rtHatch)
   && !DwgParser.WinForms.EntityRotate.TryRotate(rtHatch, 0, 0, rtHalfPi),
   "旋转：填充不参与（几何来自边界段）");
var rtDim = new DwgEntity { Handle = 101, Kind = DwgEntityType.Dimension };
Ok(!DwgParser.WinForms.EntityRotate.CanRotate(rtDim), "旋转：标注不参与（显示内容由匿名块渲染）");

Console.WriteLine("== 缩放几何（EntityScale） ==");
// 与旋转的关键差别：缩放不是刚体变换，字高 / 块比例 / 多段线线宽这类「非坐标字段」必须同步乘 k；
// 弧与椭圆的角度端点、多段线凸度则不动（形状按比例放大，方向与弯曲率不变）。撤销 = 传 1/k。
var scLine = new DwgEntity { Handle = 110, Kind = DwgEntityType.Line, Start = new Vec2(1, 1), End = new Vec2(3, 1) };
Ok(DwgParser.WinForms.EntityScale.CanScale(scLine), "缩放：直线可缩放");
Ok(DwgParser.WinForms.EntityScale.TryScale(scLine, 0, 0, 2), "缩放：绕原点 k=2 成功");
Ok(Math.Abs(scLine.Start.X - 2) < 1e-9 && Math.Abs(scLine.Start.Y - 2) < 1e-9
   && Math.Abs(scLine.End.X - 6) < 1e-9 && Math.Abs(scLine.End.Y - 2) < 1e-9,
   "缩放：直线 (1,1)-(3,1) -> (2,2)-(6,2)");

var scBase = new DwgEntity { Handle = 111, Kind = DwgEntityType.Line, Start = new Vec2(1, 1), End = new Vec2(3, 1) };
Ok(DwgParser.WinForms.EntityScale.TryScale(scBase, 1, 1, 2)
   && Math.Abs(scBase.Start.X - 1) < 1e-12 && Math.Abs(scBase.Start.Y - 1) < 1e-12
   && Math.Abs(scBase.End.X - 5) < 1e-9,
   "缩放：基点 (1,1) 不动，端点 3 -> 5（相对基点 ×2）");

var scCircle = new DwgEntity { Handle = 112, Kind = DwgEntityType.Circle, Center = new Vec2(2, 0), Radius = 3 };
Ok(DwgParser.WinForms.EntityScale.TryScale(scCircle, 0, 0, 0.5)
   && Math.Abs(scCircle.Center.X - 1) < 1e-9 && Math.Abs(scCircle.Radius - 1.5) < 1e-12,
   "缩放：圆心 (2,0) -> (1,0)，半径 3 -> 1.5");

var scArc = new DwgEntity { Handle = 113, Kind = DwgEntityType.Arc,
    Center = new Vec2(2, 0), Radius = 3, StartAngle = 0.4, EndAngle = 1.2 };
Ok(DwgParser.WinForms.EntityScale.TryScale(scArc, 0, 0, 2)
   && Math.Abs(scArc.Center.X - 4) < 1e-9 && Math.Abs(scArc.Radius - 6) < 1e-12
   && Math.Abs(scArc.StartAngle - 0.4) < 1e-15 && Math.Abs(scArc.EndAngle - 1.2) < 1e-15,
   "缩放：弧心 (4,0)、半径 6，起止角不动（缩放不改方向）");

var scPoly = new DwgEntity { Handle = 114, Kind = DwgEntityType.LwPolyline, ConstantWidth = 1 };
scPoly.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(4, 0) });
scPoly.Bulges.Add(0.5);
scPoly.VertexStartWidths.Add(0.2);
scPoly.VertexStartWidths.Add(0.4);
scPoly.VertexEndWidths.Add(0.3);
scPoly.VertexEndWidths.Add(0.5);
Ok(DwgParser.WinForms.EntityScale.TryScale(scPoly, 0, 0, 2), "缩放：多段线成功");
Ok(Math.Abs(scPoly.Points[1].X - 8) < 1e-9 && Math.Abs(scPoly.ConstantWidth - 2) < 1e-12,
   "缩放：顶点 (4,0) -> (8,0)，常数宽 1 -> 2");
Ok(Math.Abs(scPoly.VertexStartWidths[0] - 0.4) < 1e-12 && Math.Abs(scPoly.VertexStartWidths[1] - 0.8) < 1e-12
   && Math.Abs(scPoly.VertexEndWidths[1] - 1.0) < 1e-12,
   "缩放：顶点起止宽同步 ×2（0.2/0.4 -> 0.4/0.8，0.5 -> 1.0）");
Ok(Math.Abs(scPoly.Bulges[0] - 0.5) < 1e-15, "缩放：凸度不动（形状等比放大，扫角不变）");

var scText = new DwgEntity { Handle = 115, Kind = DwgEntityType.Text, Start = new Vec2(1, 0),
    Height = 2, Rotation = 0.7, HorizMode = 2, AlignmentPoint = new Vec2(2, 0) };
Ok(DwgParser.WinForms.EntityScale.TryScale(scText, 0, 0, 3)
   && Math.Abs(scText.Start.X - 3) < 1e-9 && Math.Abs(scText.Height - 6) < 1e-12
   && Math.Abs(scText.AlignmentPoint.X - 6) < 1e-9 && Math.Abs(scText.Rotation - 0.7) < 1e-15,
   "缩放：文字插入点 (3,0)、字高 2 -> 6、justified 对齐点 (6,0)、字向不动");

var scIns = new DwgEntity { Handle = 116, Kind = DwgEntityType.Insert, Start = new Vec2(1, 0),
    ScaleX = 2, ScaleY = 3, ScaleZ = 1 };
Ok(DwgParser.WinForms.EntityScale.TryScale(scIns, 0, 0, 2)
   && Math.Abs(scIns.Start.X - 2) < 1e-9 && Math.Abs(scIns.ScaleX - 4) < 1e-12
   && Math.Abs(scIns.ScaleY - 6) < 1e-12 && Math.Abs(scIns.ScaleZ - 1) < 1e-15,
   "缩放：块 ScaleX/Y 2/3 -> 4/6，ScaleZ 不动（二维缩放）");

var scEll = new DwgEntity { Handle = 117, Kind = DwgEntityType.Ellipse, Center = new Vec2(2, 0),
    Start = new Vec2(3, 0), Radius = 1, StartAngle = 0, EndAngle = Math.PI };
Ok(DwgParser.WinForms.EntityScale.TryScale(scEll, 0, 0, 2)
   && Math.Abs(scEll.Center.X - 4) < 1e-9 && Math.Abs(scEll.Start.X - 6) < 1e-12
   && Math.Abs(scEll.Radius - 2) < 1e-12
   && Math.Abs(scEll.StartAngle) < 1e-15 && Math.Abs(scEll.EndAngle - Math.PI) < 1e-15,
   "缩放：椭圆圆心 (4,0)、长轴向量 (6,0)、短半轴 1 -> 2，参数角不动");

var scUndo = new DwgEntity { Handle = 118, Kind = DwgEntityType.Text, Start = new Vec2(2, 3), Height = 2 };
Ok(DwgParser.WinForms.EntityScale.TryScale(scUndo, 1, 1, 2), "缩放：k=2（撤销用例）");
Ok(DwgParser.WinForms.EntityScale.TryScale(scUndo, 1, 1, 0.5), "缩放：再传 1/k=0.5");
Ok(Math.Abs(scUndo.Start.X - 2) < 1e-9 && Math.Abs(scUndo.Start.Y - 3) < 1e-9
   && Math.Abs(scUndo.Height - 2) < 1e-12, "缩放：撤销 = 传 1/k，插入点与字高精确回原");

var scKeep = new DwgEntity { Handle = 119, Kind = DwgEntityType.Line, Start = new Vec2(1, 1), End = new Vec2(3, 1) };
Ok(!DwgParser.WinForms.EntityScale.TryScale(scKeep, 0, 0, 0)
   && !DwgParser.WinForms.EntityScale.TryScale(scKeep, 0, 0, -1)
   && Math.Abs(scKeep.End.X - 3) < 1e-15, "缩放：k=0 与 k<0 被拒且实体不动");
Ok(DwgParser.WinForms.EntityScale.TryScale(scKeep, 0, 0, 1)
   && Math.Abs(scKeep.End.X - 3) < 1e-15, "缩放：k=1 放行且不改动");
var scHatch = new DwgEntity { Handle = 120, Kind = DwgEntityType.Hatch };
Ok(!DwgParser.WinForms.EntityScale.CanScale(scHatch)
   && !DwgParser.WinForms.EntityScale.TryScale(scHatch, 0, 0, 2), "缩放：填充不参与");
var scDim = new DwgEntity { Handle = 121, Kind = DwgEntityType.Dimension };
Ok(!DwgParser.WinForms.EntityScale.CanScale(scDim), "缩放：标注不参与");

Console.WriteLine("== 夹点几何（EntityGrip 逐族语义） ==");
// 夹点索引是「收集顺序」，Collect 与 TryDrag 必须一一对应。语义不确定的族一律不给夹点：
// 样条的控制点与拟合点是两套坐标（只改一套曲线会错位）；填充/标注没有可拖的点。
// 顶点过多的多段线不画夹点（上限 128：超过则一枚都不给，但 Supports 仍为 true——仍可编辑）。
// 圆/弧/椭圆只给圆心：象限/半径夹点改的是半径或长轴，语义与「拖一个点」不同，宁可不给。
var gpLine = new DwgEntity { Handle = 130, Kind = DwgEntityType.Line, Start = new Vec2(0, 0), End = new Vec2(10, 0) };
Ok(DwgParser.WinForms.EntityGrip.Supports(gpLine), "夹点：直线提供夹点");
Ok(!DwgParser.WinForms.EntityGrip.Supports(new DwgEntity { Handle = 131, Kind = DwgEntityType.Spline }),
   "夹点：样条不提供（控制点与拟合点两套坐标，只改一套会错位）");
Ok(!DwgParser.WinForms.EntityGrip.Supports(new DwgEntity { Handle = 132, Kind = DwgEntityType.Hatch }),
   "夹点：填充不提供（无可拖的点）");
Ok(!DwgParser.WinForms.EntityGrip.Supports(new DwgEntity { Handle = 133, Kind = DwgEntityType.Dimension }),
   "夹点：标注不提供（显示内容由匿名块渲染）");

var gpLineGrips = DwgParser.WinForms.EntityGrip.Collect(gpLine);
Ok(gpLineGrips.Count == 2, "夹点：直线两枚（起点/终点）");
Ok(gpLineGrips[0].Index == 0 && gpLineGrips[0].Point == gpLine.Start
   && gpLineGrips[1].Index == 1 && gpLineGrips[1].Point == gpLine.End,
   "夹点：直线夹点位置=端点，索引 0/1 即收集顺序");
Ok(DwgParser.WinForms.EntityGrip.TryDrag(gpLine, 0, new Vec2(-3, 4))
   && gpLine.Start == new Vec2(-3, 4) && gpLine.End == new Vec2(10, 0),
   "夹点：拖起点只改起点，终点不动");
Ok(DwgParser.WinForms.EntityGrip.TryDrag(gpLine, 1, new Vec2(7, -2))
   && gpLine.End == new Vec2(7, -2) && gpLine.Start == new Vec2(-3, 4),
   "夹点：拖终点只改终点");
Ok(!DwgParser.WinForms.EntityGrip.TryDrag(gpLine, 2, new Vec2(99, 99)) && gpLine.End == new Vec2(7, -2),
   "夹点：直线没有第 3 枚，索引越界拒绝且不动");

var gpPoly = new DwgEntity { Handle = 134, Kind = DwgEntityType.LwPolyline };
gpPoly.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(4, 0), new Vec2(4, 3) });
var gpPolyGrips = DwgParser.WinForms.EntityGrip.Collect(gpPoly);
Ok(gpPolyGrips.Count == 3 && gpPolyGrips[2].Index == 2 && gpPolyGrips[2].Point == new Vec2(4, 3),
   "夹点：多段线逐顶点各一枚，索引=顶点序号");
Ok(DwgParser.WinForms.EntityGrip.TryDrag(gpPoly, 1, new Vec2(6, -1))
   && gpPoly.Points[1] == new Vec2(6, -1) && gpPoly.Points[0] == new Vec2(0, 0)
   && gpPoly.Points[2] == new Vec2(4, 3),
   "夹点：拖第 2 枚只改该顶点，邻点不动");
Ok(!DwgParser.WinForms.EntityGrip.TryDrag(gpPoly, 3, new Vec2(1, 1))
   && !DwgParser.WinForms.EntityGrip.TryDrag(gpPoly, -1, new Vec2(1, 1)),
   "夹点：多段线索引越界（3 与 -1）均拒绝");

var gpBig = new DwgEntity { Handle = 135, Kind = DwgEntityType.LwPolyline };
for (int i = 0; i < 129; i++) gpBig.Points.Add(new Vec2(i, 0));
Ok(DwgParser.WinForms.EntityGrip.Supports(gpBig), "夹点：129 顶点多段线仍被支持（还能用其它命令编辑）");
Ok(DwgParser.WinForms.EntityGrip.Collect(gpBig).Count == 0,
   "夹点：129 顶点超过上限，一枚都不给（不画半屏方块，也拖不准）");
var gpAtMax = new DwgEntity { Handle = 136, Kind = DwgEntityType.LwPolyline };
for (int i = 0; i < 128; i++) gpAtMax.Points.Add(new Vec2(i, 0));
Ok(DwgParser.WinForms.EntityGrip.Collect(gpAtMax).Count == 128, "夹点：128 顶点恰在上限内，全给 128 枚");

var gpText = new DwgEntity { Handle = 137, Kind = DwgEntityType.Text, Start = new Vec2(2, 2),
    HorizMode = 2, AlignmentPoint = new Vec2(5, 5) };
var gpTextGrips = DwgParser.WinForms.EntityGrip.Collect(gpText);
Ok(gpTextGrips.Count == 1 && gpTextGrips[0].Point == new Vec2(2, 2), "夹点：文字只有一枚（插入点）");
Ok(DwgParser.WinForms.EntityGrip.TryDrag(gpText, 0, new Vec2(4, 6))
   && gpText.Start == new Vec2(4, 6) && gpText.AlignmentPoint == new Vec2(7, 9),
   "夹点：justified 文字的对齐点同步平移同一 delta（(5,5)+(2,4)=(7,9)）");
var gpText2 = new DwgEntity { Handle = 138, Kind = DwgEntityType.Text, Start = new Vec2(2, 2),
    AlignmentPoint = new Vec2(5, 5) };
Ok(DwgParser.WinForms.EntityGrip.TryDrag(gpText2, 0, new Vec2(4, 6))
   && gpText2.Start == new Vec2(4, 6) && gpText2.AlignmentPoint == new Vec2(5, 5),
   "夹点：未用对齐（HorizMode=0）时对齐点不动");
Ok(!DwgParser.WinForms.EntityGrip.TryDrag(gpText, 1, new Vec2(0, 0)), "夹点：文字没有第 2 枚夹点");

var gpCircle = new DwgEntity { Handle = 139, Kind = DwgEntityType.Circle, Center = new Vec2(3, 3), Radius = 5 };
var gpCircGrips = DwgParser.WinForms.EntityGrip.Collect(gpCircle);
Ok(gpCircGrips.Count == 1 && gpCircGrips[0].Point == new Vec2(3, 3),
   "夹点：圆只有圆心一枚（不做象限/半径夹点的半吊子）");
Ok(DwgParser.WinForms.EntityGrip.TryDrag(gpCircle, 0, new Vec2(8, 1))
   && gpCircle.Center == new Vec2(8, 1) && gpCircle.Radius == 5,
   "夹点：拖圆心只改圆心，半径不动");

var gpArc = new DwgEntity { Handle = 140, Kind = DwgEntityType.Arc, Center = new Vec2(1, 1), Radius = 4,
    StartAngle = 0.5, EndAngle = 1.5 };
Ok(DwgParser.WinForms.EntityGrip.Supports(gpArc)
   && DwgParser.WinForms.EntityGrip.TryDrag(gpArc, 0, new Vec2(-2, 3))
   && gpArc.Center == new Vec2(-2, 3) && gpArc.Radius == 4
   && gpArc.StartAngle == 0.5 && gpArc.EndAngle == 1.5,
   "夹点：拖弧心只改圆心，半径与起止角不动");

var gpEll = new DwgEntity { Handle = 141, Kind = DwgEntityType.Ellipse, Center = new Vec2(2, 2), Start = new Vec2(3, 0) };
Ok(DwgParser.WinForms.EntityGrip.Collect(gpEll).Count == 1
   && DwgParser.WinForms.EntityGrip.TryDrag(gpEll, 0, new Vec2(0, 0))
   && gpEll.Center == new Vec2(0, 0) && gpEll.Start == new Vec2(3, 0),
   "夹点：椭圆只改圆心，长轴向量不动");

var gpSolid = new DwgEntity { Handle = 142, Kind = DwgEntityType.Solid };
gpSolid.Corners.AddRange(new[] { new Vec2(0, 0), new Vec2(4, 0), new Vec2(4, 4) });
Ok(DwgParser.WinForms.EntityGrip.Collect(gpSolid).Count == 3, "夹点：实心面逐角点各一枚");
Ok(DwgParser.WinForms.EntityGrip.TryDrag(gpSolid, 2, new Vec2(9, 9))
   && gpSolid.Corners[2] == new Vec2(9, 9) && gpSolid.Corners[0] == new Vec2(0, 0)
   && gpSolid.Corners[1] == new Vec2(4, 0),
   "夹点：拖第 3 个角点只改它，其余角点不动");
Ok(!DwgParser.WinForms.EntityGrip.TryDrag(gpSolid, 3, new Vec2(0, 0)), "夹点：实心面索引上限由角点数决定");

var gpSpline = new DwgEntity { Handle = 143, Kind = DwgEntityType.Spline };
Ok(DwgParser.WinForms.EntityGrip.Collect(gpSpline).Count == 0
   && !DwgParser.WinForms.EntityGrip.TryDrag(gpSpline, 0, new Vec2(1, 1)),
   "夹点：样条既无夹点也拒绝拖动");

// 收集顺序与写回索引必须一一对应：把每族 Collect 出的索引逐个喂回 TryDrag，必须全部成立
bool gpPairOk = true;
foreach (var g in DwgParser.WinForms.EntityGrip.Collect(gpLine))
{
    var clone = gpLine.Clone();
    if (!DwgParser.WinForms.EntityGrip.TryDrag(clone, g.Index, g.Point)) gpPairOk = false;
}
foreach (var g in DwgParser.WinForms.EntityGrip.Collect(gpPoly))
{
    var clone = gpPoly.Clone();
    if (!DwgParser.WinForms.EntityGrip.TryDrag(clone, g.Index, g.Point)) gpPairOk = false;
}
foreach (var g in DwgParser.WinForms.EntityGrip.Collect(gpSolid))
{
    var clone = gpSolid.Clone();
    if (!DwgParser.WinForms.EntityGrip.TryDrag(clone, g.Index, g.Point)) gpPairOk = false;
}
foreach (var g in DwgParser.WinForms.EntityGrip.Collect(gpText))
{
    var clone = gpText.Clone();
    if (!DwgParser.WinForms.EntityGrip.TryDrag(clone, g.Index, g.Point)) gpPairOk = false;
}
Ok(gpPairOk, "夹点：Collect 给出的每个索引 TryDrag 都成立（收集顺序与写回一一对应）");

Console.WriteLine("== 合并几何（EntityJoin 直线族） ==");
var jnA = new DwgEntity { Handle = 30, Kind = DwgEntityType.Line, Start = new Vec2(0, 0), End = new Vec2(5, 0) };
var jnB = new DwgEntity { Handle = 31, Kind = DwgEntityType.Line, Start = new Vec2(5, 0), End = new Vec2(10, 0) };
Ok(DwgParser.WinForms.EntityJoin.TryJoin(new[] { jnA, jnB }, out var jnLine, out _)
   && jnLine!.Kind == DwgEntityType.Line, "共线两段：合并为直线");
Ok(jnLine is not null && Math.Abs(jnLine.Start.X) < 1e-9 && Math.Abs(jnLine.End.X - 10) < 1e-9,
   "共线两段：端点 0 -> 10");

var jnC = new DwgEntity { Handle = 32, Kind = DwgEntityType.Line, Start = new Vec2(5, 0), End = new Vec2(5, 5) };
Ok(DwgParser.WinForms.EntityJoin.TryJoin(new[] { jnA, jnC }, out var jnPoly, out _)
   && jnPoly!.Kind == DwgEntityType.LwPolyline && jnPoly.Points.Count == 3, "折线两段：合并为 3 顶点多段线");

var jnD = new DwgEntity { Handle = 33, Kind = DwgEntityType.Line, Start = new Vec2(5, 0), End = new Vec2(8, 8) };
Ok(!DwgParser.WinForms.EntityJoin.TryJoin(new[] { jnA, jnB, jnD }, out _, out _), "分叉点：拒绝合并");
Ok(!DwgParser.WinForms.EntityJoin.TryJoin(
       new[] { jnA, new DwgEntity { Handle = 34, Kind = DwgEntityType.Line, Start = new Vec2(100, 100), End = new Vec2(110, 100) } },
       out _, out _), "不相接：拒绝合并");
Ok(!DwgParser.WinForms.EntityJoin.TryJoin(new[] { jnA }, out _, out _), "单对象：拒绝合并");

Console.WriteLine("== 打断几何（EntityBreak 直线/圆/圆弧） ==");
var brLine = new DwgEntity { Handle = 40, Kind = DwgEntityType.Line, Start = new Vec2(0, 0), End = new Vec2(10, 0) };
Ok(DwgParser.WinForms.EntityBreak.TryBreak(brLine, new Vec2(3, 0), new Vec2(7, 0), out var brPieces, out _)
   && brPieces.Count == 2, "直线打断：得到两段");
Ok(brPieces.Count == 2
   && Math.Abs(brPieces[0].Start.X) < 1e-9 && Math.Abs(brPieces[0].End.X - 3) < 1e-9
   && Math.Abs(brPieces[1].Start.X - 7) < 1e-9 && Math.Abs(brPieces[1].End.X - 10) < 1e-9,
   "直线打断：保留 [0,3] 与 [7,10]，删掉中间");
Ok(DwgParser.WinForms.EntityBreak.TryBreak(brLine, new Vec2(0, 0), new Vec2(5, 0), out var brPieces2, out _)
   && brPieces2.Count == 1 && Math.Abs(brPieces2[0].Start.X - 5) < 1e-9, "直线打断：一端点是断点只留一段");
Ok(!DwgParser.WinForms.EntityBreak.TryBreak(brLine, new Vec2(3, 5), new Vec2(7, 0), out _, out _), "打断点离线：拒绝");

var brArc = new DwgEntity
{
    Handle = 41,
    Kind = DwgEntityType.Arc,
    Center = new Vec2(0, 0),
    Radius = 10,
    StartAngle = 0,
    EndAngle = Math.PI / 2
};
var brA1 = new Vec2(10 * Math.Cos(0.5), 10 * Math.Sin(0.5));
var brA2 = new Vec2(10 * Math.Cos(1.0), 10 * Math.Sin(1.0));
Ok(DwgParser.WinForms.EntityBreak.TryBreak(brArc, brA1, brA2, out var brArcPieces, out _)
   && brArcPieces.Count == 2, "圆弧打断：得到两段");
Ok(brArcPieces.Count == 2
   && Math.Abs(brArcPieces[0].EndAngle - 0.5) < 1e-6
   && Math.Abs(brArcPieces[1].StartAngle - 1.0) < 1e-6, "圆弧打断：角度 [0,0.5] 与 [1.0,π/2]");

var brCircle = new DwgEntity { Handle = 42, Kind = DwgEntityType.Circle, Center = new Vec2(0, 0), Radius = 10 };
Ok(DwgParser.WinForms.EntityBreak.TryBreak(brCircle, new Vec2(10, 0), new Vec2(0, 10), out var brCirPieces, out _)
   && brCirPieces.Count == 1 && brCirPieces[0].Kind == DwgEntityType.Arc, "圆打断：变成一段圆弧");
Ok(brCirPieces.Count == 1
   && Math.Abs(brCirPieces[0].StartAngle - Math.PI / 2) < 1e-6
   && Math.Abs(brCirPieces[0].EndAngle - Math.PI * 2) < 1e-6, "圆打断：保留 pi/2 -> 2pi 的 3/4 圈");

var brPoly = new DwgEntity { Handle = 43, Kind = DwgEntityType.LwPolyline, Closed = true };
brPoly.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(10, 0), new Vec2(10, 10), new Vec2(0, 10) });
brPoly.Bulges.Add(0);
brPoly.Bulges.Add(0);
brPoly.Bulges.Add(0);
brPoly.Bulges.Add(0);
Ok(DwgParser.WinForms.EntityBreak.TryBreak(brPoly, new Vec2(5, 0), new Vec2(10, 5), out var brPolyPieces, out _)
   && brPolyPieces.Count == 1 && !brPolyPieces[0].Closed, "闭合多段线打断：只剩一条开放链");
Ok(brPolyPieces.Count == 1 && brPolyPieces[0].Points.Count == 5
   && Math.Abs(brPolyPieces[0].Points[0].X - 10) < 1e-9 && Math.Abs(brPolyPieces[0].Points[0].Y - 5) < 1e-9
   && Math.Abs(brPolyPieces[0].Points[4].X - 5) < 1e-9, "闭合多段线打断：从第二点绕回第一点");

var brOpen = new DwgEntity { Handle = 44, Kind = DwgEntityType.LwPolyline };
brOpen.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(10, 0), new Vec2(10, 10) });
brOpen.Bulges.AddRange(new[] { 0.0, 0.0 });
Ok(DwgParser.WinForms.EntityBreak.TryBreak(brOpen, new Vec2(5, 0), new Vec2(10, 5), out var brOpenPieces, out _)
   && brOpenPieces.Count == 2, "开放多段线打断：得到两段");
Ok(brOpenPieces.Count == 2
   && brOpenPieces[0].Points.Count == 2 && Math.Abs(brOpenPieces[0].Points[1].X - 5) < 1e-9
   && brOpenPieces[1].Points.Count == 2 && Math.Abs(brOpenPieces[1].Points[0].Y - 5) < 1e-9,
   "开放多段线打断：顶点落在打断点处、不跨段");

// 半圆段（bulge=1，扫角 π，圆心 (5,0) R=5，弧在上方）：拆弧时凸度按扫角比例缩
// bulge 取 -1：顺时针半圆，弧在上方，正好覆盖测试点所在的半平面；圆心 (5,0)、R=5、扫角 -π
var brArcPoly = new DwgEntity { Handle = 45, Kind = DwgEntityType.LwPolyline };
brArcPoly.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(10, 0) });
brArcPoly.Bulges.Add(-1.0);
double q1 = Math.PI * 0.25, q2 = Math.PI * 0.75;
var brMidA = new Vec2(5 + 5 * Math.Cos(q1), 5 * Math.Sin(q1));
var brMidB = new Vec2(5 + 5 * Math.Cos(q2), 5 * Math.Sin(q2));
Ok(DwgParser.WinForms.EntityBreak.TryBreak(brArcPoly, brMidA, brMidB, out var brArcPolyPieces, out _)
   && brArcPolyPieces.Count == 2, "含弧多段线打断：弧段拆成两段");
Ok(brArcPolyPieces.Count == 2
   && Math.Abs(brArcPolyPieces[0].Bulges[0] - -Math.Tan(Math.PI / 16)) < 1e-9
   && Math.Abs(brArcPolyPieces[1].Bulges[0] + Math.Tan(Math.PI / 16)) < 1e-9,
   "含弧多段线打断：凸度按扫角四分之一的 tan 缩放");
Ok(!DwgParser.WinForms.EntityBreak.TryBreak(brArcPoly, new Vec2(5, 50), new Vec2(10, 0), out _, out _),
   "多段线打断点离轮廓太远：拒绝");

Console.WriteLine("== 修剪几何（EntityTrim 直线/圆/圆弧） ==");
var trTarget = new DwgEntity { Handle = 50, Kind = DwgEntityType.Line, Start = new Vec2(0, 0), End = new Vec2(10, 0) };
var trCut = new DwgEntity { Handle = 51, Kind = DwgEntityType.Line, Start = new Vec2(5, -5), End = new Vec2(5, 5) };
var trBounds = new List<DwgEntity> { trCut };

Ok(DwgParser.WinForms.EntityTrim.TryTrim(trTarget, new Vec2(2, 0), trBounds, out var trLeft, out _)
   && trLeft.Count == 1 && Math.Abs(trLeft[0].Start.X - 5) < 1e-9 && Math.Abs(trLeft[0].End.X - 10) < 1e-9,
   "直线修剪：点左侧删左段，只剩 [5,10]");
Ok(DwgParser.WinForms.EntityTrim.TryTrim(trTarget, new Vec2(8, 0), trBounds, out var trRight, out _)
   && trRight.Count == 1 && Math.Abs(trRight[0].Start.X) < 1e-9 && Math.Abs(trRight[0].End.X - 5) < 1e-9,
   "直线修剪：点右侧删右段，只剩 [0,5]");

var trParallel = new DwgEntity { Handle = 52, Kind = DwgEntityType.Line, Start = new Vec2(0, 5), End = new Vec2(10, 5) };
Ok(!DwgParser.WinForms.EntityTrim.TryTrim(trTarget, new Vec2(2, 0), new List<DwgEntity> { trParallel }, out _, out var trWhy)
   && trWhy.Contains("没有交点"), "直线修剪：无交点时拒绝");
Ok(!DwgParser.WinForms.EntityTrim.TryTrim(trTarget, new Vec2(50, 50), trBounds, out _, out _), "直线修剪：点击离对象太远拒绝");

// 圆被一条过圆心的直线切两刀：点上半圈即删掉 [0,π]，留下下半圈
var trCircle = new DwgEntity { Handle = 53, Kind = DwgEntityType.Circle, Center = new Vec2(0, 0), Radius = 5 };
var trBar = new DwgEntity { Handle = 54, Kind = DwgEntityType.Line, Start = new Vec2(-10, 0), End = new Vec2(10, 0) };
Ok(DwgParser.WinForms.EntityTrim.TryTrim(trCircle, new Vec2(0, 5), new List<DwgEntity> { trBar }, out var trArcPieces, out _)
   && trArcPieces.Count == 1 && trArcPieces[0].Kind == DwgEntityType.Arc, "圆修剪：被切成一段圆弧");
Ok(trArcPieces.Count == 1
   && Math.Abs(trArcPieces[0].StartAngle - Math.PI) < 1e-6
   && Math.Abs(trArcPieces[0].EndAngle - Math.PI * 2) < 1e-6, "圆修剪：保留 pi -> 2pi 的下半圈");

// 圆弧在 x=5 处被切断：交点为 pi/3，点 0.5 弧度处删 [0, pi/3]
var trArc = new DwgEntity
{
    Handle = 55,
    Kind = DwgEntityType.Arc,
    Center = new Vec2(0, 0),
    Radius = 10,
    StartAngle = 0,
    EndAngle = Math.PI / 2
};
var trVLine = new DwgEntity { Handle = 56, Kind = DwgEntityType.Line, Start = new Vec2(5, -10), End = new Vec2(5, 10) };
var trPick = new Vec2(10 * Math.Cos(0.5), 10 * Math.Sin(0.5));
Ok(DwgParser.WinForms.EntityTrim.TryTrim(trArc, trPick, new List<DwgEntity> { trVLine }, out var trArcRest, out _)
   && trArcRest.Count == 1 && Math.Abs(trArcRest[0].StartAngle - Math.PI / 3) < 1e-6,
   "圆弧修剪：删到交点 pi/3，剩余 [pi/3, pi/2]");

// 多段线可作为剪切边：直线段同样参与求交
var trPolyBound = new DwgEntity { Handle = 57, Kind = DwgEntityType.LwPolyline };
trPolyBound.Points.AddRange(new[] { new Vec2(5, -5), new Vec2(5, 5) });
trPolyBound.Bulges.AddRange(new[] { 0.0 });
Ok(DwgParser.WinForms.EntityTrim.TryTrim(trTarget, new Vec2(2, 0), new List<DwgEntity> { trPolyBound }, out var trFromPoly, out _)
   && trFromPoly.Count == 1 && Math.Abs(trFromPoly[0].Start.X - 5) < 1e-6, "多段线作剪切边：交点生效");

Console.WriteLine("== 延伸几何（EntityExtend 直线/圆弧） ==");
var exLine = new DwgEntity { Handle = 60, Kind = DwgEntityType.Line, Start = new Vec2(0, 0), End = new Vec2(5, 0) };
var exRight = new DwgEntity { Handle = 61, Kind = DwgEntityType.Line, Start = new Vec2(10, -5), End = new Vec2(10, 5) };
Ok(DwgParser.WinForms.EntityExtend.TryExtend(exLine, new Vec2(4.8, 0), new List<DwgEntity> { exRight }, out var exOut1, out _)
   && !exOut1.AtStart && Math.Abs(exOut1.Point.X - 10) < 1e-9 && Math.Abs(exOut1.Point.Y) < 1e-9,
   "直线延伸：点终点一端，延伸到 x=10 的边界");

var exLeft = new DwgEntity { Handle = 62, Kind = DwgEntityType.Line, Start = new Vec2(-5, -5), End = new Vec2(-5, 5) };
Ok(DwgParser.WinForms.EntityExtend.TryExtend(exLine, new Vec2(0.2, 0), new List<DwgEntity> { exLeft }, out var exOut2, out _)
   && exOut2.AtStart && Math.Abs(exOut2.Point.X + 5) < 1e-9,
   "直线延伸：点起点一端，反向延伸到 x=-5 的边界");
Ok(!DwgParser.WinForms.EntityExtend.TryExtend(exLine, new Vec2(4.8, 0), new List<DwgEntity> { exLeft }, out _, out var exWhy)
   && exWhy.Contains("没有找到边界"), "直线延伸：边界在反方向时拒绝（只向前不回头）");

// 圆弧：终点端从 pi/2 延伸到 3pi/2（x=0 竖线与整圆的两个交点之一）
var exArc = new DwgEntity
{
    Handle = 63,
    Kind = DwgEntityType.Arc,
    Center = new Vec2(0, 0),
    Radius = 10,
    StartAngle = 0,
    EndAngle = Math.PI / 2
};
var exVLine = new DwgEntity { Handle = 64, Kind = DwgEntityType.Line, Start = new Vec2(0, -20), End = new Vec2(0, 20) };
var exPickEnd = new Vec2(10 * Math.Cos(70 * Math.PI / 180), 10 * Math.Sin(70 * Math.PI / 180));
Ok(DwgParser.WinForms.EntityExtend.TryExtend(exArc, exPickEnd, new List<DwgEntity> { exVLine }, out var exOut3, out _)
   && !exOut3.AtStart && Math.Abs(exOut3.Angle - Math.PI * 1.5) < 1e-6,
   "圆弧延伸：点终点一端，终止角延到 3pi/2");

var exPickStart = new Vec2(10 * Math.Cos(10 * Math.PI / 180), 10 * Math.Sin(10 * Math.PI / 180));
Ok(DwgParser.WinForms.EntityExtend.TryExtend(exArc, exPickStart, new List<DwgEntity> { exVLine }, out var exOut4, out _)
   && exOut4.AtStart && Math.Abs(exOut4.Angle - Math.PI * 1.5) < 1e-6,
   "圆弧延伸：点起点一端，起始角回到 3pi/2（顺时针翻转）");

Ok(!DwgParser.WinForms.EntityExtend.CanExtend(new DwgEntity { Handle = 65, Kind = DwgEntityType.Circle, Radius = 5 }),
   "圆没有端点：不可延伸");

Console.WriteLine("== 拉伸几何（EntityStretch 窗口 + 夹点位移） ==");
var stLine = new DwgEntity { Handle = 70, Kind = DwgEntityType.Line, Start = new Vec2(0, 0), End = new Vec2(10, 0) };
var stGrips = new List<DwgParser.WinForms.EntityStretch.GripMove>();
var stMoves = new List<DwgEntity>();
var stAll = new List<DwgEntity> { stLine };

DwgParser.WinForms.EntityStretch.BuildPlan(stAll,
    DwgParser.WinForms.EntityStretch.StretchBox.From(new Vec2(-1, -1), new Vec2(11, 1)),
    new Vec2(0, 5), stGrips, stMoves);
Ok(stGrips.Count == 2 && stMoves.Count == 0
   && Math.Abs(stGrips[0].NewPoint.Y - 5) < 1e-9 && Math.Abs(stGrips[1].NewPoint.Y - 5) < 1e-9,
   "直线两端都在窗内：两个端点一起走（等于整体移动）");

DwgParser.WinForms.EntityStretch.BuildPlan(stAll,
    DwgParser.WinForms.EntityStretch.StretchBox.From(new Vec2(8, -1), new Vec2(12, 1)),
    new Vec2(0, 5), stGrips, stMoves);
Ok(stGrips.Count == 1 && stGrips[0].GripIndex == 1 && stMoves.Count == 0
   && Math.Abs(stGrips[0].NewPoint.X - 10) < 1e-9 && Math.Abs(stGrips[0].NewPoint.Y - 5) < 1e-9,
   "直线只有终点在窗内：只拉伸终点");

DwgParser.WinForms.EntityStretch.BuildPlan(stAll,
    DwgParser.WinForms.EntityStretch.StretchBox.From(new Vec2(4, -1), new Vec2(6, 1)),
    new Vec2(0, 5), stGrips, stMoves);
Ok(stGrips.Count == 0 && stMoves.Count == 1 && ReferenceEquals(stMoves[0], stLine),
   "直线两端都在窗外但穿过窗口：整体移动");

DwgParser.WinForms.EntityStretch.BuildPlan(stAll,
    DwgParser.WinForms.EntityStretch.StretchBox.From(new Vec2(20, 20), new Vec2(30, 30)),
    new Vec2(0, 5), stGrips, stMoves);
Ok(stGrips.Count == 0 && stMoves.Count == 0, "窗口没压到任何对象：不产生改动");

var stPoly = new DwgEntity { Handle = 71, Kind = DwgEntityType.LwPolyline };
stPoly.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(10, 0), new Vec2(10, 10) });
stPoly.Bulges.AddRange(new[] { 0.0, 0.0 });
var stPolyList = new List<DwgEntity> { stPoly };
DwgParser.WinForms.EntityStretch.BuildPlan(stPolyList,
    DwgParser.WinForms.EntityStretch.StretchBox.From(new Vec2(9, -1), new Vec2(11, 1)),
    new Vec2(5, 0), stGrips, stMoves);
Ok(stGrips.Count == 1 && stGrips[0].GripIndex == 1 && stMoves.Count == 0
   && Math.Abs(stGrips[0].NewPoint.X - 15) < 1e-9,
   "多段线只有中间顶点在窗内：只挪该顶点");

var stCircle = new DwgEntity { Handle = 72, Kind = DwgEntityType.Circle, Center = new Vec2(5, 5), Radius = 2 };
DwgParser.WinForms.EntityStretch.BuildPlan(new List<DwgEntity> { stCircle },
    DwgParser.WinForms.EntityStretch.StretchBox.From(new Vec2(4, 4), new Vec2(6, 6)),
    new Vec2(0, 3), stGrips, stMoves);
Ok(stGrips.Count == 1 && stGrips[0].GripIndex == 0
   && Math.Abs(stGrips[0].NewPoint.Y - 8) < 1e-9, "圆心在窗内：整体移动圆");

Console.WriteLine("== 修剪几何（EntityTrim 多段线目标） ==");
var trPl = new DwgEntity { Handle = 80, Kind = DwgEntityType.LwPolyline };
trPl.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(10, 0), new Vec2(10, 10) });
trPl.Bulges.AddRange(new[] { 0.0, 0.0 });
var trBdL = new DwgEntity { Handle = 81, Kind = DwgEntityType.Line, Start = new Vec2(4, -5), End = new Vec2(4, 5) };
var trBdR = new DwgEntity { Handle = 82, Kind = DwgEntityType.Line, Start = new Vec2(7, -5), End = new Vec2(7, 5) };
var trOne = new List<DwgEntity> { trBdL };

Ok(DwgParser.WinForms.EntityTrim.CanTrim(trPl), "多段线可作为修剪目标");

Ok(DwgParser.WinForms.EntityTrim.TryTrim(trPl, new Vec2(2, 0), trOne, out var trP1, out _)
   && trP1.Count == 1
   && trP1[0].Points.Count == 3
   && Math.Abs(trP1[0].Points[0].X - 4) < 1e-6 && Math.Abs(trP1[0].Points[0].Y) < 1e-9
   && !trP1[0].Closed,
   "多段线：点击第一段左半，剪掉头部，余一条从交点起");

Ok(DwgParser.WinForms.EntityTrim.TryTrim(trPl, new Vec2(6, 0), trOne, out var trP2, out _)
   && trP2.Count == 1
   && trP2[0].Points.Count == 2
   && Math.Abs(trP2[0].Points[1].X - 4) < 1e-6,
   "多段线：点击第一段右半，剪掉尾部，余一条到交点止");

var trTwo = new List<DwgEntity> { trBdL, trBdR };
Ok(DwgParser.WinForms.EntityTrim.TryTrim(trPl, new Vec2(5, 0), trTwo, out var trP3, out _)
   && trP3.Count == 2
   && Math.Abs(trP3[0].Points[^1].X - 4) < 1e-6
   && Math.Abs(trP3[1].Points[0].X - 7) < 1e-6,
   "多段线：两个切点夹住点击段，剪掉中间，余两条");

var trBox = new DwgEntity { Handle = 83, Kind = DwgEntityType.LwPolyline, Closed = true };
trBox.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(10, 0), new Vec2(10, 10), new Vec2(0, 10) });
trBox.Bulges.AddRange(new[] { 0.0, 0.0, 0.0, 0.0 });
var trHLine = new DwgEntity { Handle = 84, Kind = DwgEntityType.Line, Start = new Vec2(-5, 5), End = new Vec2(15, 5) };
Ok(DwgParser.WinForms.EntityTrim.TryTrim(trBox, new Vec2(5, 10), new List<DwgEntity> { trHLine },
       out var trP4, out _)
   && trP4.Count == 1 && !trP4[0].Closed
   && trP4[0].Points.Count == 4
   && Math.Abs(trP4[0].Points[0].X) < 1e-6 && Math.Abs(trP4[0].Points[0].Y - 5) < 1e-6
   && Math.Abs(trP4[0].Points[^1].X - 10) < 1e-6 && Math.Abs(trP4[0].Points[^1].Y - 5) < 1e-6,
   "闭合多段线：删一段后成为一条开放链，从区间终点绕回起点");

var trFar = new DwgEntity { Handle = 85, Kind = DwgEntityType.Line, Start = new Vec2(4, 20), End = new Vec2(4, 30) };
Ok(!DwgParser.WinForms.EntityTrim.TryTrim(trPl, new Vec2(2, 0), new List<DwgEntity> { trFar },
       out _, out string trWhy2) && trWhy2.Contains("没有交点"),
   "多段线与不相交的边界：拒绝而不是瞎删");

Console.WriteLine("== 延伸几何（EntityExtend 多段线目标） ==");
var exPl = new DwgEntity { Handle = 90, Kind = DwgEntityType.LwPolyline };
exPl.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(10, 0), new Vec2(10, 10) });
exPl.Bulges.AddRange(new[] { 0.0, 0.0 });
var exBdL = new DwgEntity { Handle = 91, Kind = DwgEntityType.Line, Start = new Vec2(-4, -5), End = new Vec2(-4, 5) };
var exTop = new DwgEntity { Handle = 92, Kind = DwgEntityType.Line, Start = new Vec2(-5, 14), End = new Vec2(15, 14) };

Ok(DwgParser.WinForms.EntityExtend.CanExtend(exPl), "多段线可作为延伸目标");

Ok(DwgParser.WinForms.EntityExtend.TryExtend(exPl, new Vec2(1, 0), new List<DwgEntity> { exBdL },
       out var exO1, out _)
   && exO1.AtStart && exO1.VertexIndex == 0 && exO1.BulgeIndex == -1
   && Math.Abs(exO1.Point.X + 4) < 1e-6 && Math.Abs(exO1.Point.Y) < 1e-9
   && double.IsNaN(exO1.Bulge),
   "多段线首段：沿反向延伸到边界，只改顶点不改凸度");

Ok(DwgParser.WinForms.EntityExtend.TryExtend(exPl, new Vec2(10, 9), new List<DwgEntity> { exTop },
       out var exO2, out _)
   && !exO2.AtStart && exO2.VertexIndex == 2 && exO2.BulgeIndex == -1
   && Math.Abs(exO2.Point.X - 10) < 1e-6 && Math.Abs(exO2.Point.Y - 14) < 1e-6,
   "多段线末段：沿正向延伸到边界");

var exMid = new DwgEntity { Handle = 96, Kind = DwgEntityType.LwPolyline };
exMid.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(10, 0), new Vec2(10, 10), new Vec2(0, 10) });
exMid.Bulges.AddRange(new[] { 0.0, 0.0, 0.0 });
Ok(!DwgParser.WinForms.EntityExtend.TryExtend(exMid, new Vec2(10, 5), new List<DwgEntity> { exTop },
       out _, out string exWhyPl2) && exWhyPl2.Contains("两端"),
   "多段线中段：没有可动端点，拒绝而不是猜方向");

var exClosed = new DwgEntity { Handle = 93, Kind = DwgEntityType.LwPolyline, Closed = true };
exClosed.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(10, 0), new Vec2(10, 10), new Vec2(0, 10) });
exClosed.Bulges.AddRange(new[] { 0.0, 0.0, 0.0, 0.0 });
Ok(!DwgParser.WinForms.EntityExtend.TryExtend(exClosed, new Vec2(5, 0), new List<DwgEntity> { exTop },
       out _, out string exWhyPl2Pl) && exWhyPl2Pl.Contains("闭合"),
   "闭合多段线：无自由端点，拒绝");

// 端段是四分之一圆弧（bulge=-0.4142 顺时针），圆心 (5,5) 半径 7.0711，末端在 135 度
var exArcPl = new DwgEntity { Handle = 94, Kind = DwgEntityType.LwPolyline };
exArcPl.Points.AddRange(new[] { new Vec2(0, 0), new Vec2(0, 10) });
exArcPl.Bulges.Add(0.0 - 0.4142135623730951);
var exBdR = new DwgEntity { Handle = 95, Kind = DwgEntityType.Line, Start = new Vec2(10, -5), End = new Vec2(10, 20) };
var exArcPick = new Vec2(
    5 + 7.07106781186548 * Math.Cos(Math.PI * 5 / 6),
    5 + 7.07106781186548 * Math.Sin(Math.PI * 5 / 6));
Ok(DwgParser.WinForms.EntityExtend.TryExtend(exArcPl, exArcPick, new List<DwgEntity> { exBdR },
       out var exO3, out _)
   && !exO3.AtStart && exO3.VertexIndex == 1 && exO3.BulgeIndex == 0
   && Math.Abs(exO3.Point.X - 10) < 1e-4 && Math.Abs(exO3.Point.Y - 10) < 1e-4
   && Math.Abs(exO3.Bulge + 1.0) < 1e-4,
   "多段线弧段末端：圆心不动、扫角外扩到边界，凸度按新扫角重算为半圆");

Console.WriteLine("== 多选批量属性（EntityInspector.MergeMulti） ==");
int mv1 = 1, mv2 = 7;
// 产品约定是「Apply 返回 null = 改值成功」，测试里必须照用（空串会被当成错误信息）；
// 本文件没开 nullable 上下文，声明 string? 会触发 CS8632，所以只为这两行抑制告警。
#pragma warning disable CS8632
System.Func<string, string?> setColor1 = t =>
{
    if (!int.TryParse(t, System.Globalization.NumberStyles.Integer,
                      System.Globalization.CultureInfo.InvariantCulture, out int v)) return "非法整数";
    mv1 = v;
    return null;
};
System.Func<string, string?> setColor2 = t =>
{
    if (!int.TryParse(t, System.Globalization.NumberStyles.Integer,
                      System.Globalization.CultureInfo.InvariantCulture, out int v)) return "非法整数";
    mv2 = v;
    return null;
};
#pragma warning restore CS8632
var mt1 = new List<DwgParser.WinForms.PropRow>
{
    new() { Name = "颜色索引", Value = "1", Kind = DwgParser.WinForms.PropKind.Integer, Apply = setColor1 },
    new() { Name = "半径", Value = "5", Kind = DwgParser.WinForms.PropKind.Number, Apply = _ => null },
    new() { Name = "句柄", Value = "0x1", Kind = DwgParser.WinForms.PropKind.ReadOnly },
};
var mt2 = new List<DwgParser.WinForms.PropRow>
{
    new() { Name = "颜色索引", Value = "7", Kind = DwgParser.WinForms.PropKind.Integer, Apply = setColor2 },
    new() { Name = "半径", Value = "5", Kind = DwgParser.WinForms.PropKind.Number, Apply = _ => null },
    new() { Name = "句柄", Value = "0x2", Kind = DwgParser.WinForms.PropKind.ReadOnly },
};

var mergedMulti = DwgParser.WinForms.EntityInspector.MergeMulti(
    new List<IReadOnlyList<DwgParser.WinForms.PropRow>> { mt1, mt2 });
Ok(mergedMulti.Count == 2 && mergedMulti[0].Name == "颜色索引" && mergedMulti[1].Name == "半径",
   "多选合并：只留共同可写字段，只读字段不出现");
Ok(mergedMulti[0].Value == DwgParser.WinForms.EntityInspector.MultiValuePlaceholder
   && mergedMulti[1].Value == "5",
   "多选合并：值不同显示占位符，值相同显示实际值");
Ok(mergedMulti[0].Apply!("3") == null && mv1 == 3 && mv2 == 3,
   "多选合并：一次改值批量应用到每个实体");

var mt3 = new List<DwgParser.WinForms.PropRow>
{
    new() { Name = "颜色索引", Value = "1", Kind = DwgParser.WinForms.PropKind.Integer, Apply = _ => null },
};
var mergedSubset = DwgParser.WinForms.EntityInspector.MergeMulti(
    new List<IReadOnlyList<DwgParser.WinForms.PropRow>> { mt1, mt3 });
Ok(mergedSubset.Count == 1 && mergedSubset[0].Name == "颜色索引",
   "多选合并：字段取交集，只有一个实体支持的字段不出现");

var mtBad = new List<DwgParser.WinForms.PropRow>
{
    new() { Name = "颜色索引", Value = "1", Kind = DwgParser.WinForms.PropKind.Integer,
            Apply = t => t == "9" ? "颜色索引应在 0-256" : null },
    new() { Name = "半径", Value = "5", Kind = DwgParser.WinForms.PropKind.Number, Apply = _ => null },
};
var mergedBad = DwgParser.WinForms.EntityInspector.MergeMulti(
    new List<IReadOnlyList<DwgParser.WinForms.PropRow>> { mt1, mtBad });
Ok(mergedBad[0].Apply!("9") == "颜色索引应在 0-256",
   "多选合并：任一实体解析失败即整批报错，不静默半成功");

Console.WriteLine("== 属性改值撤销（PropertyEditUnit） ==");
// 单实体：Read 与 Value 走同一份格式化，撤销就是把旧文本喂回同一行的 Apply
int pv = 1;
string PRead() => pv.ToString(System.Globalization.CultureInfo.InvariantCulture);
var pRow = new DwgParser.WinForms.PropRow
{
    Name = "颜色索引",
    Value = PRead(),
    Kind = DwgParser.WinForms.PropKind.Integer,
    Read = PRead,
    Apply = t =>
    {
        if (!int.TryParse(t, System.Globalization.NumberStyles.Integer,
                          System.Globalization.CultureInfo.InvariantCulture, out int v)) return "非法整数";
        pv = v;
        return "";
    }
};
// 只测文本回写（RestoreTexts），不构造 DwgScene：场景是私有构造，只能从文件加载
var pUnit = new DwgParser.WinForms.PropertyEditUnit("颜色索引",
    System.Array.Empty<DwgParser.Core.Objects.DwgEntity>(), "5");
pUnit.Record(pRow, pRow.Read!());
pRow.Apply!.Invoke("5");
Ok(pv == 5, "属性改值：Apply 后字段取到新值");
pUnit.RestoreTexts(undo: true);
Ok(pv == 1, "属性改值：撤销把字段写回旧值");
pUnit.RestoreTexts(undo: false);
Ok(pv == 5, "属性改值：重做把字段写回新值");

// 多选：合并行必须把子行原样留出来，撤销才能逐实体写回各自旧值
mv1 = 1;
mv2 = 7;
DwgParser.WinForms.PropRow C1() => new()
{
    Name = "颜色索引",
    Value = mv1.ToString(System.Globalization.CultureInfo.InvariantCulture),
    Kind = DwgParser.WinForms.PropKind.Integer,
    Read = () => mv1.ToString(System.Globalization.CultureInfo.InvariantCulture),
    Apply = setColor1
};
DwgParser.WinForms.PropRow C2() => new()
{
    Name = "颜色索引",
    Value = mv2.ToString(System.Globalization.CultureInfo.InvariantCulture),
    Kind = DwgParser.WinForms.PropKind.Integer,
    Read = () => mv2.ToString(System.Globalization.CultureInfo.InvariantCulture),
    Apply = setColor2
};
var mergedR = DwgParser.WinForms.EntityInspector.MergeMulti(
    new List<IReadOnlyList<DwgParser.WinForms.PropRow>>
    {
        new List<DwgParser.WinForms.PropRow> { C1() },
        new List<DwgParser.WinForms.PropRow> { C2() }
    });
Ok(mergedR[0].Parts is { Count: 2 }, "多选合并行把每实体的子行原样带出");
var mOld = new List<string>();
foreach (var part in mergedR[0].Parts!) mOld.Add(part.Read!());
Ok(mOld[0] == "1" && mOld[1] == "7", "多选子行各自读回自己的旧值");
mergedR[0].Apply!.Invoke("3");
Ok(mv1 == 3 && mv2 == 3, "多选改值：一次输入批量落到每个实体");
var mUnit = new DwgParser.WinForms.PropertyEditUnit("颜色索引",
    System.Array.Empty<DwgParser.Core.Objects.DwgEntity>(), "3");
for (int i = 0; i < mOld.Count; i++) mUnit.Record(mergedR[0].Parts![i], mOld[i]);
mUnit.RestoreTexts(undo: true);
Ok(mv1 == 1 && mv2 == 7, "多选撤销：逐实体写回各自旧值，不是统一写一个值");
mUnit.RestoreTexts(undo: false);
Ok(mv1 == 3 && mv2 == 3, "多选重做：逐实体写回新值");

// 写回编辑登记（setMTextInsert）：登记/领用/覆盖/复位四态语义，锁定「算子只认句柄」的契约
{
    var mtiOp = new DwgParser.Core.Format.SetMTextInsertOp(0x84D1, 7.5, -3.25);
    Ok(mtiOp.Target == 0x84D1, "setMTextInsert：句柄登记为 Target（写侧据此定位该枚）");
    Ok(mtiOp.X == 7.5 && mtiOp.Y == -3.25, "setMTextInsert：X/Y 原样带入（不归一、不取整）");

    DwgParser.Core.Objects.WriteSideEdits.Reset();
    Ok(!DwgParser.Core.Objects.WriteSideEdits.HasMTextInsertEdits, "MTEXT 插点登记：复位后为空");

    var mtiEdit = new DwgParser.Core.Objects.WriteSideEdits.MTextInsertEdit(7.5, -3.25);
    Ok(mtiEdit.Equals(new DwgParser.Core.Objects.WriteSideEdits.MTextInsertEdit(7.5, -3.25)),
        "MTEXT 插点记录是值语义（同参两枚相等）");
    Ok(!mtiEdit.Equals(new DwgParser.Core.Objects.WriteSideEdits.MTextInsertEdit(7.5, -3.2500001)),
        "MTEXT 插点记录逐位比较（差 1e-7 即不等）");

    DwgParser.Core.Objects.WriteSideEdits.MarkMTextInsertEdited(0x84D1, mtiEdit);
    Ok(DwgParser.Core.Objects.WriteSideEdits.HasMTextInsertEdits, "MTEXT 插点登记：登记后有待办");
    var gotMti = DwgParser.Core.Objects.WriteSideEdits.MTextInsertEditFor(0x84D1);
    Ok(gotMti is { } g0 && g0.X == 7.5 && g0.Y == -3.25, "MTEXT 插点登记：按句柄取回同值");

    var pendMti = new List<ulong>(DwgParser.Core.Objects.WriteSideEdits.UnappliedMTextInsertEdits);
    Ok(pendMti.Count == 1 && pendMti[0] == 0x84D1, "MTEXT 插点登记：未领用集合含该句柄且只一枚");

    DwgParser.Core.Objects.WriteSideEdits.MarkMTextInsertEdited(0x84D1,
        new DwgParser.Core.Objects.WriteSideEdits.MTextInsertEdit(1.0, 2.0));
    var gotMti2 = DwgParser.Core.Objects.WriteSideEdits.MTextInsertEditFor(0x84D1);
    Ok(gotMti2 is { } g1 && g1.X == 1.0 && g1.Y == 2.0
        && DwgParser.Core.Objects.WriteSideEdits.UnappliedMTextInsertEdits.Count == 1,
        "MTEXT 插点登记：同句柄再登记即覆盖（不叠两枚）");

    DwgParser.Core.Objects.WriteSideEdits.MarkMTextInsertEdited(0x84D2,
        new DwgParser.Core.Objects.WriteSideEdits.MTextInsertEdit(-9.0, 4.5));
    Ok(DwgParser.Core.Objects.WriteSideEdits.UnappliedMTextInsertEdits.Count == 2,
        "MTEXT 插点登记：不同句柄各记一枚");

    DwgParser.Core.Objects.WriteSideEdits.ConsumeMTextInsertEdit(0x84D1);
    Ok(DwgParser.Core.Objects.WriteSideEdits.MTextInsertEditFor(0x84D1) is null
        && DwgParser.Core.Objects.WriteSideEdits.MTextInsertEditFor(0x84D2) is not null,
        "MTEXT 插点登记：领用只摘该枚，另一枚仍在");

    DwgParser.Core.Objects.WriteSideEdits.Reset();
    Ok(DwgParser.Core.Objects.WriteSideEdits.MTextInsertEditFor(0x84D2) is null
        && !DwgParser.Core.Objects.WriteSideEdits.HasMTextInsertEdits,
        "MTEXT 插点登记：整体复位清空（不把残留编辑带进下一张图）");
}

Console.WriteLine($"----\n{_total - _fail}/{_total} PASS");
if (args.Length >= 2 && args[0] == "pick")
{
    var scene = DwgParser.WinForms.DwgScene.Load(args[1]);
    var ents = scene.VisibleEntities;
    Console.WriteLine($"可见实体 {ents.Count}");
    if (ents.Count == 0) return 1;
    var target = ents[0];
    var b = scene.BoundsOf(target);
    double cx = (b.MinX + b.MaxX) / 2, cy = (b.MinY + b.MaxY) / 2;
    var hit = DwgParser.WinForms.EntityHitTest.Pick(scene, cx, cy, 8.0);
    Ok(hit is not null, "实体包围盒中心处 Pick 命中");
    var again = DwgParser.WinForms.EntityHitTest.Pick(scene, cx, cy, 8.0);
    Ok(ReferenceEquals(hit, again), "Pick 确定性（两次同果）");
    var far = DwgParser.WinForms.EntityHitTest.Pick(scene, b.MaxX + 1e7, b.MaxY + 1e7, 1.0);
    Ok(far is null, "图幅外远点 Pick 为 null");
    var wide = DwgParser.WinForms.EntityHitTest.Pick(scene, b.MaxX + 1e7, b.MaxY + 1e7, 5e7);
    Ok(wide is not null, "巨容差下必有命中");
Console.WriteLine($"----\n{_total - _fail}/{_total} PASS");
    return _fail == 0 ? 0 : 1;
}

return _fail == 0 ? 0 : 1;
