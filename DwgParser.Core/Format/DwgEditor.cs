// AI生成
using System.Security.Cryptography;
using System.Text;
using DwgParser.Core.Objects;

namespace DwgParser.Core.Format;

public static class DwgEditor
{
    public static EditReport Apply(IDwgFile file, IReadOnlyList<EditOp> ops, string outPath,
        DwgVersion? target = null)
    {
        ArgumentNullException.ThrowIfNull(file);
        ArgumentNullException.ThrowIfNull(ops);
        var walk = file.GetObjects();
        int entitiesBefore = walk.Entities.Count(e => !e.IsErased);
        int objectsBefore = walk.ObjectsSeen;

        var outcomes = new List<OpOutcome>(ops.Count);
        var dropped = new List<ulong>();
        var expected = new Dictionary<ulong, string>();
        var expectedTag = new Dictionary<ulong, string>();
        var expectedGeom = new Dictionary<ulong, (double X, double Y, double H)>();
        var expectedPoly = new Dictionary<ulong, PolyExpect>();
        var expectedShape = new Dictionary<ulong, ShapeExpect>();
        DwgVersion tgt = target ?? file.Version;
        try
        {
            for (int i = 0; i < ops.Count; i++)
            {
                string? why;
                OpStatus st;
                switch (ops[i])
                {
                    case DeleteOp d:
                        why = RegisterDelete(walk, d.Handle, dropped);
                        st = why is null ? OpStatus.Applied : OpStatus.Rejected;
                        Add(outcomes, i, "delete", d.Handle, st, why);
                        break;
                    case SetTextOp s:
                        why = RegisterText(walk, s.Handle, s.Value, expected);
                        st = why is null ? OpStatus.Applied : OpStatus.Rejected;
                        Add(outcomes, i, "setText", s.Handle, st, why);
                        break;
                    case SetAttribOp a:
                        why = RegisterAttrib(file, walk, a, expected, expectedTag);
                        st = why is null ? OpStatus.Applied : OpStatus.Rejected;
                        Add(outcomes, i, "setAttrib", a.Handle, st, why);
                        break;
                    case AddMTextOp m:
                        why = RegisterAddMText(file, tgt, walk, m, expected, expectedGeom,
                            out ulong newHandle);
                        st = why is null ? OpStatus.Applied : OpStatus.Rejected;
                        Add(outcomes, i, "addMText", newHandle, st, why);
                        break;
                    case AddPolylineOp p:
                        why = RegisterAddPolyline(file, tgt, walk, p, expectedPoly,
                            out ulong newPolyHandle);
                        st = why is null ? OpStatus.Applied : OpStatus.Rejected;
                        Add(outcomes, i, "addPolyline", newPolyHandle, st, why);
                        break;
                    case AddLineOp l:
                        why = RegisterAddLine(file, tgt, walk, l, expectedShape,
                            out ulong newLineHandle);
                        st = why is null ? OpStatus.Applied : OpStatus.Rejected;
                        Add(outcomes, i, "addLine", newLineHandle, st, why);
                        break;
                    case AddCircleOp c:
                        why = RegisterAddCircle(file, tgt, walk, c, expectedShape,
                            out ulong newCircleHandle);
                        st = why is null ? OpStatus.Applied : OpStatus.Rejected;
                        Add(outcomes, i, "addCircle", newCircleHandle, st, why);
                        break;
                    case AddArcOp a2:
                        why = RegisterAddArc(file, tgt, walk, a2, expectedShape,
                            out ulong newArcHandle);
                        st = why is null ? OpStatus.Applied : OpStatus.Rejected;
                        Add(outcomes, i, "addArc", newArcHandle, st, why);
                        break;
                    case MoveEntityOp mv:
                        why = RegisterMoveEntity(walk, mv, expectedShape);
                        st = why is null ? OpStatus.Applied : OpStatus.Rejected;
                        Add(outcomes, i, "moveEntity", mv.Handle, st, why);
                        break;
                    case SetRadiusOp sr:
                        why = RegisterSetRadius(walk, sr, expectedShape);
                        st = why is null ? OpStatus.Applied : OpStatus.Rejected;
                        Add(outcomes, i, "setRadius", sr.Handle, st, why);
                        break;
                    case SetEndpointOp se:
                        why = RegisterSetEndpoint(walk, se, expectedShape);
                        st = why is null ? OpStatus.Applied : OpStatus.Rejected;
                        Add(outcomes, i, "setEndpoint", se.Handle, st, why);
                        break;
                    case MovePolylineVertexOp mvp:
                        why = RegisterMovePolylineVertex(walk, mvp, expectedPoly);
                        st = why is null ? OpStatus.Applied : OpStatus.Rejected;
                        Add(outcomes, i, "movePolylineVertex", mvp.Handle, st, why);
                        break;
                    default:
                        Add(outcomes, i, Name(ops[i]), ops[i].Target ?? 0, OpStatus.Rejected,
                            "射程外：该算子本轮未实证");
                        break;
                }
            }

            var touched = new HashSet<ulong>(dropped);
            foreach (var k in expected.Keys) touched.Add(k);
            foreach (var k in expectedPoly.Keys) touched.Add(k);
            foreach (var k in expectedShape.Keys) touched.Add(k);
            var coverage = new ReferenceCoverage(walk.ObjectsDecoded,
                walk.ObjectsSeen - walk.ObjectsDecoded,
                walk.ObjectsDecoded == walk.ObjectsSeen);
            string fpBefore = FingerprintUntouched(walk, touched);

            if (outcomes.Any(o => o.Status == OpStatus.Rejected))
                return Report(file, outPath, 0, false, entitiesBefore, objectsBefore,
                    entitiesBefore, objectsBefore, 0,
                    outcomes.Select(o => o.Status == OpStatus.Rejected ? o : o with
                    {
                        Status = OpStatus.Rejected,
                        Verified = false,
                        Reason = "同单内有他枚被拒，整体不落盘。"
                    }).ToList(), "", "", coverage);

            string tmpPath = outPath + ".tmp";
            WriteSideEdits.MarkObjectStreamEdited();
            WriteSideEdits.SetEditedWalk(walk);
            DwgConverter.Save(file, tgt, tmpPath);

            var rw = DwgConverter.Load(tmpPath).GetObjects();
            bool ok = rw.Errors <= walk.Errors;
            var unclaimed = new HashSet<ulong>(WriteSideEdits.UnappliedAttributeEdits);

            var verified = new List<OpOutcome>(outcomes.Count);
            foreach (var o in outcomes)
            {
                string? miss = Verify(rw, o, expected, expectedTag, expectedGeom, expectedPoly,
                    expectedShape, unclaimed);
                ok &= miss is null;
                verified.Add(o with
                {
                    Verified = miss is null,
                    Status = miss is null ? o.Status : OpStatus.Unapplied,
                    Reason = miss
                });
            }

            long productBytes = new FileInfo(tmpPath).Length;
            if (ok) File.Move(tmpPath, outPath, overwrite: true);
            else File.Delete(tmpPath);

            return Report(file, outPath, ok ? productBytes : 0, ok, entitiesBefore, objectsBefore,
                rw.Entities.Count(e => !e.IsErased), rw.ObjectsSeen, rw.Errors, verified, fpBefore,
                FingerprintUntouched(rw, touched), coverage);
        }
        finally
        {
            WriteSideEdits.Reset();
        }
    }

    public static InspectResult Inspect(IDwgFile file, string? kindOnly = null,
        string? contains = null, int limit = 0)
    {
        ArgumentNullException.ThrowIfNull(file);
        var walk = file.GetObjects();
        var list = new List<EditCandidate>();
        foreach (var e in walk.Entities.Where(x => !x.IsErased).OrderBy(x => x.Handle))
        {
            if (kindOnly is not null && KindName(e.Kind) != kindOnly) continue;
            if (contains is not null && !e.TextValue.Contains(contains,
                    StringComparison.OrdinalIgnoreCase)) continue;
            var ops = new List<string>();
            if (TextRejection(walk, e.Handle, e.TextValue + " ") is null) ops.Add("setText");
            if (AttribRejection(walk, e.Handle) is null) ops.Add("setAttrib");
            if (DeleteRejection(walk, e.Handle) is null) ops.Add("delete");
            if (ops.Count == 0) continue;
            list.Add(new EditCandidate(e.Handle, KindName(e.Kind), e.TextValue, ops));
            if (limit > 0 && list.Count >= limit) break;
        }
        return new InspectResult(file.VersionName, walk.ObjectsDecoded,
            walk.ObjectsSeen - walk.ObjectsDecoded, list);
    }

    private static void Add(List<OpOutcome> list, int index, string name, ulong handle,
        OpStatus status, string? reason)
        => list.Add(new OpOutcome(index, name, handle, status, false, reason));

    private static string Name(EditOp op) => op switch
    {
        AddMTextOp _ => "addMText",
        AddPolylineOp _ => "addPolyline",
        AddLineOp _ => "addLine",
        AddCircleOp _ => "addCircle",
        AddArcOp _ => "addArc",
        MoveEntityOp _ => "moveEntity",
        SetRadiusOp _ => "setRadius",
        SetEndpointOp _ => "setEndpoint",
        MovePolylineVertexOp _ => "movePolylineVertex",
        _ => op.GetType().Name,
    };

    internal static string KindName(DwgEntityType kind) => kind.ToString();


    internal static string? DeleteRejection(DwgObjectReader.WalkResult walk, ulong handle)
    {
        var ent = walk.Entities.Find(e => e.Handle == handle && !e.IsErased);
        if (ent is null) return $"射程外：h={handle:X} 不是本图里的存活实体。";
        if (ent.Kind is DwgEntityType.BlockHeader or DwgEntityType.Block or DwgEntityType.EndBlk
            or DwgEntityType.SeqEnd or DwgEntityType.Insert or DwgEntityType.Attrib
            or DwgEntityType.AttDef)
            return $"射程外：{ent.Kind} 是结构宿主/属性族，摘帧不同步其计数与序列 = 制造悬挂引用。";
        if (!walk.Records.Any(r => r.Handle == handle))
            return $"射程外：h={handle:X} 在对象流里没有对应记录（写侧无搬运面）。";

        foreach (var r in walk.Records)
        {
            if (r.Handle == handle || r.Handle == ent.OwnerHandle) continue;
            if (r.BlockOwnedHandles?.Contains(handle) == true)
                return $"射程外：h={r.Handle:X}（非本枚宿主）的 owned 向量指向它。";
            if (r.ReactorHandles.Any(hr => hr.Resolve(r.Handle) == handle))
                return $"射程外：h={r.Handle:X} 的反应器指向它。";
        }
        return null;
    }

    internal static string? TextRejection(DwgObjectReader.WalkResult walk, ulong handle,
        string value)
    {
        var ent = walk.Entities.Find(e => e.Handle == handle && !e.IsErased);
        if (ent is null) return $"射程外：h={handle:X} 不是本图里的存活实体。";
        if (ent.Kind is not (DwgEntityType.MText or DwgEntityType.Text))
            return $"射程外：setText 只接 TEXT/MTEXT，本枚是 {ent.Kind}。";
        var rec = walk.Records.Find(r => r.Handle == handle);
        if (rec is null) return $"射程外：h={handle:X} 在对象流里没有对应记录（写侧无搬运面）。";
        if (rec.StringFields.Count == 0) return $"射程外：h={handle:X} 未捕获任何串字段。";
        if (rec.StringFields[0].Value != ent.TextValue)
            return $"射程外：h={handle:X} 的串捕获[0] 与实体正文不一致 ⇒ 序位不可信，未改。";
        return value is null ? "射程外：新值缺失。" : null;
    }

    internal static string? AttribRejection(DwgObjectReader.WalkResult walk, ulong handle)
    {
        var ent = walk.Entities.Find(e => e.Handle == handle && !e.IsErased);
        if (ent is null || ent.Kind != DwgEntityType.Attrib)
            return $"射程外：h={handle:X} 不是 ATTRIB。";
        var rec = walk.Records.Find(r => r.Handle == handle);
        if (rec is null || rec.StringFields.Count < 2)
            return $"射程外：h={handle:X} 的串捕获不足两枚（正文 + 标记）。";
        if (rec.StringFields[0].Value != ent.TextValue || rec.StringFields[1].Value != ent.Tag)
            return $"射程外：h={handle:X} 的串捕获与实体槽不一致 ⇒ 序位不可信，未改。";
        return null;
    }


    private static string? RegisterDelete(DwgObjectReader.WalkResult walk, ulong handle,
        List<ulong> dropped)
    {
        string? why = DeleteRejection(walk, handle);
        if (why is null)
        {
            WriteSideEdits.MarkDropped(handle);
            dropped.Add(handle);
        }
        return why;
    }

    private static string? RegisterText(DwgObjectReader.WalkResult walk, ulong handle,
        string value, Dictionary<ulong, string> expected)
    {
        string? why = TextRejection(walk, handle, value);
        if (why is null)
        {
            var rec = walk.Records.First(r => r.Handle == handle);
            var ent = walk.Entities.First(e => e.Handle == handle);
            rec.StringFields[0] = rec.StringFields[0] with { Value = value };
            ent.TextValue = value;
            WriteSideEdits.MarkAttributeEdited(handle,
                new[] { new WriteSideEdits.StringFieldEdit(0, value) });
            expected[handle] = value;
        }
        return why;
    }

    private static string? RegisterAttrib(IDwgFile file, DwgObjectReader.WalkResult walk,
        SetAttribOp a, Dictionary<ulong, string> expected, Dictionary<ulong, string> expectedTag)
    {
        string? why = DwgAttributeEditor.TryEdit(file, a.Handle, a.Text, a.Tag);
        if (why is null)
        {
            var e = walk.Entities.First(x => x.Handle == a.Handle);
            if (a.Text is not null) expected[a.Handle] = a.Text;
            else expected[a.Handle] = e.TextValue;
            if (a.Tag is not null) expectedTag[a.Handle] = a.Tag;
        }
        return why;
    }

    private static string? RegisterAddMText(IDwgFile file, DwgVersion target,
        DwgObjectReader.WalkResult walk, AddMTextOp m, Dictionary<ulong, string> expected,
        Dictionary<ulong, (double X, double Y, double H)> expectedGeom, out ulong newHandle)
    {
        newHandle = 0;
        if (m.Value.Length == 0) return "射程外：addMText 的正文为空。";
        if (target == DwgVersion.AC1015 && file.Version != DwgVersion.AC1015)
            return "射程外：AC1015 目标的合成帧只在「源同为 AC1015」的链首支上实证过（异档源未验）。";

        if (m.Layer is not null)
            return "射程外：按名指定图层本轮未实装（新帧现借图内既有层，见 PickStyleAndLayer）。";

        newHandle = SyntheticDrawingBuilder.AppendMText(walk, m.X, m.Y, m.Value, m.Height,
            FileHeader.LegacyEncodingOf(file.RawFile ?? Array.Empty<byte>()), target);
        if (newHandle == 0)
            return "射程外：R2000 宿主块头链首那枚引用装不下新句柄（同宽改写落空，不交出一枚无人认领的帧）。";
        expected[newHandle] = m.Value;
        expectedGeom[newHandle] = (m.X, m.Y, m.Height);
        return null;
    }

    /// <summary>
    /// 多段线的回读期望：顶点数、首点、闭合标志。Index ≥ 0 时另验该序号的顶点坐标
    /// （movePolylineVertex 用）；Bulges 非空时逐枚比对凸度流（改顶点不得把弧段写成直线）。
    /// </summary>
    private readonly record struct PolyExpect(int Count, double X0, double Y0, bool Closed,
        int Index = -1, double VX = 0, double VY = 0, double[]? Bulges = null);

    private static string? RegisterAddPolyline(IDwgFile file, DwgVersion target,
        DwgObjectReader.WalkResult walk, AddPolylineOp p, Dictionary<ulong, PolyExpect> expected,
        out ulong newHandle)
    {
        newHandle = 0;
        if (p.X.Length != p.Y.Length || p.X.Length < 2)
            return "射程外：addPolyline 的顶点须 X/Y 成对且不少于两枚。";
        if (target == DwgVersion.AC1015 && file.Version != DwgVersion.AC1015)
            return "射程外：AC1015 目标的合成帧只在「源同为 AC1015」的链首支上实证过（异档源未验）。";
        if (p.Layer is not null)
            return "射程外：按名指定图层本轮未实装（新帧现借图内既有层，见 PickStyleAndLayer）。";

        newHandle = SyntheticDrawingBuilder.AppendPolyline(walk, p.X, p.Y, p.Closed, target);
        if (newHandle == 0)
            return "射程外：R2000 宿主块头链首那枚引用装不下新句柄（同宽改写落空，不交出一枚无人认领的帧）。";
        expected[newHandle] = new PolyExpect(p.X.Length, p.X[0], p.Y[0], p.Closed);
        return null;
    }

    /// <summary>
    /// 改既有 LWPOLYLINE 的一枚顶点：只换顶点表里的一个数对，其余字段（凸度、顶点起止宽、
    /// 常数宽、厚度、拉伸、高程、闭合、多段线生成标志）原样交给写侧重写。
    /// 登记的首点/顶点数/闭合与顶点序号四条自证合起来 ≈ 「除该顶点外整枚未走样」。
    /// </summary>
    private static string? RegisterMovePolylineVertex(DwgObjectReader.WalkResult walk,
        MovePolylineVertexOp op, Dictionary<ulong, PolyExpect> expected)
    {
        var ent = walk.Entities.Find(e => e.Handle == op.Handle && !e.IsErased);
        if (ent is null) return $"射程外：h={op.Handle:X} 不是本图里的存活实体。";
        if (ent.Kind != DwgEntityType.LwPolyline)
            return $"射程外：movePolylineVertex 只接 LWPOLYLINE，本枚是 {ent.Kind}。";
        int count = ent.Points.Count;
        if (count == 0) return $"射程外：h={op.Handle:X} 的顶点表为空。";
        if (op.Index < 0 || op.Index >= count)
            return $"射程外：顶点序号 {op.Index} 越界（本枚 {count} 个顶点，合法 0..{count - 1}）。";
        if (!walk.Records.Any(r => r.Handle == op.Handle))
            return $"射程外：h={op.Handle:X} 在对象流里没有对应记录（写侧无搬运面）。";
        var cur = ent.Points[op.Index];
        if (Math.Abs(cur.X - op.X) <= 1e-12 && Math.Abs(cur.Y - op.Y) <= 1e-12)
            return "射程外：给定坐标与原顶点一致，几何不变，不落盘。";

        var xs = new double[count];
        var ys = new double[count];
        for (int i = 0; i < count; i++) { xs[i] = ent.Points[i].X; ys[i] = ent.Points[i].Y; }
        xs[op.Index] = op.X;
        ys[op.Index] = op.Y;

        var poly = new SyntheticPolyline
        {
            X = xs,
            Y = ys,
            Closed = ent.Closed,
            PlineGen = ent.PlineGen,
            Bulges = ent.Bulges.Count > 0 ? ent.Bulges.ToArray() : null,
            StartWidths = ent.VertexStartWidths.Count > 0 ? ent.VertexStartWidths.ToArray() : null,
            EndWidths = ent.VertexEndWidths.Count > 0 ? ent.VertexEndWidths.ToArray() : null,
            HasConstantWidth = ent.ConstantWidth != 0,
            ConstantWidth = ent.ConstantWidth,
            HasElevation = ent.Elevation != 0,
            Elevation = ent.Elevation,
            HasThickness = ent.Thickness != 0,
            Thickness = ent.Thickness,
            HasExtrusion = Math.Abs(ent.ExtrusionZ - 1.0) > 1e-12,
            ExtrusionX = 0,
            ExtrusionY = 0,
            ExtrusionZ = ent.ExtrusionZ,
        };
        WriteSideEdits.MarkGeometryEdited(op.Handle,
            new WriteSideEdits.GeometryEdit(SynthEntityKind.LwPolyline, null, null, null, poly));
        expected[op.Handle] = new PolyExpect(count, xs[0], ys[0], ent.Closed,
            op.Index, op.X, op.Y, poly.Bulges);
        return null;
    }

    /// <summary>直线/圆/弧的回读期望：实体族 + 三个主参数（直线=起点X/起点Y/终点X；圆与弧=心X/心Y/半径）。</summary>
    private readonly record struct ShapeExpect(DwgEntityType Kind, double A, double B, double C,
        double D = double.NaN);

    private static string? RegisterAddLine(IDwgFile file, DwgVersion target,
        DwgObjectReader.WalkResult walk, AddLineOp l, Dictionary<ulong, ShapeExpect> expected,
        out ulong newHandle)
    {
        newHandle = 0;
        if (target == DwgVersion.AC1015 && file.Version != DwgVersion.AC1015)
            return "射程外：AC1015 目标的合成帧只在「源同为 AC1015」的链首支上实证过（异档源未验）。";
        if (l.Layer is not null)
            return "射程外：按名指定图层本轮未实装（新帧现借图内既有层，见 PickStyleAndLayer）。";
        newHandle = SyntheticDrawingBuilder.AppendLine(walk, l.Sx, l.Sy, l.Sz, l.Ex, l.Ey, l.Ez, target);
        if (newHandle == 0)
            return "射程外：R2000 宿主块头链首那枚引用装不下新句柄（同宽改写落空，不交出一枚无人认领的帧）。";
        expected[newHandle] = new ShapeExpect(DwgEntityType.Line, l.Sx, l.Sy, l.Ex);
        return null;
    }

    private static string? RegisterAddCircle(IDwgFile file, DwgVersion target,
        DwgObjectReader.WalkResult walk, AddCircleOp c, Dictionary<ulong, ShapeExpect> expected,
        out ulong newHandle)
    {
        newHandle = 0;
        if (c.Radius <= 0 || !double.IsFinite(c.Radius))
            return "射程外：addCircle 的半径须为正有限值。";
        if (target == DwgVersion.AC1015 && file.Version != DwgVersion.AC1015)
            return "射程外：AC1015 目标的合成帧只在「源同为 AC1015」的链首支上实证过（异档源未验）。";
        if (c.Layer is not null)
            return "射程外：按名指定图层本轮未实装（新帧现借图内既有层，见 PickStyleAndLayer）。";
        newHandle = SyntheticDrawingBuilder.AppendCircle(walk, c.Cx, c.Cy, 0, c.Radius, 0, target);
        if (newHandle == 0)
            return "射程外：R2000 宿主块头链首那枚引用装不下新句柄（同宽改写落空，不交出一枚无人认领的帧）。";
        expected[newHandle] = new ShapeExpect(DwgEntityType.Circle, c.Cx, c.Cy, c.Radius);
        return null;
    }

    private static string? RegisterAddArc(IDwgFile file, DwgVersion target,
        DwgObjectReader.WalkResult walk, AddArcOp a, Dictionary<ulong, ShapeExpect> expected,
        out ulong newHandle)
    {
        newHandle = 0;
        if (a.Radius <= 0 || !double.IsFinite(a.Radius))
            return "射程外：addArc 的半径须为正有限值。";
        if (!double.IsFinite(a.StartDeg) || !double.IsFinite(a.EndDeg))
            return "射程外：addArc 的起止角须为有限度数。";
        if (target == DwgVersion.AC1015 && file.Version != DwgVersion.AC1015)
            return "射程外：AC1015 目标的合成帧只在「源同为 AC1015」的链首支上实证过（异档源未验）。";
        if (a.Layer is not null)
            return "射程外：按名指定图层本轮未实装（新帧现借图内既有层，见 PickStyleAndLayer）。";
        double s = a.StartDeg * Math.PI / 180.0, e = a.EndDeg * Math.PI / 180.0;
        newHandle = SyntheticDrawingBuilder.AppendArc(walk, a.Cx, a.Cy, 0, a.Radius, s, e, 0, target);
        if (newHandle == 0)
            return "射程外：R2000 宿主块头链首那枚引用装不下新句柄（同宽改写落空，不交出一枚无人认领的帧）。";
        expected[newHandle] = new ShapeExpect(DwgEntityType.Arc, a.Cx, a.Cy, a.Radius);
        return null;
    }


    /// <summary>
    /// 平移一枚既有实体：只改几何（Line 两端点 / Circle 圆心 / Arc 圆心），
    /// 图层、颜色、厚度、起止角等其它字段原样保留（写侧只替换几何段）。
    /// </summary>
    private static string? RegisterMoveEntity(DwgObjectReader.WalkResult walk, MoveEntityOp mv,
        Dictionary<ulong, ShapeExpect> expected)
    {
        if (!double.IsFinite(mv.Dx) || !double.IsFinite(mv.Dy))
            return "射程外：moveEntity 的位移须为有限值。";
        if (mv.Dx == 0 && mv.Dy == 0)
            return "射程外：位移为零，几何不变，不落盘。";
        var e = walk.Entities.Find(x => x.Handle == mv.Handle && !x.IsErased);
        if (e is null) return $"射程外：h={mv.Handle:X} 不是本图里的存活实体。";
        if (walk.Records.Find(r => r.Handle == mv.Handle) is null)
            return $"射程外：h={mv.Handle:X} 在对象流里没有对应记录（写侧无重编码面）。";
        if (Math.Abs(e.ExtrusionZ - 1.0) > 1e-9)
            return "射程外：该枚的拉伸方向 Z 非 1（OCS 非默认），几何重编码只按世界系口径写，会改朝向。";
        switch (e.Kind)
        {
            case DwgEntityType.Line:
            {
                var ln = new SyntheticLine
                {
                    StartX = e.Start.X + mv.Dx, StartY = e.Start.Y + mv.Dy, StartZ = e.StartZ,
                    EndX = e.End.X + mv.Dx, EndY = e.End.Y + mv.Dy, EndZ = e.EndZ,
                };
                WriteSideEdits.MarkGeometryEdited(mv.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.Line, ln, null, null));
                expected[mv.Handle] = new ShapeExpect(DwgEntityType.Line,
                    ln.StartX, ln.StartY, ln.EndX);
                return null;
            }
            case DwgEntityType.Circle:
            {
                var ci = new SyntheticCircle
                {
                    CenterX = e.Center.X + mv.Dx, CenterY = e.Center.Y + mv.Dy,
                    CenterZ = e.Elevation, Radius = e.Radius, Thickness = e.Thickness,
                };
                WriteSideEdits.MarkGeometryEdited(mv.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.Circle, null, ci, null));
                expected[mv.Handle] = new ShapeExpect(DwgEntityType.Circle,
                    ci.CenterX, ci.CenterY, ci.Radius);
                return null;
            }
            case DwgEntityType.Arc:
            {
                var ar = new SyntheticArc
                {
                    CenterX = e.Center.X + mv.Dx, CenterY = e.Center.Y + mv.Dy,
                    CenterZ = e.Elevation, Radius = e.Radius, Thickness = e.Thickness,
                    StartAngle = e.StartAngle, EndAngle = e.EndAngle,
                };
                WriteSideEdits.MarkGeometryEdited(mv.Handle,
                    new WriteSideEdits.GeometryEdit(SynthEntityKind.Arc, null, null, ar));
                expected[mv.Handle] = new ShapeExpect(DwgEntityType.Arc,
                    ar.CenterX, ar.CenterY, ar.Radius);
                return null;
            }
            default:
                return $"射程外：moveEntity 本轮只实证 Line/Circle/Arc（该枚是 {e.Kind}）。";
        }
    }

    /// <summary>
    /// 改既有 Circle / Arc 的半径：圆心、厚度、起止角原样，只换半径。
    /// </summary>
    private static string? RegisterSetRadius(DwgObjectReader.WalkResult walk, SetRadiusOp op,
        Dictionary<ulong, ShapeExpect> expected)
    {
        if (!double.IsFinite(op.Radius) || op.Radius <= 0)
            return "射程外：setRadius 的半径须为正有限值。";
        var e = walk.Entities.Find(x => x.Handle == op.Handle && !x.IsErased);
        if (e is null) return $"射程外：h={op.Handle:X} 不是本图里的存活实体。";
        if (walk.Records.Find(r => r.Handle == op.Handle) is null)
            return $"射程外：h={op.Handle:X} 在对象流里没有对应记录（写侧无重编码面）。";
        if (Math.Abs(e.ExtrusionZ - 1.0) > 1e-9)
            return "射程外：该枚的拉伸方向 Z 非 1（OCS 非默认），几何重编码只按世界系口径写，会改朝向。";
        if (Math.Abs(e.Radius - op.Radius) <= 1e-12)
            return "射程外：新半径与原半径相同，几何不变，不落盘。";
        switch (e.Kind)
        {
            case DwgEntityType.Circle:
                WriteSideEdits.MarkGeometryEdited(op.Handle, new WriteSideEdits.GeometryEdit(
                    SynthEntityKind.Circle, null, new SyntheticCircle
                    {
                        CenterX = e.Center.X, CenterY = e.Center.Y, CenterZ = e.Elevation,
                        Radius = op.Radius, Thickness = e.Thickness,
                    }, null));
                expected[op.Handle] = new ShapeExpect(DwgEntityType.Circle,
                    e.Center.X, e.Center.Y, op.Radius);
                return null;
            case DwgEntityType.Arc:
                WriteSideEdits.MarkGeometryEdited(op.Handle, new WriteSideEdits.GeometryEdit(
                    SynthEntityKind.Arc, null, null, new SyntheticArc
                    {
                        CenterX = e.Center.X, CenterY = e.Center.Y, CenterZ = e.Elevation,
                        Radius = op.Radius, Thickness = e.Thickness,
                        StartAngle = e.StartAngle, EndAngle = e.EndAngle,
                    }));
                expected[op.Handle] = new ShapeExpect(DwgEntityType.Arc,
                    e.Center.X, e.Center.Y, op.Radius);
                return null;
            default:
                return $"射程外：setRadius 只接 Circle/Arc（该枚是 {e.Kind}）。";
        }
    }

    /// <summary>
    /// 改既有 Line 的某一端：另一端与图层等字段原样；Z 未给则沿用该端原 Z。
    /// 改后两端重合即退化成一个点，直接拒。
    /// </summary>
    private static string? RegisterSetEndpoint(DwgObjectReader.WalkResult walk, SetEndpointOp op,
        Dictionary<ulong, ShapeExpect> expected)
    {
        if (!double.IsFinite(op.X) || !double.IsFinite(op.Y))
            return "射程外：setEndpoint 的坐标须为有限值。";
        if (op.Z is { } zc && !double.IsFinite(zc))
            return "射程外：setEndpoint 的 Z 须为有限值。";
        var e = walk.Entities.Find(x => x.Handle == op.Handle && !x.IsErased);
        if (e is null) return $"射程外：h={op.Handle:X} 不是本图里的存活实体。";
        if (walk.Records.Find(r => r.Handle == op.Handle) is null)
            return $"射程外：h={op.Handle:X} 在对象流里没有对应记录（写侧无重编码面）。";
        if (e.Kind != DwgEntityType.Line)
            return $"射程外：setEndpoint 只接 Line（该枚是 {e.Kind}）。";
        if (Math.Abs(e.ExtrusionZ - 1.0) > 1e-9)
            return "射程外：该枚的拉伸方向 Z 非 1（OCS 非默认），几何重编码只按世界系口径写，会改朝向。";
        var ln = new SyntheticLine
        {
            StartX = e.Start.X, StartY = e.Start.Y, StartZ = e.StartZ,
            EndX = e.End.X, EndY = e.End.Y, EndZ = e.EndZ,
        };
        if (op.IsStart)
        {
            ln.StartX = op.X; ln.StartY = op.Y;
            if (op.Z is { } zs) ln.StartZ = zs;
        }
        else
        {
            ln.EndX = op.X; ln.EndY = op.Y;
            if (op.Z is { } ze) ln.EndZ = ze;
        }
        if (Math.Abs(ln.EndX - ln.StartX) <= 1e-12 && Math.Abs(ln.EndY - ln.StartY) <= 1e-12)
            return "射程外：改后两端重合，退化成一个点，不落盘。";
        WriteSideEdits.MarkGeometryEdited(op.Handle,
            new WriteSideEdits.GeometryEdit(SynthEntityKind.Line, ln, null, null));
        expected[op.Handle] = new ShapeExpect(DwgEntityType.Line,
            ln.StartX, ln.StartY, ln.EndX, ln.EndY);
        return null;
    }

    private static string? Verify(DwgObjectReader.WalkResult rw, OpOutcome o,
        IReadOnlyDictionary<ulong, string> expected,
        IReadOnlyDictionary<ulong, string> expectedTag,
        IReadOnlyDictionary<ulong, (double X, double Y, double H)> expectedGeom,
        IReadOnlyDictionary<ulong, PolyExpect> expectedPoly,
        IReadOnlyDictionary<ulong, ShapeExpect> expectedShape,
        HashSet<ulong> unclaimed)
    {
        if (o.Status != OpStatus.Applied) return o.Reason;
        if (o.OpName == "delete")
            return rw.Entities.Any(e => e.Handle == o.Handle)
                ? $"自证不合：产物回读里 h={o.Handle:X} 仍在场（删除未落盘）。"
                : null;
        if (o.OpName is not ("setText" or "setAttrib" or "addMText" or "addPolyline"
            or "moveEntity" or "setRadius" or "setEndpoint" or "movePolylineVertex"))
            return null;

        var e = rw.Entities.Find(x => x.Handle == o.Handle);
        if (e is null) return $"自证不合：产物回读里 h={o.Handle:X} 不见了。";
        var why = new List<string>();
        if (expected.TryGetValue(o.Handle, out var want) && e.TextValue != want)
            why.Add($"正文与登记值不等（登记 {Cut(want)} / 产物 {Cut(e.TextValue)}）");
        if (expectedTag.TryGetValue(o.Handle, out var wtag) && e.Tag != wtag)
            why.Add($"标记与登记值不等（登记 {Cut(wtag)} / 产物 {Cut(e.Tag)}）");
        if (expectedGeom.TryGetValue(o.Handle, out var g)
            && (Math.Abs(e.Start.X - g.X) > 1e-6 || Math.Abs(e.Start.Y - g.Y) > 1e-6
                || Math.Abs(e.Height - g.H) > 1e-6))
            why.Add($"插点/字高不是给定值（给定 ({g.X},{g.Y}) h={g.H} / 产物 ({e.Start.X},{e.Start.Y}) h={e.Height}）");
        if (expectedPoly.TryGetValue(o.Handle, out var poly))
        {
            if (e.Kind != DwgEntityType.LwPolyline)
                why.Add($"产物实体不是 LwPolyline（是 {e.Kind}）");
            else
            {
                if (e.Points.Count != poly.Count)
                    why.Add($"顶点数不等（给定 {poly.Count} / 产物 {e.Points.Count}）");
                else if (e.Points.Count > 0
                         && (Math.Abs(e.Points[0].X - poly.X0) > 1e-6
                             || Math.Abs(e.Points[0].Y - poly.Y0) > 1e-6))
                    why.Add($"首点不是给定值（给定 ({poly.X0},{poly.Y0}) / 产物 ({e.Points[0].X},{e.Points[0].Y})）");
                if (e.Closed != poly.Closed)
                    why.Add($"闭合标志不等（给定 {poly.Closed} / 产物 {e.Closed}）");
                if (poly.Bulges is { Length: > 0 } wantBulges)
                {
                    if (e.Bulges.Count != wantBulges.Length)
                        why.Add($"凸度流长度不等（给定 {wantBulges.Length} / 产物 {e.Bulges.Count}）");
                    else
                    {
                        for (int bi = 0; bi < wantBulges.Length; bi++)
                        {
                            if (Math.Abs(e.Bulges[bi] - wantBulges[bi]) <= 1e-9) continue;
                            why.Add($"第 {bi} 号凸度不是原值（给定 {wantBulges[bi]} / 产物 {e.Bulges[bi]}）");
                            break;
                        }
                    }
                }
                if (poly.Index >= 0)
                {
                    if (poly.Index >= e.Points.Count)
                        why.Add($"第 {poly.Index} 号顶点不存在（产物仅 {e.Points.Count} 个顶点）");
                    else if (Math.Abs(e.Points[poly.Index].X - poly.VX) > 1e-6
                             || Math.Abs(e.Points[poly.Index].Y - poly.VY) > 1e-6)
                        why.Add($"第 {poly.Index} 号顶点不是给定值（给定 ({poly.VX},{poly.VY}) / " +
                                $"产物 ({e.Points[poly.Index].X},{e.Points[poly.Index].Y})）");
                }
            }
        }
        if (expectedShape.TryGetValue(o.Handle, out var sh))
        {
            if (e.Kind != sh.Kind)
                why.Add($"产物实体族不是 {sh.Kind}（是 {e.Kind}）");
            else
            {
                GetPrimaries(e, out double pa, out double pb, out double pc);
                if (Math.Abs(pa - sh.A) > 1e-6 || Math.Abs(pb - sh.B) > 1e-6
                    || Math.Abs(pc - sh.C) > 1e-6)
                    why.Add($"主参数不是给定值（给定 ({sh.A},{sh.B},{sh.C}) / 产物 ({pa},{pb},{pc})）");
                // D 只在给定时启用：直线补验终点 Y（主参数只覆盖起点X/Y与终点X）。
                if (sh.Kind == DwgEntityType.Line && !double.IsNaN(sh.D)
                    && Math.Abs(e.End.Y - sh.D) > 1e-6)
                    why.Add($"终点 Y 不是给定值（给定 {sh.D} / 产物 {e.End.Y}）");
            }
        }
        if (why.Count == 0) return null;
        if (unclaimed.Contains(o.Handle))
            why.Add("写侧未领用该枚 ⇒ 这一档的值级改写闸未放行（闸与实证见 DwgObjectStreamWriter.AttrEdit 文件头）");
        return $"自证不合：产物回读 h={o.Handle:X} " + string.Join("；", why) + "。";
    }

    private static void GetPrimaries(DwgEntity e, out double a, out double b, out double c)
    {
        if (e.Kind == DwgEntityType.Line)
        {
            a = e.Start.X; b = e.Start.Y; c = e.End.X;
            return;
        }
        a = e.Center.X; b = e.Center.Y; c = e.Radius;
    }

    private static string Cut(string s) => s.Length <= 24 ? s : "…" + s[(^12)..];

    private static string FingerprintUntouched(DwgObjectReader.WalkResult walk,
        HashSet<ulong> touched)
    {
        var sb = new StringBuilder();
        foreach (var e in walk.Entities.Where(e => !e.IsErased && !touched.Contains(e.Handle))
                     .OrderBy(e => e.Handle))
            sb.Append(e.Handle.ToString("X")).Append(':').Append((int)e.Kind).Append(':')
              .Append(e.LayerHandle.ToString("X")).Append(':').Append(e.ColorIndex).Append(':')
              .Append(e.TextValue).Append(';');
        return Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(sb.ToString())));
    }

    private static EditReport Report(IDwgFile file, string outPath, long productBytes, bool written,
        int entitiesBefore, int objectsBefore, int entitiesAfter, int objectsAfter, int walkErrors,
        IReadOnlyList<OpOutcome> outcomes, string fpBefore, string fpAfter,
        ReferenceCoverage coverage)
        => new(file.VersionName, file.FileSize, outPath, productBytes, written,
            new EditCounts(entitiesBefore, entitiesAfter, objectsBefore, objectsAfter, walkErrors),
            fpBefore, fpAfter, coverage, outcomes);
}
