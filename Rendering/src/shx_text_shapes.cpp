#include "dwg/rendering/shx_text_shapes.hpp"

#include <cmath>

namespace dwg::rendering {

double ShxTextShapes::LinePitch(double char_height, double line_gap_factor) {
    return char_height * kPitchFactor * kViewerAtLeastK *
           (line_gap_factor > 0 ? line_gap_factor : 1.0);
}

double ShxTextShapes::BlockHeight(double pitch, double em, int line_count) {
    return line_count <= 1 ? em : static_cast<double>(line_count - 1) * pitch + em;
}

const ShxFont* ShxTextShapes::Pick(const ShxFont* main_font, const ShxFont* big_font,
                                   char32_t ch) {
    if (ch < 0x80) {
        if (main_font != nullptr && main_font->HasChar(ch)) return main_font;
        if (big_font != nullptr && big_font->HasChar(ch)) return big_font;
        return nullptr;
    }
    if (big_font != nullptr && big_font->HasChar(ch)) return big_font;
    if (main_font != nullptr && main_font->HasChar(ch)) return main_font;
    return nullptr;
}

bool ShxTextShapes::Covers(const ShxFont* main_font, const ShxFont* big_font,
                           std::string_view text) {
    if (main_font == nullptr && big_font == nullptr) return false;
    int total = 0, hit = 0;
    for (const char32_t ch : DecodeUtf8(text)) {
        if (ch == U' ' || ch == U'\t' || ch == U'\n' || ch == U'\r') continue;
        ++total;
        if (Pick(main_font, big_font, ch) != nullptr) ++hit;
    }
    return total > 0 && hit * 10 >= total * 6;
}

double ShxTextShapes::MissingAdvance(const ShxFont& font) {
    return font.IsBigFont() ? static_cast<double>(font.Above())
                            : std::max(static_cast<double>(font.Above()) * 0.5, 1.0);
}

double ShxTextShapes::CharAdvance(const ShxFont* main_font, const ShxFont* big_font,
                                  char32_t ch, double cap_px, double wf) {
    const ShxFont* font = Pick(main_font, big_font, ch);
    if (font == nullptr) return cap_px * 0.5 * wf;
    const auto glyph = font->DecodeChar(ch);
    const double advance =
        glyph != nullptr ? glyph->advance : MissingAdvance(*font);
    return advance * (cap_px / static_cast<double>(std::max(1, font->Above()))) * wf;
}

double ShxTextShapes::Measure(const ShxTextSeg& seg) {
    double w = 0;
    for (const char32_t ch : DecodeUtf8(seg.text))
        w += CharAdvance(seg.main_font, seg.big_font, ch, seg.cap_px, seg.wf);
    return w;
}

std::vector<char32_t> ShxTextShapes::DecodeUtf8(std::string_view text) {
    std::vector<char32_t> out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        const auto b = static_cast<unsigned char>(text[i]);
        int extra = 0;
        char32_t cp = 0;
        if (b < 0x80) {
            out.push_back(b);
            ++i;
            continue;
        } else if ((b & 0xE0) == 0xC0) {
            extra = 1;
            cp = b & 0x1Fu;
        } else if ((b & 0xF0) == 0xE0) {
            extra = 2;
            cp = b & 0x0Fu;
        } else if ((b & 0xF8) == 0xF0) {
            extra = 3;
            cp = b & 0x07u;
        } else {
            out.push_back(0xFFFD);
            ++i;
            continue;
        }
        if (i + static_cast<std::size_t>(extra) >= text.size()) {
            out.push_back(0xFFFD);
            break;
        }
        bool ok = true;
        for (int k = 1; k <= extra; ++k) {
            const auto c = static_cast<unsigned char>(text[i + static_cast<std::size_t>(k)]);
            if ((c & 0xC0) != 0x80) { ok = false; break; }
            cp = (cp << 6) | (c & 0x3Fu);
        }
        out.push_back(ok ? cp : 0xFFFD);
        i += static_cast<std::size_t>(extra) + 1;
    }
    return out;
}

std::string ShxTextShapes::SanitizeText(std::string_view raw) {

    std::string out;
    out.reserve(raw.size());
    auto hex = [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    };
    auto append_cp = [&out](char32_t cp) {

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
    };
    std::size_t i = 0;
    const std::size_t n = raw.size();
    while (i < n) {
        const char c = raw[i];
        if (c == '\n') { out.push_back('\n'); ++i; continue; }
        if (c == '\r') { ++i; continue; }
        if (c == '\t') { out.push_back('\t'); ++i; continue; }
        if (static_cast<unsigned char>(c) < 0x20) { ++i; continue; }
        if (c == '{' || c == '}') { ++i; continue; }
        if (c == '\\' && i + 1 < n) {
            const char code = raw[i + 1];
            switch (code) {
                case 'P': out.push_back('\n'); i += 2; continue;
                case '~': out.push_back(' '); i += 2; continue;
                case '\\': out.push_back('\\'); i += 2; continue;
                case '{': out.push_back('{'); i += 2; continue;
                case '}': out.push_back('}'); i += 2; continue;
                case 'K': case 'k': case 'L': case 'l':
                case 'O': case 'o':
                    i += 2; continue;
                case 'U': case 'u': {

                    if (i + 6 < n && raw[i + 2] == '+' && hex(raw[i + 3]) && hex(raw[i + 4]) &&
                        hex(raw[i + 5]) && hex(raw[i + 6])) {
                        char32_t cp = 0;
                        for (int k = 3; k <= 6; ++k) {
                            const char h = raw[i + static_cast<std::size_t>(k)];
                            cp = (cp << 4) | static_cast<char32_t>(
                                             h <= '9' ? h - '0' : (h | 0x20) - 'a' + 10);
                        }
                        if (cp > 0) append_cp(cp);
                        i += 7;
                        if (i < n && raw[i] == ';') ++i;
                    } else {
                        out.push_back(code);
                        i += 2;
                    }
                    continue;
                }
                default: break;
            }

            if (code == 'A' || code == 'a' || code == 'T' || code == 't' || code == 'H' ||
                code == 'W' || code == 'Q' || code == 'C' || code == 'c' || code == 'p' ||
                code == 'f' || code == 'F' || code == 'S') {
                std::size_t j = i + 2;
                while (j < n && raw[j] != ';' && raw[j] != '\\' && raw[j] != '\n' &&
                       raw[j] != '{' && raw[j] != '}') {
                    ++j;
                }
                if (j < n && raw[j] == ';') { i = j + 1; continue; }
                out.push_back(code);
                i += 2;
                continue;
            }

            out.push_back(code);
            i += 2;
            continue;
        }
        if (c == '%' && i + 1 < n && raw[i + 1] == '%') {
            if (i + 2 < n) {
                switch (raw[i + 2]) {
                    case 'D': case 'd': append_cp(0x00B0); i += 3; continue;
                    case 'P': case 'p': append_cp(0x00B1); i += 3; continue;
                    case 'C': case 'c': append_cp(0x00D8); i += 3; continue;
                    case '%': out.push_back('%'); i += 3; continue;
                    case 'U': case 'u': case 'O': case 'o': i += 3; continue;
                    default: break;
                }
            }

            out.push_back('%');
            i += 2;
            continue;
        }

        if (c == '%' && i + 1 < n) {
            switch (raw[i + 1]) {
                case 'D': case 'd': append_cp(0x00B0); i += 2; continue;
                case 'P': case 'p': append_cp(0x00B1); i += 2; continue;
                case 'C': case 'c': append_cp(0x00D8); i += 2; continue;
                case 'U': case 'u': case 'O': case 'o': i += 2; continue;
                default: break;
            }
        }
        out.push_back(c);
        ++i;
    }

    while (!out.empty() && out.back() == '\n') out.pop_back();
    return out;
}

std::vector<ShxTextGlyph> ShxTextShapes::Glyphs(const ShxTextSeg& seg) {
    std::vector<ShxTextGlyph> all;
    const double shear = std::isfinite(seg.oblique) ? std::tan(seg.oblique) : 0.0;
    double cursor = 0;
    for (const char32_t ch : DecodeUtf8(seg.text)) {
        const ShxFont* font = Pick(seg.main_font, seg.big_font, ch);
        if (font == nullptr) {
            cursor += seg.cap_px * 0.5 * seg.wf;
            continue;
        }
        const double f_scale =
            seg.cap_px / static_cast<double>(std::max(1, font->Above()));
        const auto glyph = font->DecodeChar(ch);
        ShxTextGlyph out;

        out.filled = false;
        out.complex = font->IsComplex();
        if (glyph != nullptr) {
            for (const auto& stroke : glyph->strokes) {
                const std::size_t n = stroke.size() / 2;
                if (n < 2) continue;
                std::vector<double> pts(stroke.size());
                for (std::size_t i = 0; i < n; ++i) {
                    const double y = stroke[2 * i + 1] * f_scale;
                    pts[2 * i] = cursor + stroke[2 * i] * f_scale * seg.wf + y * shear;
                    pts[2 * i + 1] = y;
                }
                out.strokes.push_back(std::move(pts));
            }
        }
        out.advance = (glyph != nullptr ? glyph->advance : MissingAdvance(*font)) *
                      f_scale * seg.wf;
        cursor += out.advance;
        all.push_back(std::move(out));
    }
    return all;
}

std::vector<std::vector<double>> ShxTextShapes::Strokes(const ShxTextSeg& seg) {
    std::vector<std::vector<double>> all;
    for (auto& glyph : Glyphs(seg)) {
        for (auto& stroke : glyph.strokes) all.push_back(std::move(stroke));
    }
    return all;
}

}
