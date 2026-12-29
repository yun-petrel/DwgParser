#include "json_value.hpp"

#include <cmath>
#include <cstdlib>
#include <string_view>

namespace dwg_cli {
namespace {

struct Parser {
    std::string_view text;
    std::size_t pos = 0;
    std::size_t line = 1;
    std::size_t col = 1;

    bool Fail(const std::string& why, std::string& err) {
        err = "行 " + std::to_string(line) + ":" + std::to_string(col) + " " + why;
        return false;
    }

    void Advance() {
        if (pos < text.size()) {
            if (text[pos] == '\n') { ++line; col = 1; } else { ++col; }
            ++pos;
        }
    }

    void SkipWs() {
        while (pos < text.size()) {
            const char c = text[pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') Advance();
            else break;
        }
    }

    bool Peek(char c) {
        SkipWs();
        if (pos < text.size() && text[pos] == c) { Advance(); return true; }
        return false;
    }

    bool ParseValue(JsonValue& out, std::string& err, int depth) {
        if (depth > 128) return Fail("嵌套过深（>128 层）", err);
        SkipWs();
        if (pos >= text.size()) return Fail("意外结束", err);
        const char c = text[pos];
        switch (c) {
            case '{': return ParseObject(out, err, depth);
            case '[': return ParseArray(out, err, depth);
            case '"': out.kind = JsonValue::Kind::kString;
                return ParseString(out.string, err);
            case 't': return ParseLiteral(out, err, "true", JsonValue::Kind::kBool, true);
            case 'f': return ParseLiteral(out, err, "false", JsonValue::Kind::kBool, false);
            case 'n': return ParseLiteral(out, err, "null", JsonValue::Kind::kNull, false);
            default: return ParseNumber(out, err);
        }
    }

    bool ParseLiteral(JsonValue& out, std::string& err, std::string_view word,
                      JsonValue::Kind kind, bool value) {
        if (text.size() - pos < word.size() || text.substr(pos, word.size()) != word) {
            return Fail("非法字面量（" + std::string(word) + "）", err);
        }
        for (std::size_t i = 0; i < word.size(); ++i) Advance();
        out.kind = kind;
        out.boolean = value;
        return true;
    }

    bool ParseNumber(JsonValue& out, std::string& err) {
        const std::size_t start_pos = pos;
        const std::size_t start_col = col;
        if (pos < text.size() && text[pos] == '-') Advance();

        if (pos >= text.size() || text[pos] < '0' || text[pos] > '9') {
            col = start_col;
            return Fail("须为数", err);
        }
        if (text[pos] == '0') {
            Advance();
        } else {
            while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') Advance();
        }
        if (pos < text.size() && text[pos] == '.') {
            Advance();
            if (pos >= text.size() || text[pos] < '0' || text[pos] > '9')
                return Fail("小数点后缺数字", err);
            while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') Advance();
        }
        if (pos < text.size() && (text[pos] == 'e' || text[pos] == 'E')) {
            Advance();
            if (pos < text.size() && (text[pos] == '+' || text[pos] == '-')) Advance();
            if (pos >= text.size() || text[pos] < '0' || text[pos] > '9')
                return Fail("指数缺数字", err);
            while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') Advance();
        }
        const std::string token(text.substr(start_pos, pos - start_pos));
        char* endp = nullptr;
        const double v = std::strtod(token.c_str(), &endp);
        if (endp != token.c_str() + token.size() || !std::isfinite(v)) {
            return Fail("数值越界或不可解", err);
        }
        out.kind = JsonValue::Kind::kNumber;
        out.number = v;
        return true;
    }

    bool ParseString(std::string& out, std::string& err) {
        Advance();
        out.clear();
        while (pos < text.size()) {
            const char c = text[pos];
            if (static_cast<unsigned char>(c) < 0x20) {
                return Fail("字符串内有裸控制符", err);
            }
            Advance();
            if (c == '"') return true;
            if (c != '\\') { out.push_back(c); continue; }
            if (pos >= text.size()) return Fail("转义意外结束", err);
            const char esc = text[pos];
            Advance();
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    std::uint32_t cp = 0;
                    if (!ReadHex4(cp, err)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {

                        if (pos + 1 < text.size() && text[pos] == '\\' && text[pos + 1] == 'u') {
                            Advance(); Advance();
                            std::uint32_t lo = 0;
                            if (!ReadHex4(lo, err)) return false;
                            if (lo < 0xDC00 || lo > 0xDFFF)
                                return Fail("代理对低半缺/错", err);
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        } else {
                            return Fail("孤立高代理", err);
                        }
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return Fail("孤立低代理", err);
                    }
                    AppendUtf8(out, cp);
                    break;
                }
                default: return Fail(std::string("非法转义 \\") + esc, err);
            }
        }
        return Fail("字符串未闭合", err);
    }

    bool ReadHex4(std::uint32_t& out, std::string& err) {
        if (pos + 4 > text.size()) return Fail("\\u 缺 4 位十六进制", err);
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char h = text[pos];
            std::uint32_t d;
            if (h >= '0' && h <= '9') d = static_cast<std::uint32_t>(h - '0');
            else if (h >= 'a' && h <= 'f') d = static_cast<std::uint32_t>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') d = static_cast<std::uint32_t>(h - 'A' + 10);
            else return Fail("\\u 含非十六进制字符", err);
            out = (out << 4) | d;
            Advance();
        }
        return true;
    }

    static void AppendUtf8(std::string& out, std::uint32_t cp) {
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

    bool ParseObject(JsonValue& out, std::string& err, int depth) {
        out.kind = JsonValue::Kind::kObject;
        Advance();
        SkipWs();
        if (pos < text.size() && text[pos] == '}') { Advance(); return true; }
        while (pos < text.size()) {
            SkipWs();
            if (pos >= text.size() || text[pos] != '"')
                return Fail("对象键须为字符串", err);
            std::string key;
            if (!ParseString(key, err)) return false;
            if (!Peek(':')) return Fail("对象键后缺 ':'", err);
            JsonValue member;
            if (!ParseValue(member, err, depth + 1)) return false;
            out.object.emplace_back(std::move(key), std::move(member));
            if (Peek(',')) continue;
            if (Peek('}')) return true;
            return Fail("对象成员后缺 ',' 或 '}'", err);
        }
        return Fail("对象未闭合", err);
    }

    bool ParseArray(JsonValue& out, std::string& err, int depth) {
        out.kind = JsonValue::Kind::kArray;
        Advance();
        SkipWs();
        if (pos < text.size() && text[pos] == ']') { Advance(); return true; }
        while (pos < text.size()) {
            JsonValue item;
            if (!ParseValue(item, err, depth + 1)) return false;
            out.array.push_back(std::move(item));
            if (Peek(',')) continue;
            if (Peek(']')) return true;
            return Fail("数组元素后缺 ',' 或 ']'", err);
        }
        return Fail("数组未闭合", err);
    }
};

}

const JsonValue* JsonValue::Find(std::string_view key) const {
    if (kind != Kind::kObject) return nullptr;
    for (const auto& [k, v] : object)
        if (k == key) return &v;
    return nullptr;
}

std::optional<JsonValue> JsonParse(const std::string& text, std::string& err) {
    Parser p;
    p.text = text;
    JsonValue root;
    if (!p.ParseValue(root, err, 0)) return std::nullopt;
    p.SkipWs();
    if (p.pos != p.text.size()) {
        p.Fail("文末有多余内容", err);
        return std::nullopt;
    }
    return root;
}

}
