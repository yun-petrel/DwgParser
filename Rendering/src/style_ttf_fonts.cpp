#include "dwg/rendering/style_ttf_fonts.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <system_error>
#include <unordered_map>
#include <vector>

#include "extension_fonts.hpp"

namespace dwg::rendering {
namespace {

std::string LowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool EndsWith(const std::string& s, const char* suffix) {
    const std::size_t n = std::char_traits<char>::length(suffix);
    if (s.size() < n) return false;
    for (std::size_t i = 0; i < n; ++i) {
        const char a = static_cast<char>(std::tolower(static_cast<unsigned char>(s[s.size() - n + i])));
        if (a != suffix[i]) return false;
    }
    return true;
}

std::string BaseName(const std::string& name) {
    const std::size_t slash = name.find_last_of("/\\");
    return slash == std::string::npos ? name : name.substr(slash + 1);
}

std::string PathToUtf8(const std::filesystem::path& p) { return detail::PathToUtf8(p); }

std::vector<std::filesystem::path> FontDirectories() {
    std::vector<std::filesystem::path> dirs;

    if (const std::filesystem::path ext = detail::ExtensionFontDirectory(); !ext.empty()) {
        dirs.push_back(ext);
    }
#ifdef _WIN32
    if (const wchar_t* windir = _wgetenv(L"WINDIR"); windir != nullptr && *windir != L'\0') {
        dirs.push_back(std::filesystem::path(windir) / L"Fonts");
    } else {
        dirs.emplace_back(L"C:\\Windows\\Fonts");
    }
    if (const wchar_t* local = _wgetenv(L"LOCALAPPDATA"); local != nullptr && *local != L'\0') {
        dirs.push_back(std::filesystem::path(local) / L"Microsoft" / L"Windows" / L"Fonts");
    }
#else
    dirs.emplace_back("/usr/share/fonts");
    dirs.emplace_back("/usr/local/share/fonts");
#endif
    return dirs;
}

std::mutex g_index_mutex;
std::shared_ptr<const std::unordered_map<std::string, std::vector<std::string>>> g_index;

std::shared_ptr<const std::unordered_map<std::string, std::vector<std::string>>> FontIndex() {
    std::lock_guard<std::mutex> lock(g_index_mutex);
    if (g_index != nullptr) return g_index;
    auto out = std::make_shared<std::unordered_map<std::string, std::vector<std::string>>>();
    for (const auto& dir : FontDirectories()) {
        std::error_code ec;
        std::filesystem::directory_iterator it(dir, ec);
        const std::filesystem::directory_iterator end;
        while (!ec && it != end) {
            std::error_code file_ec;
            if (it->is_regular_file(file_ec) && !file_ec) {
                const std::string name = PathToUtf8(it->path().filename());
                const std::string lower = LowerAscii(name);
                if (EndsWith(lower, ".ttf") || EndsWith(lower, ".ttc")) {
                    auto& candidates = (*out)[lower];
                    const std::string full = PathToUtf8(it->path());
                    if (std::find(candidates.begin(), candidates.end(), full) ==
                        candidates.end()) {
                        candidates.push_back(full);
                    }
                }
            }
            it.increment(ec);
        }
    }
    g_index = out;
    return g_index;
}

struct Target {
    std::string file;
    int face = 0;
};

Target AliasTarget(const std::string& lower) {
    static const std::unordered_map<std::string, Target> aliases = {
        {"simsun.ttf", {"simsun.ttc", 0}},   {"simsun.ttc", {"simsun.ttc", 0}},
        {"nsimsun.ttf", {"simsun.ttc", 1}},  {"simsunb.ttf", {"simsunb.ttf", 0}},
        {"simhei.ttf", {"simhei.ttf", 0}},   {"simfang.ttf", {"simfang.ttf", 0}},
        {"simkai.ttf", {"simkai.ttf", 0}},   {"msyh.ttf", {"msyh.ttc", 0}},
        {"msyh.ttc", {"msyh.ttc", 0}},       {"msyhbd.ttc", {"msyhbd.ttc", 0}},
        {"msyhl.ttc", {"msyhl.ttc", 0}},     {"arial.ttf", {"arial.ttf", 0}},
        {"arialbd.ttf", {"arialbd.ttf", 0}}, {"ariali.ttf", {"ariali.ttf", 0}},
        {"arialbi.ttf", {"arialbi.ttf", 0}}, {"times.ttf", {"times.ttf", 0}},
        {"timesbd.ttf", {"timesbd.ttf", 0}}, {"timesi.ttf", {"timesi.ttf", 0}},
        {"timesbi.ttf", {"timesbi.ttf", 0}}, {"tahoma.ttf", {"tahoma.ttf", 0}},
        {"tahomabd.ttf", {"tahomabd.ttf", 0}}, {"verdana.ttf", {"verdana.ttf", 0}},
        {"verdanab.ttf", {"verdanab.ttf", 0}}, {"calibri.ttf", {"calibri.ttf", 0}},
        {"calibrib.ttf", {"calibrib.ttf", 0}}, {"segoeui.ttf", {"segoeui.ttf", 0}},
        {"segoeuib.ttf", {"segoeuib.ttf", 0}}, {"msgothic.ttc", {"msgothic.ttc", 0}},
        {"msmincho.ttc", {"msmincho.ttc", 0}},
    };
    const auto it = aliases.find(lower);
    if (it != aliases.end()) return it->second;
    if (EndsWith(lower, ".ttf") || EndsWith(lower, ".ttc")) return {lower, 0};
    return {lower + ".ttf", 0};
}

std::mutex g_font_mutex;
std::unordered_map<std::string, std::shared_ptr<const TtfFont>> g_fonts;
std::shared_ptr<const TtfFont> LoadCached(const std::string& file, int face);

std::string TrimCopy(std::string s) {
    std::size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t')) ++b;
    std::size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t')) --e;
    return s.substr(b, e - b);
}

bool HasTtfExtension(const std::string& lower) {
    return EndsWith(lower, ".ttf") || EndsWith(lower, ".ttc");
}

std::string FamilyKey(const std::string& name) {
    std::string base = BaseName(TrimCopy(name));
    const std::string lower = LowerAscii(base);
    if (HasTtfExtension(lower)) base.erase(base.size() - 4);
    std::string out;
    for (const char ch : base) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c == ' ' || c == '\t' || c == '-' || c == '_') continue;
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

struct FamilySpec {
    Target regular;
    Target bold;
    Target italic;
    Target bold_italic;
};

FamilySpec MakeFamily4(const char* regular, const char* bold, const char* italic,
                       const char* bold_italic, int face = 0) {
    return FamilySpec{{regular, face}, {bold, face}, {italic, face}, {bold_italic, face}};
}

FamilySpec MakeFamily1(const char* file, int face = 0) {
    return FamilySpec{{file, face}, {file, face}, {file, face}, {file, face}};
}

const std::unordered_map<std::string, FamilySpec>& FamilyTable() {
    static const std::unordered_map<std::string, FamilySpec> table = [] {
        std::unordered_map<std::string, FamilySpec> t;

        t["arial"] = MakeFamily4("arial.ttf", "arialbd.ttf", "ariali.ttf", "arialbi.ttf");
        t["timesnewroman"] = MakeFamily4("times.ttf", "timesbd.ttf", "timesi.ttf", "timesbi.ttf");
        t["times"] = t["timesnewroman"];
        t["couriernew"] = MakeFamily4("cour.ttf", "courbd.ttf", "couri.ttf", "courbi.ttf");
        t["courier"] = t["couriernew"];

        t["georgia"] = MakeFamily4("georgia.ttf", "georgiab.ttf", "georgiai.ttf", "georgiaz.ttf");
        t["consolas"] = MakeFamily4("consola.ttf", "consolab.ttf", "consolai.ttf", "consolaz.ttf");
        t["consola"] = t["consolas"];
        t["comicsansms"] = MakeFamily4("comic.ttf", "comicbd.ttf", "comici.ttf", "comicz.ttf");
        t["comic"] = t["comicsansms"];
        t["segoeui"] = MakeFamily4("segoeui.ttf", "segoeuib.ttf", "segoeuii.ttf", "segoeuiz.ttf");
        t["calibri"] = MakeFamily4("calibri.ttf", "calibrib.ttf", "calibrii.ttf", "calibriz.ttf");
        t["verdana"] = MakeFamily4("verdana.ttf", "verdanab.ttf", "verdanai.ttf", "verdanaz.ttf");
        t["tahoma"] = MakeFamily4("tahoma.ttf", "tahomabd.ttf", "tahoma.ttf", "tahomabd.ttf");

        t["simsun"] = MakeFamily1("simsun.ttc", 0);
        t["宋体"] = t["simsun"];
        t["nsimsun"] = MakeFamily1("simsun.ttc", 1);
        t["新宋体"] = t["nsimsun"];
        t["simhei"] = MakeFamily1("simhei.ttf");
        t["黑体"] = t["simhei"];
        t["simfang"] = MakeFamily1("simfang.ttf");
        t["仿宋"] = t["simfang"];
        t["fangsong"] = t["simfang"];
        t["simkai"] = MakeFamily1("simkai.ttf");
        t["楷体"] = t["simkai"];
        t["kaiti"] = t["simkai"];
        t["microsoftyahei"] = MakeFamily1("msyh.ttc");
        t["微软雅黑"] = t["microsoftyahei"];
        t["msyh"] = t["microsoftyahei"];
        t["msgothic"] = MakeFamily1("msgothic.ttc");
        t["msmincho"] = MakeFamily1("msmincho.ttc");
        t["malgungothic"] = MakeFamily1("malgun.ttf");
        t["malgun"] = t["malgungothic"];
        return t;
    }();
    return table;
}

void AddCandidate(std::vector<Target>& out, const Target& t) {
    for (const auto& existing : out) {
        if (LowerAscii(existing.file) == LowerAscii(t.file) && existing.face == t.face) return;
    }
    out.push_back(t);
}

void AddStyleChain(std::vector<Target>& out, const FamilySpec& spec, bool bold, bool italic) {
    if (bold && italic) {
        AddCandidate(out, spec.bold_italic);
        AddCandidate(out, spec.bold);
        AddCandidate(out, spec.italic);
        AddCandidate(out, spec.regular);
    } else if (bold) {
        AddCandidate(out, spec.bold);
        AddCandidate(out, spec.regular);
    } else if (italic) {
        AddCandidate(out, spec.italic);
        AddCandidate(out, spec.regular);
    } else {
        AddCandidate(out, spec.regular);
    }
}

void AddGenericStyleChain(std::vector<Target>& out, const std::string& stem_lower, bool bold,
                          bool italic) {
    auto add = [&out, &stem_lower](const char* suffix, const char* ext) {
        AddCandidate(out, Target{stem_lower + suffix + ext, 0});
    };
    if (bold && italic) add("bi", ".ttf");
    if (bold) add("bd", ".ttf");
    if (italic) add("i", ".ttf");
    add("", ".ttf");
    add("", ".ttc");
}

void AddCharsetFallbacks(std::vector<Target>& out, int charset) {
    switch (charset) {
        case 134:
        case 936:
            AddCandidate(out, {"simsun.ttc", 0});
            break;
        case 128:
            AddCandidate(out, {"msgothic.ttc", 0});
            AddCandidate(out, {"simsun.ttc", 0});
            break;
        case 129:
            AddCandidate(out, {"malgun.ttf", 0});
            AddCandidate(out, {"simsun.ttc", 0});
            break;
        case 136:
            AddCandidate(out, {"mingliu.ttc", 0});
            AddCandidate(out, {"simsun.ttc", 0});
            break;
        default:
            break;
    }
    AddCandidate(out, {"arial.ttf", 0});
    AddCandidate(out, {"simsun.ttc", 0});
}

struct ResolvedFamily {
    Target target;
    std::shared_ptr<const TtfFont> font;
};

ResolvedFamily ResolveFamilyTarget(const std::string& family, bool bold, bool italic,
                                   int charset) {
    ResolvedFamily result;
    const std::string trimmed = TrimCopy(family);
    if (trimmed.empty()) return result;
    const std::string lower = LowerAscii(BaseName(trimmed));
    if (EndsWith(lower, ".shx")) return result;

    const std::string key = FamilyKey(trimmed);
    std::vector<Target> candidates;
    const auto& table = FamilyTable();
    const auto it = table.find(key);
    if (it != table.end()) {
        AddStyleChain(candidates, it->second, bold, italic);
    } else if (HasTtfExtension(lower)) {
        const std::string base = BaseName(trimmed);
        const std::string stem = LowerAscii(base.substr(0, base.size() - 4));
        AddGenericStyleChain(candidates, stem, bold, italic);
    } else {
        AddGenericStyleChain(candidates, key, bold, italic);
    }
    AddCharsetFallbacks(candidates, charset);

    for (const Target& target : candidates) {
        auto font = LoadCached(target.file, target.face);
        if (font != nullptr) {
            result.target = target;
            result.font = std::move(font);
            return result;
        }
    }
    return result;
}

std::shared_ptr<const TtfFont> LoadCached(const std::string& file, int face) {
    const std::string key = LowerAscii(file) + "#" + std::to_string(face);
    {
        std::lock_guard<std::mutex> lock(g_font_mutex);
        const auto it = g_fonts.find(key);
        if (it != g_fonts.end()) return it->second;
    }
    const auto index = FontIndex();
    const auto it = index->find(LowerAscii(file));
    if (it == index->end()) return nullptr;

    for (const std::string& path : it->second) {
        std::shared_ptr<const TtfFont> font = TtfFont::LoadFromFile(path, face);
        if (!font) continue;
        std::lock_guard<std::mutex> lock(g_font_mutex);
        return g_fonts.emplace(key, std::move(font)).first->second;
    }
    return nullptr;
}

}

namespace detail {

void ResetTtfFontCachesForTest() {
    std::lock_guard<std::mutex> font_lock(g_font_mutex);
    g_fonts.clear();
    std::lock_guard<std::mutex> index_lock(g_index_mutex);
    g_index.reset();
}

}

bool StyleTtfFonts::IsTtfName(const std::string& name) {
    const std::string lower = LowerAscii(BaseName(name));
    return EndsWith(lower, ".ttf") || EndsWith(lower, ".ttc");
}

StyleTtfFonts::Pair StyleTtfFonts::Resolve(const std::string& font_file) {
    Pair pair;
    const std::string base = LowerAscii(BaseName(font_file));
    if (base.empty() || EndsWith(base, ".shx")) return pair;

    const Target target = AliasTarget(base);
    pair.primary = LoadCached(target.file, target.face);
    if (!pair.primary && EndsWith(target.file, ".ttf")) {

        const std::string ttc = target.file.substr(0, target.file.size() - 4) + ".ttc";
        pair.primary = LoadCached(ttc, target.face);
    }
    if (!pair.primary) return pair;

    static constexpr char32_t kProbe = U'\u6280';
    if (pair.primary->GlyphIndex(kProbe) == 0) {
        pair.cjk = LoadCached("simsun.ttc", 0);
        if (!pair.cjk) return {};
    }
    return pair;
}

StyleTtfFonts::Pair StyleTtfFonts::ResolveFamily(const std::string& family, bool bold,
                                                 bool italic, int charset) {
    Pair pair;
    ResolvedFamily resolved = ResolveFamilyTarget(family, bold, italic, charset);
    if (resolved.font == nullptr) return pair;
    pair.primary = std::move(resolved.font);
    static constexpr char32_t kProbe = U'\u6280';
    if (pair.primary->GlyphIndex(kProbe) == 0) {

        std::vector<Target> cjk_candidates;
        if (charset == 128) AddCandidate(cjk_candidates, {"msgothic.ttc", 0});
        if (charset == 129) AddCandidate(cjk_candidates, {"malgun.ttf", 0});
        if (charset == 136) AddCandidate(cjk_candidates, {"mingliu.ttc", 0});
        AddCandidate(cjk_candidates, {"simsun.ttc", 0});
        AddCandidate(cjk_candidates, {"msyh.ttc", 0});
        for (const Target& target : cjk_candidates) {
            pair.cjk = LoadCached(target.file, target.face);
            if (pair.cjk != nullptr) break;
        }
        if (pair.cjk == nullptr) return {};
    }
    return pair;
}

std::string StyleTtfFonts::FamilyFileName(const std::string& family, bool bold, bool italic,
                                          int charset) {
    const ResolvedFamily resolved = ResolveFamilyTarget(family, bold, italic, charset);
    return resolved.font != nullptr ? resolved.target.file : std::string();
}

std::string StyleTtfFonts::DisplayFamily(const std::string& font_file) {
    const std::string trimmed = TrimCopy(BaseName(font_file));
    if (trimmed.empty()) return {};
    const std::string lower = LowerAscii(trimmed);
    if (!HasTtfExtension(lower)) return trimmed;
    const std::string key = FamilyKey(trimmed);
    static const std::unordered_map<std::string, std::string> kDisplay = {
        {"arial", "Arial"},
        {"arialbd", "Arial"},
        {"ariali", "Arial"},
        {"arialbi", "Arial"},
        {"times", "Times New Roman"},
        {"timesbd", "Times New Roman"},
        {"timesi", "Times New Roman"},
        {"timesbi", "Times New Roman"},
        {"cour", "Courier New"},
        {"courbd", "Courier New"},
        {"couri", "Courier New"},
        {"courbi", "Courier New"},
        {"simsun", "SimSun"},
        {"simsunb", "SimSun"},
        {"nsimsun", "NSimSun"},
        {"simhei", "SimHei"},
        {"simfang", "FangSong"},
        {"simkai", "KaiTi"},
        {"msyh", "Microsoft YaHei"},
        {"msyhbd", "Microsoft YaHei"},
        {"msyhl", "Microsoft YaHei"},
        {"segoeui", "Segoe UI"},
        {"tahoma", "Tahoma"},
        {"verdana", "Verdana"},
        {"calibri", "Calibri"},
        {"consola", "Consolas"},
        {"georgia", "Georgia"},
        {"comic", "Comic Sans MS"},
        {"msgothic", "MS Gothic"},
        {"msmincho", "MS Mincho"},
        {"malgun", "Malgun Gothic"},
    };
    const auto it = kDisplay.find(key);
    if (it != kDisplay.end()) return it->second;

    return trimmed.substr(0, trimmed.size() - 4);
}

}
