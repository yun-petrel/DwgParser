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

/// <summary>
/// 平移一枚既有实体（只动几何，不动图层/颜色/厚度等其它字段）：本轮实证 Line / Circle / Arc 三族。
/// 写侧走「几何段整段重编码」，own handle / EED / 公共实体数据仍按原字节搬运，故帧内其它位不受影响。
/// </summary>
public sealed record MoveEntityOp(ulong Handle, double Dx, double Dy) : EditOp(Handle);

/// <summary>
/// 改一枚既有 Circle / Arc 的半径（圆心、厚度、起止角一律不动）。
/// 写侧走几何段整段重编码，与 <see cref="MoveEntityOp"/> 同一条通路。
/// </summary>
public sealed record SetRadiusOp(ulong Handle, double Radius) : EditOp(Handle);

/// <summary>
/// 改一枚既有 Line 的某一端（IsStart 为 true 改起点，否则改终点）。
/// 只动该端三个坐标，另一端原样；Z 为 null 表示沿用该端原有的 Z。
/// </summary>
public sealed record SetEndpointOp(ulong Handle, bool IsStart, double X, double Y,
    double? Z) : EditOp(Handle);

/// <summary>
/// 改一枚既有 LWPOLYLINE 的第 Index 个顶点坐标（序号从 0 起，与读侧 Points 顺序一致）。
/// 凸度、顶点起止宽、常数宽、厚度、拉伸、高程、闭合与多段线生成标志一律原样带走——
/// 只换顶点表里的一个数对，其余字段不动。写侧与 <see cref="MoveEntityOp"/> 同一条几何段整段重编码通路。
/// </summary>
public sealed record MovePolylineVertexOp(ulong Handle, int Index, double X, double Y) : EditOp(Handle);

/// <summary>
/// 删掉既有 LWPOLYLINE 的第 Index 个顶点（序号从 0 起）：顶点表删一格，凸度与顶点起止宽
/// 同步删同一格，其余字段原样。删除后顶点不足两枚（多段线不成立）直接拒。
/// </summary>
public sealed record RemovePolylineVertexOp(ulong Handle, int Index) : EditOp(Handle);

/// <summary>
/// 绕基点 (BaseX, BaseY) 按 AngleDeg（**度**，逆时针为正）旋转一枚既有实体。
/// 本轮实证 Line / Circle / Arc / LwPolyline：直线两端点、圆心、多段线顶点表全体旋转；
/// 圆弧的起止方位角各加 θ（归一化到 [0,2π)）；半径、凸度、顶点宽度、厚度等长度量一律不动。
/// 写侧与 <see cref="MoveEntityOp"/> 同一条几何段整段重编码通路。
/// </summary>
public sealed record RotateEntityOp(ulong Handle, double BaseX, double BaseY,
    double AngleDeg) : EditOp(Handle);

/// <summary>
/// 以 (BaseX, BaseY) 为基点按等比比例 K（须 > 0）缩放一枚既有实体。
/// 本轮实证 Line / Circle / Arc / LwPolyline：位置量（端点、圆心、顶点）乘 K，
/// 长度量（半径、常数宽、顶点起止宽）乘 K；**角度量一律不动**（起止方位角、凸度都是无量纲的
/// 形状参数，等比缩放后原样）；Z 向的高程/厚度本轮也不动（只做世界系 XY 面内等比）。
/// K ≤ 0 直接拒：负比例等价于镜像，属另一套手性语义。
/// </summary>
public sealed record ScaleEntityOp(ulong Handle, double BaseX, double BaseY, double K)
    : EditOp(Handle);

/// <summary>
/// 关于「过基点 (BaseX, BaseY)、方位角 AxisAngleDeg（**度**）」的直线做镜像。
/// 本轮实证 Line / Circle / Arc / LwPolyline：位置量（端点、圆心、顶点）按反射矩阵搬到轴对侧，
/// 长度量（半径、常数宽、顶点起止宽）一律不动。
/// 与旋转/缩放的差别正在「手性」：镜像会翻转走向，故圆弧的起止方位角须**互换**（新的逆时针弧
/// 对应原弧的反向）、多段线每段凸度须**取反**（弧段甩向另一侧）。旋转与等比缩放都不动这两项。
/// </summary>
public sealed record MirrorEntityOp(ulong Handle, double BaseX, double BaseY,
    double AxisAngleDeg) : EditOp(Handle);

/// <summary>
/// 把一枚既有实体按 (Dx, Dy) 平移复制一份（源实体**不动**，另起一枚新帧，新句柄由写侧分配）。
/// 本轮实证 Line / Circle / Arc / LwPolyline：几何量按位移搬动，除位置外的量一律照抄源实体
/// （半径、起止角、凸度、顶点起止宽、常数宽、厚度、高程、拉伸方向、闭合标志）。
/// 层与颜色也照抄源实体（与 addLine 的「借图内既有层」口径不同：复制应继承原件样式）。
/// 位移为零直接拒（新实体与原件完全重合，图纸语义无增益）。
/// </summary>
public sealed record CopyEntityOp(ulong Handle, double Dx, double Dy) : EditOp(Handle);

/// <summary>
/// 矩形阵列复制：源占第 0 行第 0 列，按 Rows×Cols 铺满，第 (r,c) 格的副本 = 源平移 (c*Dx, r*Dy)。
/// 副本数 Rows*Cols-1，上限 4000（与前端 ARRAY 的 MaxArrayCopies 同口径）。
/// 源实体不动，副本继承几何与层色（同 <see cref="CopyEntityOp"/> 口径）。
/// </summary>
public sealed record ArrayRectEntityOp(ulong Handle, int Rows, int Cols, double Dx, double Dy)
    : EditOp(Handle);

/// <summary>
/// 环形阵列复制：绕基点 (Bx, By) 分布 Count 项（源为第 0 项），第 i 项 = 源绕基点旋转 step*i。
/// step 与前端 ARRAYPOLAR 同口径：填充角 ≥ 359.9999° 时 360/Count（转满一圈、首尾不重叠），
/// 否则 填充角/(Count-1)（首末两项落在起止边上）。
/// 副本**随角旋转**（对应前端「旋转副本」勾选态）；前端「只挪位置」分支要算包围盒中心，
/// 写回侧不引渲染层依赖（G6 单向），故本轮不实装、也不假装支持。
/// </summary>
public sealed record ArrayPolarEntityOp(ulong Handle, double Bx, double By, int Count,
    double FillAngleDeg) : EditOp(Handle);

/// <summary>
/// 偏移复制（AutoCAD OFFSET 的「通过点」形态）：源保留不动，新枚过给定点 (Tx,Ty)、与原对象等距平行。
/// 侧与距离都由同一个点给出，与前端口径逐条一致：
/// 直线取 (T-起点)×方向/长度 作有符号距离；圆/弧取「点到圆心距离」作新半径（同心偏移不改扫角）。
/// 多段线的段表求交斜接（线×圆、圆×圆）写回侧未实装，遇到即拒。
/// </summary>
public sealed record OffsetEntityOp(ulong Handle, double Tx, double Ty) : EditOp(Handle);

/// <summary>新增一条直线：两端点三维坐标。</summary>
public sealed record AddLineOp(double Sx, double Sy, double Sz, double Ex, double Ey, double Ez,
    string? Layer) : EditOp((ulong?)null);

/// <summary>新增一个圆：圆心 + 半径。</summary>
public sealed record AddCircleOp(double Cx, double Cy, double Radius,
    string? Layer) : EditOp((ulong?)null);

/// <summary>新增一段圆弧：圆心 + 半径 + 起止角（**度**；入口按度收，落盘转弧度）。</summary>
public sealed record AddArcOp(double Cx, double Cy, double Radius, double StartDeg, double EndDeg,
    string? Layer) : EditOp((ulong?)null);

/// <summary>
/// 改一枚既有 MTEXT 的插入点（世界系 X/Y；Z 沿用原值，不另开口子）。
/// 与四族几何替换的区别：MTEXT 的 body 是「几何前缀 + 尾段 + 字符串流」三段，
/// 前缀里那三枚 BD 才是插入点，尾段与正文各有其位——所以走整段 body 重编码的另一支，
/// 只换前缀插入点、正文与尾段由写侧原路搬运/重写（见 DwgObjectStreamWriter.MText）。
/// 只动插入点：字高、附着点、行距、背景填充、旋转方向一律原样。
/// </summary>
public sealed record SetMTextInsertOp(ulong Handle, double X, double Y) : EditOp(Handle);