#include "args.hpp"

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include "dwg/api/write_export.hpp"
#include "dwg/api/version.hpp"
#include "text_encoding.hpp"

namespace dwg_cli {
namespace {

bool IsFlagToken(std::string_view s) { return s.size() >= 2 && s[0] == '-' && s[1] == '-'; }

bool Reject(const std::string& why, int& rc) {
    std::cerr << "BAD_ARG " << why << '\n';
    rc = kExitUsage;
    return false;
}

bool IsConvertVersionToken(const std::string& raw) {
    dwg::api::DwgVersion parsed{};
    return dwg::api::TryParseVersion(raw, parsed);
}

constexpr std::size_t kPngFilterMaxBytes = 1024 * 1024;

std::string TrimPngToken(std::string_view s) {
    const auto b = s.find_first_not_of(" \t\r");
    if (b == std::string_view::npos) return {};
    const auto e = s.find_last_not_of(" \t\r");
    return std::string(s.substr(b, e - b + 1));
}

bool IsPngHexDigits(std::string_view s) {
    if (s.empty()) return false;
    for (const char c : s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return false;
    return true;
}

int PngHexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return c - 'A' + 10;
}

}

bool ParsePngViewBox(const std::string& text, double out[4], std::string& err) {
    err.clear();

    std::vector<std::string> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t comma = text.find(',', start);
        parts.push_back(text.substr(start, comma == std::string::npos ? std::string::npos
                                                                      : comma - start));
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    if (parts.size() != 4) {
        err = "need-4-numbers(minx,miny,maxx,maxy) got=" + std::to_string(parts.size());
        return false;
    }
    for (int i = 0; i < 4; ++i) {
        const std::string tok = TrimPngToken(parts[static_cast<std::size_t>(i)]);
        if (tok.empty()) {
            err = "empty-number at index " + std::to_string(i);
            return false;
        }

        if (tok.find_first_of("xX") != std::string::npos) {
            err = "not-a-number: " + tok;
            return false;
        }
        errno = 0;
        char* end = nullptr;
        const double v = std::strtod(tok.c_str(), &end);
        if (end != tok.c_str() + tok.size()) {
            err = "not-a-number: " + tok;
            return false;
        }
        if (!std::isfinite(v)) {
            err = "not-finite: " + tok;
            return false;
        }
        out[i] = v;
    }
    if (!(out[2] > out[0]) || !(out[3] > out[1])) {
        err = "need maxx>minx and maxy>miny";
        return false;
    }
    return true;
}

bool ParsePngHexHandle(const std::string& text, std::uint64_t& out, std::string& err) {
    err.clear();
    std::string s = TrimPngToken(text);
    if (s.size() >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s.erase(0, 2);
    if (s.empty() || s.size() > 16 || !IsPngHexDigits(s)) {
        err = "bad-handle(need 1..16 hex digits, optional 0x prefix): " + text;
        return false;
    }
    std::uint64_t v = 0;
    for (const char c : s) v = (v << 4) | static_cast<std::uint64_t>(PngHexNibble(c));
    out = v;
    return true;
}

bool ParsePngFilterFile(const std::string& path, std::vector<std::string>& hidden_layers,
                        std::vector<std::uint64_t>& hidden_handles, std::string& err) {
    err.clear();

    std::ifstream in(dwg_cli::Utf8ToWide(path), std::ios::binary);
    if (!in) {
        err = "unreadable: " + path;
        return false;
    }
    std::string content;
    char buf[8192];
    while (in) {
        in.read(buf, static_cast<std::streamsize>(sizeof(buf)));
        const std::streamsize got = in.gcount();
        if (got > 0) content.append(buf, static_cast<std::size_t>(got));
        if (content.size() > kPngFilterMaxBytes) {
            err = "too-large(limit 1048576 bytes): " + path;
            return false;
        }
        if (got < static_cast<std::streamsize>(sizeof(buf))) break;
    }

    std::size_t pos = 0;
    std::size_t line_no = 0;
    bool first_line = true;
    while (pos <= content.size()) {
        const std::size_t nl = content.find('\n', pos);
        std::string line = nl == std::string::npos ? content.substr(pos)
                                                   : content.substr(pos, nl - pos);
        pos = nl == std::string::npos ? content.size() + 1 : nl + 1;
        ++line_no;

        if (first_line && line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB &&
            static_cast<unsigned char>(line[2]) == 0xBF)
            line.erase(0, 3);
        first_line = false;
        if (!line.empty() && line.back() == '\r') line.pop_back();

        const std::size_t b = line.find_first_not_of(" \t");
        if (b == std::string::npos) continue;
        if (line[b] == '#') continue;
        const std::string body = line.substr(b);
        const std::string where = "line=" + std::to_string(line_no) + " ";

        if (body.size() >= 2 && body[0] == 'L' && body[1] == ' ') {
            std::string name = body.substr(2);
            const auto e = name.find_last_not_of(" \t");
            if (e == std::string::npos) {
                err = where + "missing-layer-name(after 'L ')";
                return false;
            }
            name.erase(e + 1);
            hidden_layers.push_back(std::move(name));
            continue;
        }

        if (body.size() >= 2 && body[0] == 'H' && body[1] == ' ') {
            std::uint64_t handle = 0;
            std::string herr;
            if (!ParsePngHexHandle(body.substr(2), handle, herr)) {
                err = where + herr;
                return false;
            }
            hidden_handles.push_back(handle);
            continue;
        }
        err = where + "unknown-prefix(only 'L <layer>' / 'H <hex>'): " + body;
        return false;
    }
    return true;
}

bool ParsePngPointMode(const std::string& text, int& out, std::string& err) {
    err.clear();
    const std::string tok = TrimPngToken(text);
    if (tok == "auto") {
        out = -1;
        return true;
    }

    std::size_t i = 0;
    bool neg = false;
    if (i < tok.size() && (tok[i] == '+' || tok[i] == '-')) {
        neg = tok[i] == '-';
        ++i;
    }
    if (i >= tok.size()) {
        err = "bad-point-mode(only 'auto' or integer 0..100): " + text;
        return false;
    }
    long long v = 0;
    for (; i < tok.size(); ++i) {
        const char c = tok[i];
        if (c < '0' || c > '9') {
            err = "bad-point-mode(only 'auto' or integer 0..100): " + text;
            return false;
        }
        if (v > 100000000000LL) {
            err = "bad-point-mode(only 'auto' or integer 0..100): " + text;
            return false;
        }
        v = v * 10 + (c - '0');
    }
    if (neg) v = -v;

    if (v < 0 || v > 100) {
        err = "out-of-range(0..100): " + text;
        return false;
    }
    out = static_cast<int>(v);
    return true;
}

bool ParsePngPointSize(const std::string& text, double& out, std::string& err) {
    err.clear();
    const std::string tok = TrimPngToken(text);
    if (tok == "auto") {
        out = std::numeric_limits<double>::quiet_NaN();
        return true;
    }
    if (tok.empty()) {
        err = "bad-point-size(only 'auto' or finite number): " + text;
        return false;
    }

    if (tok.find_first_of("xX") != std::string::npos) {
        err = "not-a-number: " + tok;
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const double v = std::strtod(tok.c_str(), &end);
    if (end != tok.c_str() + tok.size()) {
        err = "not-a-number: " + tok;
        return false;
    }
    if (!std::isfinite(v)) {
        err = "not-finite: " + tok;
        return false;
    }
    out = v;
    return true;
}

const std::vector<FlagSpec>& AllFlags() {

    static const std::vector<FlagSpec> flags{
        {"--info", FlagFace::kQuery, false, false, "打印文件身份与节清单（默认行为）"},
        {"--vars", FlagFace::kQuery, false, false,
         "打印头部线型比例三键（LTSCALE/CELTSCALE/PSLTSCALE；L1279，与 ACAD getvar 同口径）"},
        {"--space-summary", FlagFace::kQuery, false, false,
         "空间分区三类计数（SPACE_ALL/BLOCK_INTERNAL/SUBENTITY/ACDB_ENTITY_TOTAL 等六锚行，"
         "机读；与 --info 可并用，各自成段）"},
        {"--entities", FlagFace::kQuery, false, false, "列出实体"},
        {"--objects", FlagFace::kQuery, false, false, "列出对象帧 [句柄 类型码 字节数 来源 结局]"},
        {"--json", FlagFace::kQuery, true, true, "导出结构化 JSON"},
        {"--inspect", FlagFace::kQuery, true, true,
         "列出可编辑候选 + 每枚当下可跑算子，写 dwginspect-cpp/1 JSON（与 C# --inspect 同档；"
         "配 --kind/--contains/--limit 过滤）"},
        {"--kind", FlagFace::kParameter, true, false, "候选过滤：只收该类型名（如 MTEXT；仅配合 --inspect）"},
        {"--contains", FlagFace::kParameter, true, false, "候选过滤：正文含该子串（大小写不敏感；仅配合 --inspect）"},
        {"--limit", FlagFace::kParameter, true, false, "候选上限（非负整数；0 = 不限，仅配合 --inspect）"},
        {"--out", FlagFace::kQuery, true, true,
         "同内容写出（写侧）：重建容器后另存到指定路径（现支持 AC1015/R2000、AC1021/R2007 与 R2004 家族 AC1018/1024/1027/1032）"},
        {"--repair-block-owned", FlagFace::kParameter, false, false,
         "修复 BLOCK_HEADER(0x31) owned 向量重复引用（同档 AC1024/AC1027/AC1032；须配 --out；"
         "同值保留首次、其余删；无重复的干净图产物与源逐字节相同）"},
        {"--svg", FlagFace::kQuery, true, true, "渲染为 SVG（与 C# DwgExporter.ToSvg 同尺度）"},
        {"--png", FlagFace::kQuery, true, true, "渲染为 PNG（900×900 恒等门，对应 C# --png）"},
        {"--png-width", FlagFace::kParameter, true, false, "PNG 画布宽（像素，1..8192，默认 900）"},
        {"--png-height", FlagFace::kParameter, true, false, "PNG 画布高（像素，1..8192，默认 900）"},
        {"--png-lineweight", FlagFace::kParameter, true, false,
         "PNG 线宽档 on/off（缺省 off = 1px 发丝线，对齐 AutoCAD PublishToWeb PNG 光栅绘图仪；"
         "on = LWDISPLAY 实体线宽；仅配合 --png）"},
        {"--png-view", FlagFace::kParameter, true, false,
         "PNG 显式视口世界盒 minx,miny,maxx,maxy（4 个有限数，须 maxx>minx 且 maxy>miny；"
         "缺省=按内容自适应取景；仅配合 --png，--pngL/--png-layout/--svg/--pdf 首轮不支持）"},
        {"--png-filter", FlagFace::kParameter, true, false,
         "PNG 隐藏过滤文件（UTF-8 文本，上限 1 MiB）：逐行 `L <层名>` 隐藏图层、`H <hex>` 隐藏句柄，"
         "空行与 # 注释忽略；非法行 rc=2 带行号；仅配合 --png（只开放隐藏语义）"},
        {"--png-space", FlagFace::kParameter, true, false,
         "PNG 空间过滤 model|paper|paper:<hex>（model=剔除全部 *Paper_Space* 纸面根；"
         "paper=只留全部纸面根；paper:<hex>=只留该纸面根句柄；仅配合 --png）"},
        {"--png-point-mode", FlagFace::kParameter, true, false,
         "PNG 会话 PDMODE 覆盖 auto|0..100（auto=缺省读头部 db.PointMode() 并按 20 格归并；"
         "整数按 MFC PDMODE 语义 0..100 归并；仅配合 --png 的新视口路径 "
         "--png-view/--png-filter/--png-space 任一）"},
        {"--png-point-size", FlagFace::kParameter, true, false,
         "PNG 会话 PDSIZE 覆盖 auto|<有限数>（auto=缺省读头部 db.PointSize()；>0 绝对直径世界单位，"
         "<0 相对视口高度百分比，0=缺省相对 5%；仅配合 --png 的新视口路径）"},
        {"--pngL", FlagFace::kQuery, true, true,
         "分层渲染为 PNG（按图层白名单过滤；配 --layers，规划 §20 已知缺口）"},
        {"--svgL", FlagFace::kQuery, true, true,
         "分层渲染为 SVG（按图层白名单过滤；配 --layers，t0116）"},
        {"--layers", FlagFace::kParameter, true, false,
         "图层白名单（逗号分隔的图层名；仅配合 --pngL/--svgL/--pdfL/--png-layout/--pdf-layout）"},
        {"--colors", FlagFace::kParameter, true, false,
         "颜色白名单（生效 ACI 1..255 或 BYLAYER/BYBLOCK 字面量，逗号分隔；仅配合 --pngL/--svgL/--pdfL/--png-layout/--pdf-layout）"},
        {"--pdf", FlagFace::kQuery, true, true, "渲染为 PDF（矢量，与 --svg 同尺度）"},
        {"--pdfL", FlagFace::kQuery, true, true,
         "分层渲染为 PDF（按图层/颜色白名单过滤；配 --layers/--colors，t0146）"},
        {"--png-layout", FlagFace::kQuery, true, true,
         "布局页渲染为 PNG（paper/视口拆分 + 逐视口裁剪，t0457；无纸面回退整图）"},
        {"--pdf-layout", FlagFace::kQuery, true, true,
         "布局页渲染为 PDF（paper/视口拆分 + 逐视口裁剪，t0457；无纸面回退整图）"},
        {"--dark", FlagFace::kQuery, false, false,
         "深底出图（t0315）：画布 #1e1e1e、默认墨翻白（真彩豁免）；仅配合 --svg/--png/--pdf 系"},
        {"--font", FlagFace::kParameter, true, false,
         "TTF 真字形字体文件（t0577）：PNG/PDF 用真字形替代笔画近似；仅配合 --png/--pdf 系"},
        {"--types", FlagFace::kQuery, false, false, "按类型码统计对象分布（与 C# PrintTypes 同口径）"},
        {"--tables", FlagFace::kQuery, false, false, "列出符号表对象（九表控制对象 + LAYER 记录）"},
        {"--diagnostics", FlagFace::kQuery, false, false, "打印诊断清单"},
        {"--version", FlagFace::kQuery, false, false, "打印程序版本"},
        {"--help", FlagFace::kQuery, false, false, "打印用法"},
        {"--edit", FlagFace::kParameter, true, false,
         "几何改值（可重复）：句柄:字段=值，如 23A:start.x=5.0；顶点增删/闭合位 "
         "句柄:insert_vertex.2=x,y[,bulge[,startWidth,endWidth]] / 句柄:remove_vertex=2 / "
         "句柄:set_closed=0|1（t0267/L213/L215/L227）；仅配合 --out；"
         "与 --convert 同给时跨档具名拒（编辑参只在同档重建生效）",
         true},
        {"--ops", FlagFace::kParameter, true, false,
         "操作单 JSON（dwgops/1 同构）：{\"ops\":[...]}，算子见逐手文档；仅配合 --out（t0289）；"
         "与 --convert 叠用**仅同档有效**，跨档同给具名拒（原「跨档时被忽略」已收口为具名拒）"},

        {"--convert", FlagFace::kMode, true, false,
         "转换为指定版本（AC1015/AC1018/AC1021/AC1024/AC1027/AC1032，或 R2000/R2004/R2007/"
         "R2010/R2013/R2018）：产物路径取 --out，缺省 <源名>_converted_<档><源扩展名>；"
         "仅**同档**可与 --ops 同趟（一步改+转），跨档时 --ops 不生效（t0462 订正）"},
        {"--edit-attr", FlagFace::kParameter, true, false,
         "值级改写一枚 ATTRIB：句柄[=新文本值][~新标记]（仅配 --convert，不可与 --ops 同用）；"
         "与 --convert 叠用仅同档生效，跨档同给具名拒（原「跨档时被忽略」已收口为具名拒；"
         "改值只在同档重建时生效）"},
        {"--fieldize", FlagFace::kMode, false, false,
         "逐位字段化轨道的读侧射程普查（XRECORD/VPORT/APPID/SCALE 四族；本仓未实现："
         "调用即 FIELDIZE_FAIL 具名拒，rc=1）"},
        {"--census", FlagFace::kMode, false, false,
         "对象侧字段化射程普查（--fieldize 的通用版；本仓未实现：调用即 CENSUS_FAIL 具名拒，rc=1）"},
        {"--report", FlagFace::kQuery, true, true,
         "操作单报告 JSON（dwgreport-cpp/1：written/counts/outcomes；t0293）：仅配合 --ops"},
        {"--strings", FlagFace::kQuery, false, false,
         "提取可读字符串（文本/图层/字体等，按类别出榜；与 C# --strings 同口径）"},
        {"--classes", FlagFace::kQuery, false, false,
         "统计 AcDb 对象类别频次（与 C# --classes 同口径）"},
        {"--preview", FlagFace::kQuery, true, true,
         "导出内嵌预览位图到指定路径（BMP；与 C# --preview 同口径）"},
        {"--acis", FlagFace::kQuery, true, true,
         "导出 R2013+ ACIS 三族外置于 AcDs 数据树的几何负载到指定路径（与 C# --acis 同口径）"},
        {"--eedaudit", FlagFace::kQuery, false, false,
         "EED 链普查（只读诊断）：就地重走每条 EED 链，走通/走不通分桶并具名归因（与 C# --eedaudit 同口径）"},
    };
    return flags;
}

bool Invocation::Has(std::string_view flag) const {
    for (const auto& s : switches)
        if (s == flag) return true;
    if (values.find(std::string(flag)) != values.end()) return true;
    return repeated_values.find(std::string(flag)) != repeated_values.end();
}

std::optional<std::string> Invocation::Value(std::string_view flag) const {
    const auto it = values.find(std::string(flag));
    if (it == values.end()) return std::nullopt;
    return it->second;
}

const std::vector<std::string>& Invocation::Values(std::string_view flag) const {
    static const std::vector<std::string> kEmpty;
    const auto it = repeated_values.find(std::string(flag));
    return it == repeated_values.end() ? kEmpty : it->second;
}

int ExportFaceCount(const Invocation& inv) {
    return (inv.Has("--json") ? 1 : 0) + (inv.Has("--svg") ? 1 : 0) + (inv.Has("--png") ? 1 : 0) +
           (inv.Has("--pngL") ? 1 : 0) + (inv.Has("--svgL") ? 1 : 0) + (inv.Has("--pdf") ? 1 : 0) +
           (inv.Has("--pdfL") ? 1 : 0) + (inv.Has("--png-layout") ? 1 : 0) +
           (inv.Has("--pdf-layout") ? 1 : 0);
}

int ArtifactFaceCount(const Invocation& inv) {

    return ExportFaceCount(inv) + (inv.Has("--acis") ? 1 : 0) + (inv.Has("--preview") ? 1 : 0);
}

bool TryParseInvocation(const std::vector<std::string>& args, Invocation& inv, int& rc) {
    if (args.empty()) return Reject("missing-input (需要一枚 .dwg 路径)", rc);

    if (args[0] == "--help" || args[0] == "-h" || args[0] == "-?") {
        inv.switches.push_back("--help");
        rc = kExitSuccess;
        return true;
    }
    if (args[0] == "--version") {
        inv.switches.push_back("--version");
        rc = kExitSuccess;
        return true;
    }

    if (IsFlagToken(args[0])) {
        return Reject("missing-input (first arg must be a .dwg path)", rc);
    }
    inv.input = args[0];

    for (std::size_t i = 1; i < args.size(); ++i) {

        const std::string tok = args[i] == "--output" ? std::string("--out") : args[i];
        if (!IsFlagToken(tok)) {
            return Reject("unexpected-positional " + tok +
                              " (input must be the single first positional)",
                          rc);
        }

        const FlagSpec* spec = nullptr;
        for (const auto& f : AllFlags())
            if (f.name == tok) {
                spec = &f;
                break;
            }
        if (spec == nullptr) return Reject("unknown-option " + tok, rc);

        if (!spec->needs_value) {

            if (inv.Has(tok)) return Reject("duplicate " + tok, rc);
            inv.switches.push_back(tok);
            continue;
        }
        if (i + 1 >= args.size() || IsFlagToken(args[i + 1]) || args[i + 1].empty()) {
            return Reject("missing-value " + tok, rc);
        }
        if (spec->repeatable) {

            inv.repeated_values[tok].push_back(args[++i]);
            continue;
        }
        if (inv.values.find(tok) != inv.values.end()) return Reject("duplicate " + tok, rc);
        inv.values[tok] = args[++i];
    }

    const int export_faces = ExportFaceCount(inv);
    const bool has_out = inv.Has("--out");
    const bool has_convert = inv.Has("--convert");
    const bool has_inspect = inv.Has("--inspect");
    if (has_inspect && export_faces > 0)
        return Reject("--inspect 与导出产物面互斥（一次只能选一种产物面）", rc);
    if ((has_out || has_convert) && export_faces > 0)
        return Reject("--out/--convert 与导出产物面互斥（写出与读出图不同单）", rc);
    if (has_inspect && (has_out || has_convert))
        return Reject("--inspect 与 --out/--convert 互斥（检视面不出产物图）", rc);

    if ((has_out || has_convert || has_inspect) &&
        (inv.Has("--acis") || inv.Has("--preview")))
        return Reject("--acis/--preview 与 --out/--convert/--inspect 互斥（各属不同产物面）",
                      rc);

    if (inv.Has("--png") || inv.Has("--pngL") || inv.Has("--png-layout")) {
        for (const char* dim : {"--png-width", "--png-height"}) {
            if (!inv.Has(dim)) continue;
            const auto v = inv.Value(dim);
            bool numeric = !v->empty() && v->find_first_not_of("0123456789") == std::string::npos;
            int n = 0;
            if (numeric) { try { n = std::stoi(*v); } catch (...) { numeric = false; } }
            if (!numeric || n < 1 || n > 8192)
                return Reject(std::string(dim) + " 须为 1..8192 的整数像素", rc);
        }
    }

    if ((inv.Has("--png-width") || inv.Has("--png-height")) &&
        !(inv.Has("--png") || inv.Has("--pngL") || inv.Has("--png-layout")))
        return Reject("--png-width/--png-height 仅配合 --png/--pngL/--png-layout 使用", rc);

    if (inv.Has("--png-lineweight")) {
        if (!inv.Has("--png"))
            return Reject("--png-lineweight 仅配合 --png 使用", rc);
        const auto v = inv.Value("--png-lineweight");
        if (!v || (*v != "on" && *v != "off"))
            return Reject("--png-lineweight 只收 on/off", rc);
    }

    const bool png_viewport_params =
        inv.Has("--png-view") || inv.Has("--png-filter") || inv.Has("--png-space");
    const bool png_point_params = inv.Has("--png-point-mode") || inv.Has("--png-point-size");
    const bool png_new_params = png_viewport_params || png_point_params;
    if (png_new_params) {
        static constexpr const char* kOtherExportFaces[] = {
            "--pngL", "--png-layout", "--svg", "--svgL", "--pdf", "--pdfL", "--pdf-layout",
            "--json"};
        std::string others;
        for (const char* f : kOtherExportFaces) {
            if (!inv.Has(f)) continue;
            if (!others.empty()) others += "/";
            others += f;
        }

        std::string new_param_names;
        if (png_viewport_params) new_param_names = "--png-view/--png-filter/--png-space";
        if (png_point_params) {
            if (!new_param_names.empty()) new_param_names += "/";
            new_param_names += "--png-point-mode/--png-point-size";
        }
        if (!inv.Has("--png")) {
            if (!others.empty())
                return Reject(new_param_names + " 仅配合 --png 使用；" + others +
                                  " 首轮不支持这些参数（仅 --png 面开放）",
                              rc);
            return Reject(new_param_names + " 仅配合 --png 使用（未给 --png）", rc);
        }
        if (export_faces > 1)
            return Reject(new_param_names + " 仅可单独配合 --png：不得与 " + others +
                              " 同给（首轮不支持）",
                          rc);

        if (png_point_params && !png_viewport_params)
            return Reject("--png-point-mode/--png-point-size 仅配合 --png 的新视口路径"
                          "（--png-view/--png-filter/--png-space 任一）使用；"
                          "旧默认 --png 路径（无新视口参数）不支持这些参数",
                          rc);

        if (inv.Has("--png-view")) {
            double box[4] = {};
            std::string err;
            if (!ParsePngViewBox(*inv.Value("--png-view"), box, err))
                return Reject("bad-value --png-view（" + err + "）", rc);
        }
        if (inv.Has("--png-filter")) {
            std::vector<std::string> hidden_layers;
            std::vector<std::uint64_t> hidden_handles;
            std::string err;
            if (!ParsePngFilterFile(*inv.Value("--png-filter"), hidden_layers, hidden_handles, err))
                return Reject("--png-filter " + err, rc);
        }
        if (inv.Has("--png-space")) {
            const std::string v = *inv.Value("--png-space");
            bool ok = v == "model" || v == "paper";
            if (!ok && v.rfind("paper:", 0) == 0) {
                std::uint64_t handle = 0;
                std::string err;
                ok = ParsePngHexHandle(v.substr(6), handle, err);
            }
            if (!ok)
                return Reject("bad-value --png-space（只收 model|paper|paper:<hex>，实得 " + v +
                                  "）",
                              rc);
        }
        if (inv.Has("--png-point-mode")) {
            int point_mode = -1;
            std::string err;
            if (!ParsePngPointMode(*inv.Value("--png-point-mode"), point_mode, err))
                return Reject("bad-value --png-point-mode（" + err + "）", rc);
        }
        if (inv.Has("--png-point-size")) {
            double point_size = 0.0;
            std::string err;
            if (!ParsePngPointSize(*inv.Value("--png-point-size"), point_size, err))
                return Reject("bad-value --png-point-size（" + err + "）", rc);
        }
    }

    const bool layered_face = inv.Has("--pngL") || inv.Has("--svgL") || inv.Has("--pdfL") ||
                              inv.Has("--png-layout") || inv.Has("--pdf-layout");
    if ((inv.Has("--layers") || inv.Has("--colors")) && !layered_face)
        return Reject("--layers/--colors 仅配合 --pngL/--svgL/--pdfL/--png-layout/"
                      "--pdf-layout 使用", rc);

    const bool render_face = inv.Has("--svg") || inv.Has("--png") || inv.Has("--pngL") ||
                             inv.Has("--svgL") || inv.Has("--pdf") || inv.Has("--pdfL") ||
                             inv.Has("--png-layout") || inv.Has("--pdf-layout");
    if (inv.Has("--dark") && !render_face)
        return Reject("--dark 仅配合 --svg/--png/--pdf（含各分层面）使用", rc);

    if (inv.Has("--font") && !render_face)
        return Reject("--font 仅配合出图面（--svg/--png/--pdf 含各分层面）使用", rc);

    if ((inv.Has("--kind") || inv.Has("--contains") || inv.Has("--limit")) &&
        !inv.Has("--inspect"))
        return Reject("--kind/--contains/--limit 仅配合 --inspect 使用", rc);
    if (inv.Has("--limit")) {
        const auto v = inv.Value("--limit");
        const bool numeric =
            !v->empty() && v->find_first_not_of("0123456789") == std::string::npos;
        if (!numeric) return Reject("bad-value --limit（须为非负整数）", rc);

        if (v->size() > 10 || (v->size() == 10 && *v > "2147483647"))
            return Reject("bad-value --limit（须 ≤ 2147483647）", rc);
    }

    if (inv.Has("--colors")) {
        const auto v = inv.Value("--colors");
        std::istringstream cs(*v);
        std::string tok;
        while (std::getline(cs, tok, ',')) {
            const auto b = tok.find_first_not_of(" \t");

            if (b == std::string::npos)
                return Reject("--colors 含空项（空段/连续逗号/尾逗号）：空项无色可指", rc);
            const std::string item = tok.substr(b, tok.find_last_not_of(" \t") - b + 1);
            auto lower = item;
            for (char& c : lower)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            if (lower == "bylayer" || lower == "byblock") continue;
            bool numeric =
                !item.empty() && item.find_first_not_of("0123456789") == std::string::npos;
            int n = 0;
            if (numeric) { try { n = std::stoi(item); } catch (...) { numeric = false; } }
            if (!numeric || n < 1 || n > 255)
                return Reject("--colors 项须为 1..255 的整数或 BYLAYER/BYBLOCK：" + item, rc);
        }
    }

    if (inv.Has("--edit") && !inv.Has("--out"))
        return Reject("--edit 仅配合 --out 使用", rc);

    if (inv.Has("--repair-block-owned")) {
        if (!has_out) return Reject("--repair-block-owned 仅配合 --out 使用", rc);
        if (has_convert || inv.Has("--edit") || inv.Has("--ops") || inv.Has("--edit-attr"))
            return Reject("--repair-block-owned 不可与 --convert/--edit/--ops/--edit-attr 同用",
                          rc);
    }

    if (inv.Has("--ops")) {
        if (!inv.Has("--out")) return Reject("--ops 仅配合 --out 使用", rc);
        if (inv.Has("--edit")) return Reject("--ops 与 --edit 互斥（操作单与值级改值不同单）", rc);

        if (export_faces > 0) return Reject("--ops 与导出产物面互斥", rc);
    }

    if (has_convert) {
        const auto v = inv.Value("--convert");
        if (!v.has_value() || !IsConvertVersionToken(*v))
            return Reject("bad-value --convert（须为 AC1015/AC1018/AC1021/AC1024/AC1027/AC1032 "
                          "或 R2000/R2004/R2007/R2010/R2013/R2018）",
                          rc);
    }

    if (inv.Has("--edit-attr") && (!has_convert || inv.Has("--ops")))
        return Reject("--edit-attr 需配 --convert 且不可与 --ops 同用", rc);

    const int scan_faces = (inv.Has("--fieldize") ? 1 : 0) + (inv.Has("--census") ? 1 : 0);
    if (scan_faces > 1) return Reject("--fieldize 与 --census 互斥（一次只跑一种普查）", rc);
    if (scan_faces > 0 && (has_out || has_convert || has_inspect || inv.Has("--ops")))
        return Reject("--fieldize/--census 是只读普查面，不与写出/检视/转换同用", rc);

    if (inv.Has("--report") && !inv.Has("--ops"))
        return Reject("--report 仅配合 --ops 使用", rc);

    if (inv.Has("--space-summary")) {
        static constexpr const char* kOtherFaces[] = {
            "--types",  "--objects",  "--entities",   "--tables",   "--diagnostics",
            "--strings", "--classes",  "--eedaudit",   "--out",      "--convert",
            "--inspect", "--ops",      "--edit",       "--edit-attr", "--fieldize",
            "--census",  "--report",   "--acis",       "--preview",  "--kind",
            "--contains", "--limit",   "--vars"};
        for (const char* f : kOtherFaces)
            if (inv.Has(f))
                return Reject(std::string("--space-summary 仅可与 --info 并用；") + f +
                                  " 是另一张面（并存会被分派静默吞掉）",
                              rc);
        if (export_faces > 0)
            return Reject("--space-summary 是只读查询段，不与导出产物面同用", rc);
    }

    {
        static constexpr const char* kQueryFaces[] = {
            "--info",       "--types",  "--objects", "--entities", "--tables",
            "--diagnostics", "--strings", "--classes", "--eedaudit", "--vars"};
        const char* first = nullptr;
        for (const char* f : kQueryFaces) {
            if (!inv.Has(f)) continue;
            if (first != nullptr)
                return Reject(std::string("只读查询面多枚同给：") + first + " 与 " + f +
                                  " 同给（分派链只跑先到的一支，其余被静默吞；"
                                  "一次只跑一张查询面）",
                              rc);
            first = f;
        }
    }

    auto path_key = [](const std::string& p) {
        std::string normalized = p;
        {
            std::error_code ec;
            const std::filesystem::path raw(reinterpret_cast<const char8_t*>(p.c_str()));
            const std::filesystem::path canon = std::filesystem::weakly_canonical(raw, ec);
            if (!ec) {
                const std::u8string u8 = canon.u8string();
                normalized.assign(reinterpret_cast<const char*>(u8.data()), u8.size());
            }
        }
        std::string out;
        out.reserve(normalized.size());
        for (const char c : normalized) {
            if (c == '\\') out.push_back('/');
            else if (c >= 'A' && c <= 'Z') out.push_back(static_cast<char>(c - 'A' + 'a'));
            else out.push_back(c);
        }
        return out;
    };

    if (inv.Has("--out") && path_key(*inv.Value("--out")) == path_key(inv.input))
        return Reject("--out 不得指向源图", rc);
    if (inv.Has("--ops") && inv.Has("--report")) {
        const std::string input_key = path_key(inv.input);
        const std::string ops_key = path_key(*inv.Value("--ops"));
        const std::string out_key = path_key(*inv.Value("--out"));
        const std::string report_key = path_key(*inv.Value("--report"));
        if (report_key == input_key) return Reject("--report 不得指向源图", rc);
        if (report_key == ops_key) return Reject("--report 不得指向 --ops 操作单", rc);
        if (report_key == out_key) return Reject("--report 与 --out 同路径（报告会覆写产物）", rc);
    }

    {
        const std::string input_key = path_key(inv.input);
        std::vector<std::pair<std::string, std::string>> artifacts;
        for (const auto& f : AllFlags()) {
            if (!f.is_artifact) continue;
            const auto v = inv.Value(f.name);
            if (!v.has_value() || v->empty()) continue;
            artifacts.emplace_back(std::string(f.name), path_key(*v));
            if (artifacts.back().second == input_key)
                return Reject(std::string(f.name) + " 不得指向源图", rc);
        }

        if (const auto ops = inv.Value("--ops"); ops.has_value() && !ops->empty()) {
            const std::string ops_key = path_key(*ops);
            for (const auto& [flag, key] : artifacts)
                if (key == ops_key)
                    return Reject(flag + " 不得指向 --ops 操作单", rc);
        }
        for (std::size_t i = 0; i < artifacts.size(); ++i)
            for (std::size_t j = i + 1; j < artifacts.size(); ++j)
                if (artifacts[i].second == artifacts[j].second)
                    return Reject("duplicate-artifact-path " + artifacts[i].first + " " +
                                      artifacts[j].first + " 同路径（后写的会覆盖前一份）",
                                  rc);
    }

    for (const auto& spec : inv.Values("--edit")) {
        const auto colon = spec.find(':');
        if (colon == std::string::npos || colon == 0)
            return Reject("--edit 须为 句柄:字段=值 形（缺句柄或冒号）：" + spec, rc);
        const auto eq = spec.find('=', colon + 1);
        if (eq == std::string::npos || eq == colon + 1 || eq + 1 >= spec.size())
            return Reject("--edit 须为 句柄:字段=值 形（缺字段或值）：" + spec, rc);
        const std::string handle = spec.substr(0, colon);
        if (handle.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
            return Reject("--edit 句柄须为十六进制整数：" + spec, rc);

        if (handle.size() > 16)
            return Reject("--edit 句柄须为不超过 16 位的十六进制整数：" + spec, rc);
        const std::string field = spec.substr(colon + 1, eq - colon - 1);
        const std::string value = spec.substr(eq + 1);

        if (dwg::api::IsTextValuedEditField(field)) continue;

        if (dwg::api::IsVertexValuedEditField(field)) {
            dwg::api::VertexEditOp op;
            std::string verr;
            if (!dwg::api::ParseVertexEditField(field, value, &op, &verr))
                return Reject("--edit 顶点规格不合（" + verr + "）：" + spec, rc);
            continue;
        }
        try {
            std::size_t parsed = 0;
            const double v = std::stod(value, &parsed);
            if (parsed != value.size() || !std::isfinite(v))
                return Reject("--edit 值须为有限数字：" + spec, rc);
        } catch (...) {
            return Reject("--edit 值须为有限数字：" + spec, rc);
        }
    }

    rc = kExitSuccess;
    return true;
}

std::string UsageText() {
    std::ostringstream os;
    os << "用法: dwgcli <文件.dwg> [选项]\n\n选项:\n";
    for (const auto& f : AllFlags()) {
        os << "  " << f.name;
        if (f.needs_value) os << " <值>";

        const std::size_t used = f.name.size() + (f.needs_value ? 6 : 0);
        if (used < 22) os << std::string(22 - used, ' ');
        os << f.help << '\n';
    }
    os << "\n退出码: 0 成功 / 1 有败因 / 2 用法不合\n";
    return os.str();
}

}
