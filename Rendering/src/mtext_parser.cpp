#include "dwg/rendering/mtext_parser.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>

namespace dwg::rendering {
namespace {

bool ParseDouble(std::string_view s, double& out) {
    s.remove_prefix(std::min(s.find_first_not_of(" \t"), s.size()));
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    if (s.empty()) return false;

    const char* first = s.data();
    const char* last = s.data() + s.size();
    double v = 0.0;
    const auto res = std::from_chars(first, last, v);
    if (res.ec != std::errc() || res.ptr != last) return false;
    out = v;
    return true;
}

bool ParseInt(std::string_view s, int& out) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    if (s.empty()) return false;
    const char* first = s.data();
    const char* last = s.data() + s.size();
    int v = 0;
    const auto res = std::from_chars(first, last, v);
    if (res.ec != std::errc() || res.ptr != last) return false;
    out = v;
    return true;
}

bool IsHexDigit(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

int HexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return c - 'A' + 10;
}

void AppendUtf8(std::string& out, char32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

MTextRun CloneState(const MTextRun& r) {
    MTextRun c;
    c.font_spec = r.font_spec;
    c.bold = r.bold;
    c.italic = r.italic;
    c.charset = r.charset;
    c.pitch_family = r.pitch_family;
    c.underline = r.underline;
    c.overline = r.overline;
    c.strike_through = r.strike_through;
    c.height_scale = r.height_scale;
    c.has_absolute_height = r.has_absolute_height;
    c.absolute_height = r.absolute_height;
    c.has_width_factor = r.has_width_factor;
    c.width_factor = r.width_factor;
    c.has_oblique = r.has_oblique;
    c.oblique_rad = r.oblique_rad;
    c.has_aci = r.has_aci;
    c.aci = r.aci;
    return c;
}

void ParseFont(std::string_view body, MTextRun& st) {
    std::size_t pos = 0;
    bool first = true;
    while (pos <= body.size()) {
        std::size_t bar = body.find('|', pos);
        if (bar == std::string_view::npos) bar = body.size();
        const std::string_view part = body.substr(pos, bar - pos);
        if (first) {
            first = false;
            std::string_view name = part;
            while (!name.empty() && (name.front() == ' ' || name.front() == '\t'))
                name.remove_prefix(1);
            while (!name.empty() && (name.back() == ' ' || name.back() == '\t'))
                name.remove_suffix(1);
            if (!name.empty()) st.font_spec = std::string(name);
        } else {

            if (part.size() >= 2 && (part[0] == 'b' || part[0] == 'B') &&
                (part[1] == '0' || part[1] == '1'))
                st.bold = part[1] == '1';
            else if (part.size() >= 2 && (part[0] == 'i' || part[0] == 'I') &&
                     (part[1] == '0' || part[1] == '1'))
                st.italic = part[1] == '1';
            else if (part.size() >= 2 && (part[0] == 'c' || part[0] == 'C')) {
                int v = 0;
                if (ParseInt(part.substr(1), v)) st.charset = v;
            } else if (part.size() >= 2 && (part[0] == 'p' || part[0] == 'P')) {
                int v = 0;
                if (ParseInt(part.substr(1), v)) st.pitch_family = v;
            }
        }
        if (bar == body.size()) break;
        pos = bar + 1;
    }
}

void ParseHeight(std::string_view body, MTextRun& st) {
    while (!body.empty() && (body.front() == ' ' || body.front() == '\t'))
        body.remove_prefix(1);
    while (!body.empty() && (body.back() == ' ' || body.back() == '\t'))
        body.remove_suffix(1);
    if (body.empty()) return;
    bool relative = false;
    if (body.back() == 'x' || body.back() == 'X') {
        relative = true;
        body.remove_suffix(1);
    }
    double v = 0.0;
    if (!ParseDouble(body, v) || v <= 0.0) return;
    if (relative)
        st.height_scale *= v;
    else {
        st.has_absolute_height = true;
        st.absolute_height = v;
    }
}

}

std::vector<MTextLine> MTextParser::Parse(std::string_view raw) {
    std::vector<MTextLine> lines;
    if (raw.empty()) return lines;

    MTextRun cur;
    std::vector<MTextRun> scope;
    MTextRun open;
    bool has_open = false;
    lines.emplace_back();
    MTextLine* line = &lines.back();

    auto flush = [&]() {
        if (has_open) {
            if (!open.text.empty()) line->runs.push_back(open);
            has_open = false;
        }
    };
    auto char_sink = [&]() -> MTextRun& {
        if (!has_open) {
            open = CloneState(cur);
            has_open = true;
        }
        return open;
    };

    std::size_t i = 0;
    const std::size_t n = raw.size();
    while (i < n) {
        const char c = raw[i];

        if (c == '\n') {
            flush();
            lines.emplace_back();
            line = &lines.back();
            ++i;
            continue;
        }
        if (static_cast<unsigned char>(c) < 0x20 && c != '\t') {
            ++i;
            continue;
        }

        if (c == '{') {
            flush();
            scope.push_back(CloneState(cur));
            ++i;
            continue;
        }
        if (c == '}') {
            flush();
            if (!scope.empty()) {
                cur = scope.back();
                scope.pop_back();
            }
            ++i;
            continue;
        }

        if (c == '\\' && i + 1 < n) {
            const char code = raw[i + 1];
            switch (code) {
                case 'P':
                    flush();
                    lines.emplace_back();
                    line = &lines.back();
                    i += 2;
                    continue;
                case 'f':
                case 'F': {

                    std::size_t end = n;
                    bool ok = false;
                    for (std::size_t j = i + 2; j < n; ++j) {
                        const char cj = raw[j];
                        if (cj == ';') { end = j; ok = true; break; }
                        if (cj == '\\' || cj == '\n' || cj == '{' || cj == '}') break;
                    }
                    if (!ok) { char_sink().text.push_back(code); i += 2; continue; }
                    ParseFont(raw.substr(i + 2, end - i - 2), cur);
                    flush();
                    i = end + 1;
                    continue;
                }
                case 'H': {
                    std::size_t end = n;
                    bool ok = false;
                    for (std::size_t j = i + 2; j < n; ++j) {
                        const char cj = raw[j];
                        if (cj == ';') { end = j; ok = true; break; }
                        if (cj == '\\' || cj == '\n' || cj == '{' || cj == '}') break;
                    }
                    if (!ok) { char_sink().text.push_back(code); i += 2; continue; }
                    ParseHeight(raw.substr(i + 2, end - i - 2), cur);
                    flush();
                    i = end + 1;
                    continue;
                }
                case 'W': {
                    std::size_t end = n;
                    bool ok = false;
                    for (std::size_t j = i + 2; j < n; ++j) {
                        const char cj = raw[j];
                        if (cj == ';') { end = j; ok = true; break; }
                        if (cj == '\\' || cj == '\n' || cj == '{' || cj == '}') break;
                    }
                    if (!ok) { char_sink().text.push_back(code); i += 2; continue; }
                    std::string_view v = raw.substr(i + 2, end - i - 2);
                    while (!v.empty() && (v.back() == 'X' || v.back() == 'x')) v.remove_suffix(1);
                    double w = 0.0;
                    if (ParseDouble(v, w) && w > 0.0) {
                        cur.has_width_factor = true;
                        cur.width_factor = w;
                        flush();
                    }
                    i = end + 1;
                    continue;
                }
                case 'Q': {
                    std::size_t end = n;
                    bool ok = false;
                    for (std::size_t j = i + 2; j < n; ++j) {
                        const char cj = raw[j];
                        if (cj == ';') { end = j; ok = true; break; }
                        if (cj == '\\' || cj == '\n' || cj == '{' || cj == '}') break;
                    }
                    if (!ok) { char_sink().text.push_back(code); i += 2; continue; }
                    double q = 0.0;
                    if (ParseDouble(raw.substr(i + 2, end - i - 2), q)) {
                        cur.has_oblique = true;
                        cur.oblique_rad = q * 3.14159265358979323846 / 180.0;
                        flush();
                    }
                    i = end + 1;
                    continue;
                }
                case 'C': {
                    std::size_t end = n;
                    bool ok = false;
                    for (std::size_t j = i + 2; j < n; ++j) {
                        const char cj = raw[j];
                        if (cj == ';') { end = j; ok = true; break; }
                        if (cj == '\\' || cj == '\n' || cj == '{' || cj == '}') break;
                    }
                    if (!ok) { char_sink().text.push_back(code); i += 2; continue; }
                    int aci = 0;
                    if (ParseInt(raw.substr(i + 2, end - i - 2), aci) && aci >= 1 && aci <= 255) {
                        cur.has_aci = true;
                        cur.aci = aci;
                        flush();
                    }
                    i = end + 1;
                    continue;
                }
                case 'p': {

                    std::size_t end = n;
                    bool ok = false;
                    for (std::size_t j = i + 2; j < n; ++j) {
                        const char cj = raw[j];
                        if (cj == ';') { end = j; ok = true; break; }
                        if (cj == '\\' || cj == '\n' || cj == '{' || cj == '}') break;
                    }
                    if (!ok) { char_sink().text.push_back(code); i += 2; continue; }
                    const std::string_view pv = raw.substr(i + 2, end - i - 2);
                    if (pv.size() >= 1 && pv[0] == 't') {
                        std::size_t pos = 1;
                        while (pos <= pv.size()) {
                            std::size_t comma = pv.find(',', pos);
                            if (comma == std::string_view::npos) comma = pv.size();
                            const std::string_view tok = pv.substr(pos, comma - pos);
                            double st = 0.0;
                            if (!tok.empty() && ParseDouble(tok, st))
                                line->tab_stops.push_back(st);
                            if (comma == pv.size()) break;
                            pos = comma + 1;
                        }
                    } else if (pv.size() >= 1 && pv[0] == 'a') {
                        double pa = 0.0;
                        if (ParseDouble(pv.substr(1), pa)) line->paragraph_align = static_cast<int>(pa);
                    }
                    i = end + 1;
                    continue;
                }
                case 'c':
                case 'A':
                case 'T':
                case 'a':
                case 't': {
                    std::size_t end = n;
                    bool ok = false;
                    for (std::size_t j = i + 2; j < n; ++j) {
                        const char cj = raw[j];
                        if (cj == ';') { end = j; ok = true; break; }
                        if (cj == '\\' || cj == '\n' || cj == '{' || cj == '}') break;
                    }
                    if (!ok) { char_sink().text.push_back(code); i += 2; continue; }
                    i = end + 1;
                    continue;
                }
                case 'S': {

                    std::size_t end = n;
                    bool ok = false;
                    for (std::size_t j = i + 2; j < n; ++j) {
                        const char cj = raw[j];
                        if (cj == ';') { end = j; ok = true; break; }
                        if (cj == '\\' || cj == '\n') break;
                    }
                    if (!ok) { char_sink().text.push_back(code); i += 2; continue; }
                    const std::string_view body = raw.substr(i + 2, end - i - 2);
                    std::size_t sep = body.find('/');
                    const std::size_t caret = body.find('^');
                    if (caret != std::string_view::npos && (sep == std::string_view::npos || caret < sep))
                        sep = caret;
                    const std::size_t hash = body.find('#');
                    if (hash != std::string_view::npos && (sep == std::string_view::npos || hash < sep))
                        sep = hash;
                    flush();
                    if (sep == std::string_view::npos) {
                        char_sink().text.append(body);
                    } else {
                        MTextRun sr = CloneState(cur);
                        sr.text.clear();
                        sr.stack_top = std::string(body.substr(0, sep));
                        sr.stack_bottom = std::string(body.substr(sep + 1));
                        sr.stack_kind = body[sep];
                        line->runs.push_back(std::move(sr));
                    }
                    i = end + 1;
                    continue;
                }
                case 'L': cur.underline = true; flush(); i += 2; continue;
                case 'l': cur.underline = false; flush(); i += 2; continue;
                case 'O': cur.overline = true; flush(); i += 2; continue;
                case 'o': cur.overline = false; flush(); i += 2; continue;
                case 'K': cur.strike_through = true; flush(); i += 2; continue;
                case 'k': cur.strike_through = false; flush(); i += 2; continue;
                case '~': char_sink().text.push_back(' '); i += 2; continue;
                case '\\': char_sink().text.push_back('\\'); i += 2; continue;
                case '{': char_sink().text.push_back('{'); i += 2; continue;
                case '}': char_sink().text.push_back('}'); i += 2; continue;
                case 'U':
                case 'u': {

                    if (i + 2 < n && raw[i + 2] == '+' && i + 6 < n && IsHexDigit(raw[i + 3]) &&
                        IsHexDigit(raw[i + 4]) && IsHexDigit(raw[i + 5]) && IsHexDigit(raw[i + 6])) {
                        const char32_t cp = (static_cast<char32_t>(HexValue(raw[i + 3])) << 12) |
                                            (static_cast<char32_t>(HexValue(raw[i + 4])) << 8) |
                                            (static_cast<char32_t>(HexValue(raw[i + 5])) << 4) |
                                            static_cast<char32_t>(HexValue(raw[i + 6]));
                        if (cp > 0) {
                            AppendUtf8(char_sink().text, cp);
                            i += 7;
                            if (i < n && raw[i] == ';') ++i;
                            continue;
                        }
                    }
                    char_sink().text.push_back(code);
                    i += 2;
                    continue;
                }
                case 'X': {

                    if (i + 2 < n) {
                        i += raw[i + 2] == ';' ? 3 : 2;
                        continue;
                    }
                    char_sink().text.push_back(code);
                    i += 2;
                    continue;
                }
                default:

                    char_sink().text.push_back(code);
                    i += 2;
                    continue;
            }
        }

        if (c == '%' && i + 1 < n) {
            const char p2 = raw[i + 1];
            if (p2 == '%' && i + 2 < n) {
                const char p3 = raw[i + 2];
                switch (p3) {
                    case 'D': case 'd': AppendUtf8(char_sink().text, 0x00B0); i += 3; continue;
                    case 'P': case 'p': AppendUtf8(char_sink().text, 0x00B1); i += 3; continue;
                    case 'C': case 'c': AppendUtf8(char_sink().text, 0x00D8); i += 3; continue;
                    case '%': char_sink().text.push_back('%'); i += 3; continue;
                    case 'U': case 'u': cur.underline = !cur.underline; flush(); i += 3; continue;
                    case 'O': case 'o': cur.overline = !cur.overline; flush(); i += 3; continue;
                    default: break;
                }
            }
            switch (p2) {
                case 'D': case 'd': AppendUtf8(char_sink().text, 0x00B0); i += 2; continue;
                case 'P': case 'p': AppendUtf8(char_sink().text, 0x00B1); i += 2; continue;
                case 'C': case 'c': AppendUtf8(char_sink().text, 0x00D8); i += 2; continue;
                case '%': char_sink().text.push_back('%'); i += 2; continue;
                case 'U': case 'u': cur.underline = !cur.underline; flush(); i += 2; continue;
                case 'O': case 'o': cur.overline = !cur.overline; flush(); i += 2; continue;
                default: char_sink().text.push_back(c); ++i; continue;
            }
        }

        char_sink().text.push_back(c);
        ++i;
    }
    flush();

    while (lines.size() > 1 && lines.back().runs.empty()) lines.pop_back();
    return lines;
}

bool MTextParser::HasFormatting(const std::vector<MTextLine>& lines) {
    for (const auto& line : lines) {
        for (const auto& r : line.runs) {
            if (!r.font_spec.empty() || r.has_aci || r.bold || r.italic || r.underline ||
                r.overline || r.strike_through || r.IsStack() || r.height_scale != 1.0 ||
                r.has_absolute_height || r.has_width_factor || r.has_oblique)
                return true;
        }
    }
    return false;
}

bool MTextParser::IsNonShxRunFont(const std::string& font_spec) {
    if (font_spec.empty()) return false;
    constexpr std::string_view kShx = ".shx";
    if (font_spec.size() < kShx.size()) return true;
    const std::string_view tail(font_spec.data() + font_spec.size() - kShx.size(), kShx.size());
    auto eq_ci = [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    };
    return !std::equal(tail.begin(), tail.end(), kShx.begin(), eq_ci);
}

bool MTextParser::HasNonShxRunFont(std::string_view raw) {
    if (raw.empty()) return false;
    for (const auto& line : Parse(raw))
        for (const auto& run : line.runs)
            if (IsNonShxRunFont(run.font_spec)) return true;
    return false;
}

std::string MTextParser::InlineStacks(std::string_view raw) {
    std::string out;
    bool first_line = true;
    for (const auto& line : Parse(raw)) {
        if (!first_line) out.push_back('\n');
        first_line = false;
        for (const auto& run : line.runs) {
            if (run.IsStack()) {
                out.append(run.stack_top);
                out.push_back('/');
                out.append(run.stack_bottom);
            } else {
                out.append(run.text);
            }
        }
    }
    return out;
}

}
