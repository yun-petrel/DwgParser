// AI生成
using System.Globalization;

namespace DwgParser.WinForms;

/// <summary>
/// 取点阶段的命令行数值输入。AutoCAD 里 ROTATE 直接敲 45、SCALE 敲 0.5、MOVE 敲 @100,50
/// 都是常态操作，全靠鼠标取点会让精确尺寸的复制/旋转变成「摆姿势」。
/// 只接管「基点已定、等第二点」这一窗口：没有基点时数值没有参照物，
/// 交给普通命令分派处理（否则输入 "3" 会被静默吞掉，反而更难排查）。
/// </summary>
internal sealed partial class MainForm
{
    /// <summary>把命令行文本当作当前取点模式的数值参数。返回 true 表示已被消费。</summary>
    private bool TryNumericInput(string text)
    {
        string s = text.Trim();
        if (s.Length == 0) return false;

        // MOVE / COPY 的相对位移：@dx,dy（@ 可省），两侧各允许一个负号与小数
        if (s.Contains(',') && _canvas.MoveActive && _canvas.MoveHasBase)
        {
            string body = s[0] == '@' ? s[1..] : s;
            int comma = body.IndexOf(',');
            if (comma > 0
                && TryParseNumber(body[..comma], out double dx)
                && TryParseNumber(body[(comma + 1)..], out double dy))
            {
                return _canvas.FinishMoveWithOffset(dx, dy);
            }
        }

        // 标量：ROTATE 视为角度（度），SCALE 视为比例因子
        if (!TryParseNumber(s, out double value)) return false;

        if (_canvas.RotateActive && _canvas.RotateHasBase)
            return _canvas.FinishRotateWithDegrees(value);

        if (_canvas.ScaleActive && _canvas.ScaleHasBase)
            return _canvas.FinishScaleWithFactor(value);

        return false;
    }

    /// <summary>
    /// 数值解析固定用 InvariantCulture：命令输入是「机器格式」，
    /// 不跟着系统区域走——否则中文/德语环境下小数点会被当成千位分隔符。
    /// </summary>
    private static bool TryParseNumber(string text, out double value)
    {
        string trimmed = text.Trim();
        return double.TryParse(trimmed, NumberStyles.Float, CultureInfo.InvariantCulture, out value)
               && double.IsFinite(value);
    }
}