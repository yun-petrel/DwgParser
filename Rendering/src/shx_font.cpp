#include "dwg/rendering/shx_font.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <system_error>
#include <unordered_map>
#include <vector>

#include "dwg/core/compat/gbk.hpp"

#include "extension_fonts.hpp"
#include "shx_font_data.hpp"

namespace dwg::rendering {
namespace {

constexpr double kPi = 3.141592653589793238462643383279;

constexpr double kVecX[16] = {1, 1, 1, 0.5, 0, -0.5, -1, -1, -1, -1, -1, -0.5, 0, 0.5, 1, 1};
constexpr double kVecY[16] = {0, 0.5, 1, 1, 1, 1, 1, 0.5, 0, -0.5, -1, -1, -1, -1, -1, -0.5};

std::string AsciiOf(const std::uint8_t* p, std::size_t n) {
    std::string s;
    s.reserve(n);
    for (std::size_t i = 0; i < n; ++i) s.push_back(static_cast<char>(p[i]));
    return s;
}

int ReadU16(const std::uint8_t* p) noexcept { return p[0] | (p[1] << 8); }

int ReadI32(const std::uint8_t* p) noexcept {
    return static_cast<int>(static_cast<std::uint32_t>(p[0]) |
                            (static_cast<std::uint32_t>(p[1]) << 8) |
                            (static_cast<std::uint32_t>(p[2]) << 16) |
                            (static_cast<std::uint32_t>(p[3]) << 24));
}

int Signed(std::uint8_t b) noexcept { return b > 127 ? (b & 127) - 128 : b; }

int Octant(std::uint8_t b) noexcept { return (b & 128) != 0 ? -(b & 127) : b; }

}

std::unique_ptr<ShxFont> ShxFont::TryLoad(const std::uint8_t* data, std::size_t size) {
    if (data == nullptr || size < 0x20) return nullptr;
    const std::string header = AsciiOf(data, 22);
    if (header.rfind("AutoCAD-86 unifont 1.0", 0) == 0) {

        auto f = std::make_unique<ShxFont>();
        std::size_t p = 0x18;
        if (p >= size || data[p] != 0x1A) return nullptr;
        p += 1 + 6;
        const std::size_t name_start = p;
        while (p < size && data[p] != 0) ++p;
        f->name_ = AsciiOf(data + name_start, p - name_start);
        ++p;
        if (p + 5 > size) return nullptr;
        f->above_ = data[p]; ++p;
        f->below_ = data[p]; ++p;

        f->is_complex_ = data[p] == 0;
        p += 4;
        while (p + 4 <= size) {
            const int number = ReadU16(data + p); p += 2;
            const int byte_count = ReadU16(data + p); p += 2;
            if (byte_count <= 0 || p + static_cast<std::size_t>(byte_count) > size) break;
            const std::size_t n_start = p;
            while (p < size && data[p] != 0) ++p;
            const std::size_t name_len = p - n_start + 1;
            ++p;
            if (name_len > static_cast<std::size_t>(byte_count)) break;
            const std::size_t code_len = static_cast<std::size_t>(byte_count) - name_len;
            f->codes_[number].assign(data + p, data + p + code_len);
            p += code_len;
        }
        if (f->codes_.empty()) return nullptr;
        return f;
    }
    if (header.rfind("AutoCAD-86 bigfont 1.0", 0) == 0) {

        if (size < 0x2B || data[0x18] != 0x1A) return nullptr;
        const int item_size = ReadU16(data + 0x19);
        const int count = ReadU16(data + 0x1B);
        const int change_count = ReadU16(data + 0x1D);
        if (item_size != 8 || count <= 0) return nullptr;
        std::size_t p = 0x1F + static_cast<std::size_t>(change_count) * 4;
        if (p + 8 > size) return nullptr;
        auto f = std::make_unique<ShxFont>();
        f->is_big_font_ = true;
        f->is_complex_ = true;
        f->above_ = 8;
        f->below_ = 2;
        for (int i = 0; i < count && p + 8 <= size; ++i, p += 8) {
            const int code = ReadU16(data + p);
            const int length = ReadU16(data + p + 2);
            const int offset = ReadI32(data + p + 4);
            if (code == 0 && length == 0 && offset == 0) continue;
            if (length <= 0 || offset <= 0 ||
                offset + static_cast<std::size_t>(length) > size) continue;
            const std::uint8_t* rec = data + offset;
            const std::size_t rec_len = static_cast<std::size_t>(length);
            if (code == 0) {

                const std::uint8_t* nul =
                    static_cast<const std::uint8_t*>(std::memchr(rec, 0, rec_len));
                if (nul == nullptr) continue;
                f->name_ = AsciiOf(rec, static_cast<std::size_t>(nul - rec));
                std::size_t j = static_cast<std::size_t>(nul - rec) + 1;
                while (j < rec_len && rec[j] == 0) ++j;
                const int rem = static_cast<int>(rec_len) - static_cast<int>(j);
                if (rem >= 5 && rec[j + 1] == 0) {
                    f->above_ = rec[j];
                    f->extended_ = true;
                } else if (rem == 3 || rem == 4) {
                    f->above_ = rec[j];
                    f->below_ = rec[j + 1];
                }
                if (f->above_ <= 0) f->above_ = 8;
                continue;
            }
            const std::uint8_t* nul =
                static_cast<const std::uint8_t*>(std::memchr(rec, 0, rec_len));
            const std::uint8_t* bytes = nul != nullptr ? nul + 1 : rec;
            const std::size_t bytes_len =
                nul != nullptr ? rec_len - static_cast<std::size_t>(nul - rec) - 1 : rec_len;
            if (bytes_len == 0) continue;
            f->codes_[code].assign(bytes, bytes + bytes_len);
        }
        if (f->codes_.empty()) return nullptr;
        if (f->name_.empty()) f->name_ = "bigfont";
        return f;
    }
    if (header.rfind("AutoCAD-86 shapes 1.0", 0) == 0) {

        if (size < 30 || data[23] != 0x1A) return nullptr;
        const int count = ReadU16(data + 28);
        if (count <= 0) return nullptr;
        auto f = std::make_unique<ShxFont>();
        f->name_ = "shapes";

        const std::size_t dir = 30;
        const std::size_t rec_begin = dir + static_cast<std::size_t>(count) * 4;
        if (rec_begin > size) return nullptr;
        std::size_t p = rec_begin;
        for (int i = 0; i < count && p < size; ++i) {
            const int id = ReadU16(data + dir + static_cast<std::size_t>(i) * 4);
            const int byte_count =
                ReadU16(data + dir + static_cast<std::size_t>(i) * 4 + 2);
            if (byte_count <= 0 || p + static_cast<std::size_t>(byte_count) > size) break;
            const std::size_t n_start = p;
            while (p < size && data[p] != 0) ++p;
            const std::size_t name_len = p - n_start + 1;
            ++p;
            if (name_len > static_cast<std::size_t>(byte_count)) break;
            const std::size_t code_len = static_cast<std::size_t>(byte_count) - name_len;
            f->codes_[id].assign(data + p, data + p + code_len);
            p += code_len;
        }
        if (f->codes_.empty()) return nullptr;
        return f;
    }
    return nullptr;
}

std::uint16_t ShxFont::BigFontCode(char32_t ch) {
    if (ch < 0x80 || ch > 0xFFFF) return 0;
    return dwg::core::compat::UnicodeToGbk(static_cast<std::uint32_t>(ch));
}

bool ShxFont::HasChar(char32_t ch) const {
    const int code = is_big_font_ ? BigFontCode(ch) : static_cast<int>(ch);
    return code != 0 && HasGlyph(code);
}

std::unique_ptr<ShxGlyph> ShxFont::DecodeChar(char32_t ch, bool vertical) const {
    const int code = is_big_font_ ? BigFontCode(ch) : static_cast<int>(ch);
    if (code == 0) return nullptr;
    return Decode(code, vertical);
}

namespace {

class GlyphRenderer {
public:
    GlyphRenderer(const std::vector<std::uint8_t>& codes,
                  const std::map<int, std::vector<std::uint8_t>>& shapes, bool big_font,
                  bool extended, bool vertical)
        : codes_(codes), shapes_(shapes), big_font_(big_font), extended_(extended),
          vertical_(vertical) {}

    void Run() { Interpret(codes_.data(), codes_.size(), 0); }

    [[nodiscard]] std::unique_ptr<ShxGlyph> Take() { return std::move(glyph_); }

private:
    const std::vector<std::uint8_t>& codes_;
    const std::map<int, std::vector<std::uint8_t>>& shapes_;
    bool big_font_;
    bool extended_;
    bool vertical_;
    std::unique_ptr<ShxGlyph> glyph_ = std::make_unique<ShxGlyph>();
    std::vector<std::pair<double, double>> stack_;
    double x_ = 0.0, y_ = 0.0;
    double vl_ = 1.0;
    bool pen_down_ = true;
    std::vector<double>* cur_ = nullptr;

    void MoveTo(double px, double py) {
        x_ = px; y_ = py;
        cur_ = nullptr;
    }

    void LineTo(double px, double py) {
        if (cur_ == nullptr) {
            glyph_->strokes.emplace_back();
            glyph_->strokes.back().push_back(x_);
            glyph_->strokes.back().push_back(y_);
            cur_ = &glyph_->strokes.back();
        }
        cur_->push_back(px);
        cur_->push_back(py);
        x_ = px; y_ = py;
    }

    void PenTo(double px, double py) {
        if (pen_down_) LineTo(px, py); else MoveTo(px, py);
    }

    void Displace(double dx, double dy) { PenTo(x_ + dx * vl_, y_ + dy * vl_); }

    void DrawOctantArc(int radius, int specs) {
        const bool ccw = specs >= 0;
        const int s = ccw ? specs : -specs;
        const int start_oct = (s >> 4) & 0xF;
        int span = s & 0xF;
        if (span == 0) span = 8;
        const double r = radius * vl_;
        const double a0 = start_oct * kPi / 4.0;
        const double a1 = a0 + (ccw ? 1 : -1) * span * kPi / 4.0;
        ArcFromAngles(r, a0, a1, ccw);
    }

    void DrawFractionalArc(int radius, int start_off, int end_off, int specs) {
        const bool ccw = specs >= 0;
        const int s = ccw ? specs : -specs;
        const int start_oct = (s >> 4) & 0xF;
        int span = s & 0xF;
        if (span == 0) span = 8;
        if (end_off == 0) end_off = 256;
        const double bin = 45.0 / 256.0 * kPi / 180.0;
        const double r = radius * vl_;
        double a0, a1;
        if (ccw) {
            const int end_oct = start_oct + span - 1;
            a0 = start_oct * kPi / 4.0 + start_off * bin;
            a1 = end_oct * kPi / 4.0 + end_off * bin;
        } else {
            const int end_oct = start_oct - span + 1;
            a0 = start_oct * kPi / 4.0 - start_off * bin;
            a1 = end_oct * kPi / 4.0 - end_off * bin;
        }
        ArcFromAngles(r, a0, a1, ccw);
    }

    void ArcFromAngles(double r, double a0, double a1, bool ccw) {
        if (r <= 0) return;
        const double cx = x_ - r * std::cos(a0);
        const double cy = y_ - r * std::sin(a0);
        double sweep = a1 - a0;
        if (!ccw && sweep > 0) sweep -= 2 * kPi;
        if (ccw && sweep < 0) sweep += 2 * kPi;
        int steps = static_cast<int>(std::ceil(std::abs(sweep) / (kPi / 24.0)));
        if (steps < 2) steps = 2;
        for (int k = 1; k <= steps; ++k) {
            const double a = a0 + sweep * static_cast<double>(k) / static_cast<double>(steps);
            PenTo(cx + r * std::cos(a), cy + r * std::sin(a));
        }
    }

    void DrawBulge(int dx, int dy, int bulge) {
        if (bulge == 0 || !pen_down_) { Displace(dx, dy); return; }
        const double ex = x_ + dx * vl_, ey = y_ + dy * vl_;
        const double chord_x = ex - x_, chord_y = ey - y_;
        const double chord = std::sqrt(chord_x * chord_x + chord_y * chord_y);
        if (chord < 1e-9) { PenTo(ex, ey); return; }
        const double b = std::abs(bulge) / 127.0;
        const double theta = 4 * std::atan(b);
        const double radius = chord / (2 * std::sin(theta / 2));
        const double mx = (x_ + ex) / 2, my = (y_ + ey) / 2;
        const double h = radius * std::cos(theta / 2);
        const double nx = -chord_y / chord, ny = chord_x / chord;
        const double sign = bulge > 0 ? 1 : -1;
        const double cx = mx + sign * h * nx, cy = my + sign * h * ny;
        const double a0 = std::atan2(y_ - cy, x_ - cx);
        const double a1 = std::atan2(ey - cy, ex - cx);
        double sweep = a1 - a0;
        if (bulge > 0 && sweep < 0) sweep += 2 * kPi;
        if (bulge < 0 && sweep > 0) sweep -= 2 * kPi;
        int steps = static_cast<int>(std::ceil(std::abs(sweep) / (kPi / 24.0)));
        if (steps < 2) steps = 2;
        for (int k = 1; k <= steps; ++k) {
            const double a = a0 + sweep * static_cast<double>(k) / static_cast<double>(steps);
            PenTo(cx + radius * std::cos(a), cy + radius * std::sin(a));
        }
    }

    void Interpret(const std::uint8_t* codes, std::size_t size, int depth) {
        if (depth > 32) return;
        std::size_t i = 0;
        bool skip_next = false;
        while (i < size) {
            const int code = codes[i++];
            if (code > 15 && !skip_next) {
                const int angle = code & 0xF;
                const int len = (code >> 4) & 0xF;
                Displace(kVecX[angle] * len, kVecY[angle] * len);
            } else if (code == 0) {
                break;
            } else if (code == 1 && !skip_next) {
                pen_down_ = true;
            } else if (code == 2 && !skip_next) {
                pen_down_ = false;
            } else if (code == 3 || code == 4) {
                const int factor = i < size ? codes[i++] : 0;
                if (!skip_next && factor != 0) {
                    vl_ = code == 3 ? vl_ / factor : vl_ * factor;

                    if (!std::isfinite(vl_)) vl_ = 1.0;
                    vl_ = std::clamp(vl_, 1e-6, 1e6);
                }
            } else if (code == 5 && !skip_next) {
                stack_.emplace_back(x_, y_);
            } else if (code == 6 && !skip_next) {
                if (!stack_.empty()) {
                    MoveTo(stack_.back().first, stack_.back().second);
                    stack_.pop_back();
                }
            } else if (code == 7) {
                if (big_font_) {
                    const int sub = i < size ? codes[i++] : 0;
                    if (sub == 0) {
                        i += extended_ ? 5 : 4;
                    } else if (!skip_next) {
                        const auto it = shapes_.find(sub);
                        if (it != shapes_.end()) {
                            pen_down_ = true;
                            Interpret(it->second.data(), it->second.size(), depth + 1);
                        }
                    }
                } else {

                    const int sub = i + 1 < size ? ((codes[i] << 8) | codes[i + 1]) : 0;
                    i += 2;
                    if (!skip_next) {
                        const auto it = shapes_.find(sub);
                        if (it != shapes_.end()) {
                            pen_down_ = true;
                            Interpret(it->second.data(), it->second.size(), depth + 1);
                        }
                    }
                }
            } else if (code == 8) {
                const int dx = i < size ? Signed(codes[i++]) : 0;
                const int dy = i < size ? Signed(codes[i++]) : 0;
                if (!skip_next) Displace(dx, dy);
            } else if (code == 9) {
                while (i + 1 < size) {
                    const int dx = Signed(codes[i++]);
                    const int dy = Signed(codes[i++]);
                    if (dx == 0 && dy == 0) break;
                    if (!skip_next) Displace(dx, dy);
                }
            } else if (code == 10) {
                const int radius = i < size ? codes[i++] : 0;
                const int specs = i < size ? Octant(codes[i++]) : 0;
                if (!skip_next) DrawOctantArc(radius, specs);
            } else if (code == 11) {
                if (i + 4 < size) {
                    const int start_off = codes[i++];
                    const int end_off = codes[i++];
                    const int r_hi = codes[i++];
                    const int r_lo = codes[i++];
                    const int specs = Octant(codes[i++]);
                    if (!skip_next) DrawFractionalArc((r_hi << 8) | r_lo, start_off, end_off, specs);
                } else {
                    i = size;
                }
            } else if (code == 12) {
                const int dx = i < size ? Signed(codes[i++]) : 0;
                const int dy = i < size ? Signed(codes[i++]) : 0;
                const int bulge = i < size ? Signed(codes[i++]) : 0;
                if (!skip_next) DrawBulge(dx, dy, bulge);
            } else if (code == 13) {
                while (i + 2 < size) {
                    const int dx = Signed(codes[i]);
                    const int dy = Signed(codes[i + 1]);
                    if (dx == 0 && dy == 0) { i += 2; break; }
                    const int bulge = Signed(codes[i + 2]);
                    i += 3;
                    if (!skip_next) DrawBulge(dx, dy, bulge);
                }
            } else if (code == 14) {
                skip_next = !vertical_;
                continue;
            }
            skip_next = false;
        }
        glyph_->advance = x_;
        if (vertical_) glyph_->advance_y = y_;
    }
};

}

std::unique_ptr<ShxGlyph> ShxFont::Decode(int codepoint, bool vertical) const {
    const auto it = codes_.find(codepoint);
    if (it == codes_.end()) return nullptr;
    GlyphRenderer r(it->second, codes_, is_big_font_, extended_, vertical);
    r.Run();
    return r.Take();
}

namespace {

const ShxFontData* FindBuiltinData(const std::string& file) {
    for (std::size_t i = 0; i < kBuiltinShxFontCount; ++i) {
        const auto& entry = kBuiltinShxFonts[i];
        const std::string_view name(entry.file_name);

        if (name.size() != file.size()) continue;
        bool eq = true;
        for (std::size_t c = 0; c < name.size(); ++c) {
            if (std::tolower(static_cast<unsigned char>(name[c])) !=
                std::tolower(static_cast<unsigned char>(file[c]))) { eq = false; break; }
        }
        if (eq) return &entry;
    }
    return nullptr;
}

std::shared_ptr<const ShxFont> LoadBuiltinUncached(const std::string& file) {
    const auto* entry = FindBuiltinData(file);
    if (entry == nullptr) return nullptr;

    return ShxFont::TryLoad(entry->data, entry->size);
}

std::string LowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::filesystem::path FindExtensionFontPath(const std::string& file) {
    const std::filesystem::path dir = detail::ExtensionFontDirectory();
    if (dir.empty()) return {};
    std::error_code ec;
    const std::filesystem::path direct = dir / detail::Utf8ToPath(file);
    if (std::filesystem::is_regular_file(direct, ec) && !ec) return direct;

    const std::string want = LowerAscii(file);
    std::error_code iter_ec;
    std::filesystem::directory_iterator it(dir, iter_ec);
    const std::filesystem::directory_iterator end;
    while (!iter_ec && it != end) {
        std::error_code file_ec;
        if (it->is_regular_file(file_ec) && !file_ec &&
            LowerAscii(detail::PathToUtf8(it->path().filename())) == want) {
            return it->path();
        }
        it.increment(iter_ec);
    }
    return {};
}

std::shared_ptr<const ShxFont> LoadExtensionUncached(const std::string& file) {
    const std::filesystem::path path = FindExtensionFontPath(file);
    if (path.empty()) return nullptr;
    std::ifstream in(path, std::ios::binary);
    if (!in) return nullptr;
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                                    std::istreambuf_iterator<char>());
    if (bytes.empty()) return nullptr;

    std::unique_ptr<ShxFont> font = ShxFont::TryLoad(bytes.data(), bytes.size());
    if (!font) return nullptr;
    return std::shared_ptr<const ShxFont>(std::move(font));
}

std::mutex g_fonts_mutex;
std::unordered_map<std::string, std::shared_ptr<const ShxFont>> g_fonts_cache;

}

namespace detail {

void ResetShxFontCachesForTest() {
    std::lock_guard<std::mutex> lock(g_fonts_mutex);
    g_fonts_cache.clear();
}

}

std::shared_ptr<const ShxFont> ShxBuiltinFonts::Load(std::string_view font_file_name) {
    if (font_file_name.empty()) return nullptr;

    std::string file(font_file_name);
    const std::size_t slash = file.find_last_of("/\\");
    if (slash != std::string::npos) file = file.substr(slash + 1);
    if (file.empty()) return nullptr;
    const std::string key = LowerAscii(file);
    {
        std::lock_guard<std::mutex> lock(g_fonts_mutex);
        const auto it = g_fonts_cache.find(key);
        if (it != g_fonts_cache.end()) return it->second;
    }

    auto font = LoadExtensionUncached(file);
    if (font == nullptr) font = LoadBuiltinUncached(file);
    std::lock_guard<std::mutex> lock(g_fonts_mutex);
    return g_fonts_cache.emplace(key, std::move(font)).first->second;
}

bool ShxBuiltinFonts::Contains(std::string_view font_file_name) {
    if (font_file_name.empty()) return false;
    std::string file(font_file_name);
    const std::size_t slash = file.find_last_of("/\\");
    if (slash != std::string::npos) file = file.substr(slash + 1);
    if (file.empty()) return false;
    if (!FindExtensionFontPath(file).empty()) return true;
    return FindBuiltinData(file) != nullptr;
}

std::string ShxBuiltinFonts::ExtensionFontDir() { return detail::ExtensionFontDirectoryUtf8(); }

void ShxBuiltinFonts::SetExtensionFontDirForTest(const std::string& dir_utf8) {
    detail::SetExtensionFontDirectoryOverride(dir_utf8);
    detail::ResetShxFontCachesForTest();
    detail::ResetTtfFontCachesForTest();
}

}
