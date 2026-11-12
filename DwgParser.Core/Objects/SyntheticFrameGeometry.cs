// AI生成
namespace DwgParser.Core.Objects;

public enum SynthEntityKind
{
    None = 0,
    MText = 1,
    LwPolyline = 2,
    Line = 3,
    Circle = 4,
    Arc = 5,
}

public sealed class SyntheticMText
{
    public double InsX, InsY, InsZ;
    public double ExtrusionX, ExtrusionY, ExtrusionZ;
    public double XAxisX, XAxisY, XAxisZ;
    public double RectWidth;
    public double TextHeight;
    public short Attachment;
    public short FlowDir;
    public double ExtentsHeight;
    public double ExtentsWidth;
    public string Text = "";
    public System.Text.Encoding? LegacyEncoding;
    public short LineSpaceStyle = 1;
    public double LineSpaceFactor = 1.0;
    public bool LineSpaceUnknownBit;
    public long BgFillFlag;
}

public sealed class SyntheticPolyline
{
    public bool Closed = true;
    public bool PlineGen;
    public double[] X = Array.Empty<double>();
    public double[] Y = Array.Empty<double>();
    public bool HasElevation;
    public double Elevation;

    /// <summary>逐顶点凸度；null 表示本枚无凸度流（flag bit16 不置）。</summary>
    public double[]? Bulges;

    /// <summary>逐顶点起/止宽；null 表示本枚无顶点宽度流（flag bit32 不置）。</summary>
    public double[]? StartWidths;
    public double[]? EndWidths;

    public bool HasConstantWidth;
    public double ConstantWidth;

    public bool HasThickness;
    public double Thickness;

    public bool HasExtrusion;
    public double ExtrusionX, ExtrusionY, ExtrusionZ = 1;
}

/// <summary>直线：两端点三维坐标。写侧统一「Z 非零」旗标关闭不了就全写（zIsZero=false）。</summary>
public sealed class SyntheticLine
{
    public double StartX, StartY, StartZ;
    public double EndX, EndY, EndZ;
}

/// <summary>圆：圆心三维 + 半径 + 厚度 + 拉伸方向（口径见 CircleEntity.ReadGeometry）。</summary>
public sealed class SyntheticCircle
{
    public double CenterX, CenterY, CenterZ;
    public double Radius;
    public double Thickness;
    public double ExtrusionX, ExtrusionY = 0, ExtrusionZ = 1;
}

/// <summary>圆弧：圆口径 + 起止角（弧度）。</summary>
public sealed class SyntheticArc
{
    public double CenterX, CenterY, CenterZ;
    public double Radius;
    public double Thickness;
    public double ExtrusionX, ExtrusionY = 0, ExtrusionZ = 1;
    public double StartAngle, EndAngle;
}

public sealed class SyntheticFrame
{
    public SynthEntityKind Kind = SynthEntityKind.None;
    public SyntheticMText? MText;
    public SyntheticPolyline? Polyline;
    public SyntheticLine? Line;
    public SyntheticCircle? Circle;
    public SyntheticArc? Arc;
}