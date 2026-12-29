#include "dwg/core/format/sat_text_geometry.hpp"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace dwg::core::format {
namespace {

bool IsSatHeader(const std::string& line) {
    std::size_t i = 0;
    int fields = 0;
    while (i < line.size()) {
        while (i < line.size() && line[i] == ' ') ++i;
        if (i >= line.size()) break;
        const std::size_t start = i;
        while (i < line.size() && line[i] >= '0' && line[i] <= '9') ++i;
        const std::size_t digits = i - start;
        if (digits < 1 || digits > 6) return false;
        ++fields;
    }
    return fields >= 4;
}

bool ParseDouble(const std::string& token, double& out) {
    if (token.empty()) return false;
    char* end = nullptr;
    const double v = std::strtod(token.c_str(), &end);
    if (end != token.c_str() + token.size()) return false;
    if (!std::isfinite(v)) return false;
    out = v;
    return true;
}

std::vector<std::string> Tokenize(const std::string& line) {
    std::vector<std::string> tokens;
    std::size_t ti = 0;
    while (ti < line.size()) {
        while (ti < line.size() && line[ti] == ' ') ++ti;
        if (ti >= line.size()) break;
        const std::size_t start = ti;
        while (ti < line.size() && line[ti] != ' ') ++ti;
        tokens.emplace_back(line, start, ti - start);
    }
    return tokens;
}

enum class TransformRead { kAbsent, kOk, kMalformed };

TransformRead ReadTransformStatus(const std::string& sat_text, SatTextGeometry::Transform& out) {
    out = SatTextGeometry::Transform{};
    if (sat_text.empty()) return TransformRead::kAbsent;
    std::size_t pos = 0;
    while (pos <= sat_text.size()) {
        std::size_t nl = sat_text.find('\n', pos);
        if (nl == std::string::npos) nl = sat_text.size();
        std::string line = sat_text.substr(pos, nl - pos);
        while (!line.empty() && line.back() == '\r') line.pop_back();
        pos = nl + 1;
        const auto tokens = Tokenize(line);
        if (tokens.empty() || tokens[0] != "transform") continue;

        if (tokens.size() < 14 || tokens[1] != "$-1") return TransformRead::kMalformed;
        double v[12];
        for (int i = 0; i < 12; ++i) {
            if (!ParseDouble(tokens[static_cast<std::size_t>(i) + 2], v[i]))
                return TransformRead::kMalformed;
        }
        for (int i = 0; i < 9; ++i) out.m[i] = v[i];
        for (int i = 0; i < 3; ++i) out.t[i] = v[9 + i];
        out.valid = true;
        return TransformRead::kOk;
    }
    return TransformRead::kAbsent;
}

}

bool SatTextGeometry::TryReadTransform(const std::string& sat_text, Transform& out) {
    out = Transform{};
    Transform tr;
    const TransformRead st = ReadTransformStatus(sat_text, tr);
    if (st == TransformRead::kOk) {
        out = tr;
        return true;
    }
    return false;
}

bool SatTextGeometry::TryReadVerticesTransformed(const std::string& sat_text,
                                                 std::vector<Vec3>& vertices) {
    std::vector<Vec3> list;
    if (!TryReadVertices(sat_text, list)) return false;
    Transform tr;
    const TransformRead st = ReadTransformStatus(sat_text, tr);

    if (st == TransformRead::kMalformed) {
        vertices.clear();
        return false;
    }
    if (st == TransformRead::kOk && tr.valid) {
        for (auto& v : list) v = tr.Apply(v);
    }
    vertices = std::move(list);
    return true;
}

bool SatTextGeometry::TryReadVertices(const std::span<const std::uint8_t> sat,
                                      std::vector<Vec3>& vertices) {
    vertices.clear();
    if (sat.size() < 16) return false;

    std::string text(reinterpret_cast<const char*>(sat.data()), sat.size());
    return TryReadVertices(text, vertices);
}

bool SatTextGeometry::TryReadVertices(const std::string& sat_text, std::vector<Vec3>& vertices) {
    vertices.clear();
    if (sat_text.empty()) return false;

    try {
        bool first_line = true;
        bool have_header = false;
        std::vector<Vec3> list;
        std::size_t pos = 0;
        while (pos <= sat_text.size()) {
            std::size_t nl = sat_text.find('\n', pos);
            if (nl == std::string::npos) nl = sat_text.size();
            std::string line = sat_text.substr(pos, nl - pos);
            while (!line.empty() && line.back() == '\r') line.pop_back();
            pos = nl + 1;

            if (first_line) {
                first_line = false;
                have_header = IsSatHeader(line);
                if (!have_header) return false;
                continue;
            }

            std::vector<std::string> tokens;
            std::size_t ti = 0;
            while (ti < line.size()) {
                while (ti < line.size() && line[ti] == ' ') ++ti;
                if (ti >= line.size()) break;
                const std::size_t start = ti;
                while (ti < line.size() && line[ti] != ' ') ++ti;
                tokens.emplace_back(line, start, ti - start);
            }
            if (tokens.empty() || tokens[0] != "point") continue;
            if (tokens.size() != 6 || tokens[5] != "#") continue;

            double x = 0.0;
            double y = 0.0;
            double z = 0.0;
            if (!ParseDouble(tokens[2], x) || !ParseDouble(tokens[3], y) ||
                !ParseDouble(tokens[4], z)) {
                continue;
            }
            list.emplace_back(x, y, z);
        }

        if (!have_header) return false;
        if (list.empty()) return false;
        vertices = std::move(list);
        return true;
    } catch (const std::exception&) {
        vertices.clear();
        return false;
    }
}

}
