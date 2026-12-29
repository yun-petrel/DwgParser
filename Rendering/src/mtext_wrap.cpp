#include "dwg/rendering/mtext_wrap.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <utility>

namespace dwg::rendering {
namespace {

constexpr double kPi = 3.141592653589793238462643383279;

bool IsFullWidth(char32_t ch) noexcept {
    return (ch >= 0x1100 && ch <= 0x115F) ||
           (ch >= 0x2E80 && ch <= 0x303E) ||
           (ch >= 0x3041 && ch <= 0x33FF) ||
           (ch >= 0x3400 && ch <= 0x4DBF) ||
           (ch >= 0x4E00 && ch <= 0x9FFF) ||
           (ch >= 0xA000 && ch <= 0xA4CF) ||
           (ch >= 0xAC00 && ch <= 0xD7A3) ||
           (ch >= 0xF900 && ch <= 0xFAFF) ||
           (ch >= 0xFE30 && ch <= 0xFE4F) ||
           (ch >= 0xFF00 && ch <= 0xFF60) ||
           (ch >= 0xFFE0 && ch <= 0xFFE6);
}

bool IsFullWidthClose(char32_t ch) noexcept {
    switch (ch) {
        case 0x3002:
        case 0xFF0C:
        case 0x3001:
        case 0xFF1B:
        case 0xFF1A:
        case 0xFF1F:
        case 0xFF01:
        case 0xFF09:
        case 0x3011:
        case 0x300B:
        case 0x300D:
        case 0x300F:
        case 0x201D:
        case 0x2019:
            return true;
        default:
            return false;
    }
}

bool IsFullWidthOpen(char32_t ch) noexcept {
    switch (ch) {
        case 0xFF08:
        case 0x3010:
        case 0x300A:
        case 0x300C:
        case 0x300E:
        case 0x201C:
        case 0x2018:
            return true;
        default:
            return false;
    }
}

bool HasFullWidthPunct(std::string_view s) {
    for (const char32_t ch : ShxTextShapes::DecodeUtf8(s))
        if (IsFullWidthClose(ch) || IsFullWidthOpen(ch)) return true;
    return false;
}

void AppendUtf8(std::string& into, char32_t cp) {
    if (cp < 0x80) {
        into.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        into.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        into.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        into.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        into.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        into.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        into.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        into.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        into.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        into.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

double RunEm(const MTextRun& run, double base_em) noexcept {
    if (run.has_absolute_height && run.absolute_height > 0)
        return run.absolute_height * ShxTextShapes::kEmFactor;
    const double scale = run.height_scale > 0 ? run.height_scale : 1.0;
    return base_em * scale;
}

double CharWidth(char32_t ch, double em, const ShxFont* shx_main, const ShxFont* shx_big) {
    return shx_main == nullptr && shx_big == nullptr
               ? em * (IsFullWidth(ch) ? 1.0 : 0.5)
               : ShxTextShapes::CharAdvance(shx_main, shx_big, ch, em, 1.0);
}

double TextWidth(std::string_view s, double em, const ShxFont* shx_main, const ShxFont* shx_big) {
    double w = 0;
    for (const char32_t ch : ShxTextShapes::DecodeUtf8(s)) w += CharWidth(ch, em, shx_main, shx_big);
    return w;
}

double LineWidth(const MTextLine& line, double base_em, const ShxFont* shx_main,
                 const ShxFont* shx_big) {
    double w = 0;
    for (const auto& run : line.runs) {
        const double h = RunEm(run, base_em);
        if (run.IsStack())
            w += std::max(TextWidth(run.stack_top, h, shx_main, shx_big),
                          TextWidth(run.stack_bottom, h, shx_main, shx_big));
        else
            w += TextWidth(run.text, h, shx_main, shx_big);
    }
    return w;
}

std::string EscapeText(std::string_view s) {
    if (s.find_first_of("{}\\") == std::string_view::npos) return std::string{s};
    std::string b;
    b.reserve(s.size() + 8);
    for (const char ch : s) {
        if (ch == '{' || ch == '}' || ch == '\\') b.push_back('\\');
        b.push_back(ch);
    }
    return b;
}

std::string Num(double v) {
    char buf[400];
    const auto res = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed, 12);
    if (res.ec != std::errc()) return "0";
    std::string s{buf, res.ptr};
    const auto dot = s.find('.');
    if (dot != std::string::npos) {
        const auto last = s.find_last_not_of('0');
        s.erase(last + 1);
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    return s;
}

std::string RunCodes(const MTextRun& run) {
    std::string s;
    if (!run.font_spec.empty() || run.bold || run.italic) {
        s += "\\f";
        s += run.font_spec;
        if (run.bold || run.italic) {
            s += "|b";
            s += run.bold ? '1' : '0';
            s += "|i";
            s += run.italic ? '1' : '0';
        }
        s += ';';
    }
    if (run.has_absolute_height && run.absolute_height > 0)
        s += "\\H" + Num(run.absolute_height) + ";";
    else if (std::fabs(run.height_scale - 1.0) > 1e-9)
        s += "\\H" + Num(run.height_scale) + "x;";
    if (run.has_aci) s += "\\C" + std::to_string(run.aci) + ";";
    if (run.has_width_factor) s += "\\W" + Num(run.width_factor) + ";";
    if (run.has_oblique) s += "\\Q" + Num(run.oblique_rad * 180.0 / kPi) + ";";
    if (run.underline) s += "\\L";
    if (run.overline) s += "\\O";
    if (run.strike_through) s += "\\K";
    return s;
}

void EmitGroup(std::string& into, const MTextRun& run, std::string_view text) {
    const std::string codes = RunCodes(run);
    const bool scope = !codes.empty();
    if (scope) into += '{', into += codes;
    into += EscapeText(text);
    if (scope) into += '}';
}

void EmitStack(std::string& into, const MTextRun& run) {
    const std::string codes = RunCodes(run);
    const bool scope = !codes.empty();
    if (scope) into += '{', into += codes;
    into += "\\S";
    into += EscapeText(run.stack_top);
    into.push_back(run.stack_kind == 0 ? '/' : run.stack_kind);
    into += EscapeText(run.stack_bottom);
    into.push_back(';');
    if (scope) into += '}';
}

enum class AtomKind { Space, Close, Open, Word, Other, Stack };

struct Atom {
    const MTextRun* run = nullptr;
    char32_t ch = 0;
    double width = 0.0;
    AtomKind kind = AtomKind::Other;
};

AtomKind ClassifyText(char32_t ch) noexcept {
    if (ch == U' ') return AtomKind::Space;
    if (IsFullWidthClose(ch)) return AtomKind::Close;
    if (IsFullWidthOpen(ch)) return AtomKind::Open;
    if (ch >= 0x21 && ch <= 0x7E) return AtomKind::Word;
    return AtomKind::Other;
}

std::vector<std::string> WrapLine(const MTextLine& line, double rect_width, double base_em,
                                  bool& broke, const ShxFont* shx_main, const ShxFont* shx_big) {
    std::vector<Atom> atoms;
    for (const auto& run : line.runs) {
        if (run.IsStack()) {
            const double h = RunEm(run, base_em);
            Atom a;
            a.run = &run;
            a.width = std::max(TextWidth(run.stack_top, h, shx_main, shx_big),
                               TextWidth(run.stack_bottom, h, shx_main, shx_big));
            a.kind = AtomKind::Stack;
            atoms.push_back(a);
            continue;
        }
        const double em = RunEm(run, base_em);
        for (const char32_t ch : ShxTextShapes::DecodeUtf8(run.text)) {
            Atom a;
            a.run = &run;
            a.ch = ch;
            a.width = CharWidth(ch, em, shx_main, shx_big);
            a.kind = ClassifyText(ch);
            atoms.push_back(a);
        }
    }

    if (atoms.empty()) return {std::string{}};

    std::vector<std::pair<std::size_t, std::size_t>> units;
    for (std::size_t i = 0; i < atoms.size(); ++i) {
        bool merge_prev = false;
        if (i > 0) {
            const AtomKind pk = atoms[i - 1].kind;
            const AtomKind ck = atoms[i].kind;
            if (pk == AtomKind::Space || ck == AtomKind::Space) {
                merge_prev = false;
            } else if (ck == AtomKind::Stack || pk == AtomKind::Stack) {
                merge_prev = (pk == AtomKind::Open);
            } else if (pk == AtomKind::Open || ck == AtomKind::Close) {
                merge_prev = true;
            } else if (ck == AtomKind::Word && pk == AtomKind::Word) {
                merge_prev = true;
            }
        }
        if (merge_prev) {
            units.back().second = i + 1;
        } else {
            units.emplace_back(i, i + 1);
        }
    }

    std::vector<double> unit_w(units.size(), 0.0);
    for (std::size_t u = 0; u < units.size(); ++u)
        for (std::size_t i = units[u].first; i < units[u].second; ++i)
            unit_w[u] += atoms[i].width;

    auto is_space_unit = [&](std::size_t u) {
        return units[u].second == units[u].first + 1 &&
               atoms[units[u].first].kind == AtomKind::Space;
    };

    std::vector<std::vector<std::size_t>> lines;
    std::vector<std::size_t> cur;
    double cur_w = 0.0;
    bool at_para_start = true;
    bool line_broke = false;

    for (std::size_t u = 0; u < units.size(); ++u) {
        if (!cur.empty() && cur_w + unit_w[u] > rect_width) {
            while (!cur.empty() && is_space_unit(cur.back())) {
                cur_w -= unit_w[cur.back()];
                cur.pop_back();
            }
            if (!cur.empty()) {
                lines.push_back(cur);
                at_para_start = false;
            }
            cur.clear();
            cur_w = 0.0;
            line_broke = true;
        }

        if (cur.empty() && !at_para_start && is_space_unit(u)) continue;
        cur.push_back(u);
        cur_w += unit_w[u];
    }
    if (!cur.empty() || lines.empty()) lines.push_back(cur);

    auto emit_line = [&](const std::vector<std::size_t>& line_units) {
        std::string out;
        const MTextRun* run = nullptr;
        std::string buf;
        auto flush = [&]() {
            if (!buf.empty()) {
                EmitGroup(out, *run, buf);
                buf.clear();
            }
        };
        for (const std::size_t u : line_units) {
            for (std::size_t i = units[u].first; i < units[u].second; ++i) {
                const Atom& a = atoms[i];
                if (a.kind == AtomKind::Stack) {
                    flush();
                    run = nullptr;
                    EmitStack(out, *a.run);
                } else {
                    if (a.run != run) {
                        flush();
                        run = a.run;
                    }
                    AppendUtf8(buf, a.ch);
                }
            }
        }
        flush();
        return out;
    };

    std::vector<std::string> result;
    result.reserve(lines.size());
    for (const auto& line_units : lines) result.push_back(emit_line(line_units));
    broke |= line_broke;
    return result;
}

double EmFactorFor(std::string_view raw) {
    for (const char32_t ch : ShxTextShapes::DecodeUtf8(raw))
        if (IsFullWidth(ch)) return MTextWrap::kCjkEmFactor;
    return ShxTextShapes::kEmFactor;
}

}

std::string MTextWrap::Wrap(const std::string_view raw, const double rect_width,
                            const double base_em, const ShxFont* shx_main,
                            const ShxFont* shx_big) {
    if (raw.empty()) return std::string{raw};
    if (!(rect_width > 1e-9) || !std::isfinite(rect_width)) return std::string{raw};
    if (!(base_em > 1e-9) || !std::isfinite(base_em)) return std::string{raw};

    const std::vector<MTextLine> lines = MTextParser::Parse(raw);

    bool any_over = false;
    for (const auto& ln : lines)
        if (LineWidth(ln, base_em, shx_main, shx_big) > rect_width) {
            any_over = true;
            break;
        }
    if (!any_over) return std::string{raw};

    std::string sb;
    sb.reserve(raw.size() + 64);
    bool first = true;
    bool broke = false;
    for (const auto& ln : lines) {
        for (auto& physical : WrapLine(ln, rect_width, base_em, broke, shx_main, shx_big)) {
            if (!first) sb += "\\P";
            first = false;
            sb += physical;
        }
    }
    return broke ? sb : std::string{raw};
}

double MTextWrap::WrapEm(const double em_factor, const double height, const std::string_view raw,
                         const bool style_unknown) {

    if (style_unknown && AllFullWidth(raw) && !HasFullWidthPunct(raw))
        return kCjkSquareAdvance * height;
    if (std::fabs(em_factor - kCjkEmFactor) < 1e-9) return kCjkWrapEmFactor * height;
    return em_factor * height;
}

std::string MTextWrap::Apply(const TextRequest& text) {
    if (!(text.rect_width > 1e-9)) return text.text;
    if (text.text.empty()) return text.text;

    const ShxFont* wrap_main = nullptr;
    const ShxFont* wrap_big = nullptr;
    if (!MTextParser::HasFormatting(MTextParser::Parse(text.text))) {
        wrap_main = text.main_font.get();
        wrap_big = text.big_font.get();
    }
    const double wf = text.width_factor > 1e-9 ? text.width_factor : 1.0;
    const double h = text.height > 0.0 ? text.height : 1.0;

    const double wrap_em = wrap_main == nullptr && wrap_big == nullptr
                               ? WrapEm(EmFactorFor(text.text), h, text.text,
                                        text.main_font == nullptr && text.big_font == nullptr)
                               : h;
    return Wrap(text.text, text.rect_width / wf, wrap_em, wrap_main, wrap_big);
}

bool MTextWrap::AllFullWidth(const std::string_view s) {
    if (s.empty()) return false;
    for (const char32_t ch : ShxTextShapes::DecodeUtf8(s))
        if (!IsFullWidth(ch)) return false;
    return true;
}

}
