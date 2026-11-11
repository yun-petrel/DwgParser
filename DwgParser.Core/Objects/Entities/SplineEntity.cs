// AI生成
using DwgParser.Core.IO;
using DwgParser.Core.Render;

namespace DwgParser.Core.Objects;

public abstract class SplineEntity : DwgEntity, ISpline
{

    public long Scenario { get; protected set; }

    public long Degree { get; protected set; }

    public long Flags1 { get; protected set; }

    public long KnotParam { get; protected set; }

    public bool Rational { get; protected set; }

    public new bool Closed { get; protected set; }

    public bool Periodic { get; protected set; }

    public double KnotTol { get; protected set; }

    public double CtrlTol { get; protected set; }

    public List<double> Knots { get; private set; } = new();

    public List<double> Weights { get; private set; } = new();

    public int KnotCount => Knots.Count;

    public double FitTol { get; protected set; }

    public (double X, double Y, double Z) BeginTangent { get; protected set; }

    public (double X, double Y, double Z) EndTangent { get; protected set; }

    public List<(double X, double Y, double Z)> FitPoints { get; private set; } = new();

    /// <summary>
    /// 把另一条样条的节点/权重/拟合点换成独立副本（Clone 用）。
    /// 这三个集合对外只读，浅拷贝后两条样条会共享同一个 List，改一条另一条跟着变；
    /// 控制点走 DwgEntity.Clone 里的 PolylineGeometry 深拷贝，此处不再动。
    /// </summary>
    internal void CopySplineListsFrom(SplineEntity src)
    {
        Knots = new List<double>(src.Knots);
        Weights = new List<double>(src.Weights);
        FitPoints = new List<(double X, double Y, double Z)>(src.FitPoints);
    }

    public bool IsNurbsBranch { get; protected set; }

    public abstract void ReadGeometry(BitReader br);

    protected void ReadNurbsBranch(BitReader br)
    {
        Rational = br.ReadB();
        Closed = br.ReadB();
        base.Closed = Closed;
        Periodic = br.ReadB();
        KnotTol = br.ReadBD();
        CtrlTol = br.ReadBD();
        long numKnots = br.ReadBL();
        long numCtrl = br.ReadBL();
        bool weighted = br.ReadB();
        if (numKnots is < 0 or > 100000 || numCtrl is < 0 or > 100000)
            throw new System.IO.EndOfStreamException();
        Knots.EnsureCapacity((int)numKnots);
        Weights.EnsureCapacity(weighted ? (int)numCtrl : 0);
        for (int i = 0; i < numKnots; i++) Knots.Add(br.ReadBD());
        for (int i = 0; i < numCtrl; i++)
        {
            var p = br.Read3BD();
            Points.Add(new Vec2(p.X, p.Y));
            if (weighted) Weights.Add(br.ReadBD());
        }
    }

    protected void ReadBezierBranch(BitReader br)
    {
        FitTol = br.ReadBD();
        BeginTangent = br.Read3BD();
        EndTangent = br.Read3BD();
        long numFit = br.ReadBL();
        if (numFit is < 0 or > 100000) throw new System.IO.EndOfStreamException();
        FitPoints.EnsureCapacity((int)numFit);
        for (int i = 0; i < numFit; i++)
        {
            var p = br.Read3BD();
            FitPoints.Add(p);
            Points.Add(new Vec2(p.X, p.Y));
        }
    }

    protected void Finish()
    {
        if (Points.Count > 0)
            Start = Points[0];
        Kind = DwgEntityType.Spline;
    }
}
