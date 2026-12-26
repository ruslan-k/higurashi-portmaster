#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

namespace higu {

namespace fs = std::filesystem;

inline std::string to_lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

inline std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace((unsigned char)s[a])) a++;
    size_t b = s.size();
    while (b > a && std::isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

inline std::string replace_all(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

inline std::string read_file_text(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return {};
    std::ostringstream oss;
    oss << ifs.rdbuf();
    std::string out = oss.str();
    // Strip UTF-8 BOM
    if (out.size() >= 3 && (uint8_t)out[0] == 0xEF && (uint8_t)out[1] == 0xBB && (uint8_t)out[2] == 0xBF) {
        out.erase(0, 3);
    }
    return out;
}

// Decode one UTF-8 codepoint starting at pos, advancing pos.
inline uint32_t utf8_next(const std::string& s, size_t& pos) {
    if (pos >= s.size()) return 0;
    uint8_t c = (uint8_t)s[pos++];
    if (c < 0x80) return c;
    if ((c & 0xE0) == 0xC0 && pos < s.size()) {
        uint32_t cp = (c & 0x1F) << 6;
        cp |= ((uint8_t)s[pos++] & 0x3F);
        return cp;
    }
    if ((c & 0xF0) == 0xE0 && pos + 1 < s.size()) {
        uint32_t cp = (c & 0x0F) << 12;
        cp |= ((uint8_t)s[pos++] & 0x3F) << 6;
        cp |= ((uint8_t)s[pos++] & 0x3F);
        return cp;
    }
    if ((c & 0xF8) == 0xF0 && pos + 2 < s.size()) {
        uint32_t cp = (c & 0x07) << 18;
        cp |= ((uint8_t)s[pos++] & 0x3F) << 12;
        cp |= ((uint8_t)s[pos++] & 0x3F) << 6;
        cp |= ((uint8_t)s[pos++] & 0x3F);
        return cp;
    }
    return '?';
}

inline void utf8_append(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out.push_back((char)cp);
    } else if (cp < 0x800) {
        out.push_back((char)(0xC0 | (cp >> 6)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back((char)(0xE0 | (cp >> 12)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else {
        out.push_back((char)(0xF0 | (cp >> 18)));
        out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    }
}

struct Color {
    float r = 1.f, g = 1.f, b = 1.f, a = 1.f;
};

struct TipEntry {
    int id = 0;
    std::string script;
    int unlock_chapter = 0;
    std::string title_en;
    std::string title_jp;
};

struct FragmentEntry {
    int id = 0;
    std::string script;
    std::string title_en;
    std::string title_jp;
    std::vector<int> prereqs;
};

struct MusicRoomEntry {
    int id = 0;
    std::string name_en;
    std::string name_jp;
    std::string file;
    std::string details1;
    std::string details2;
};

struct ChapterMeta {
    std::string episode = "ep01";
    std::string title_en = "Higurashi When They Cry";
    std::string title_jp;
    std::string extras_block = "ViewTipsDisplay";
    std::string day_flag = "GOnikakushiDay";
    std::vector<TipEntry> tips;
    std::vector<FragmentEntry> fragments;
    std::vector<MusicRoomEntry> music_room;
};

// Lightweight JSON value for chapter metadata, save files, and StreamingAssets/Data/*.txt
struct JsonVal {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool b = false;
    double n = 0.0;
    std::string s;
    std::vector<JsonVal> a;
    std::map<std::string, JsonVal> o;

    static JsonVal make_null() { return JsonVal{}; }
    static JsonVal make_bool(bool v) { JsonVal j; j.type = Bool; j.b = v; return j; }
    static JsonVal make_num(double v) { JsonVal j; j.type = Num; j.n = v; return j; }
    static JsonVal make_str(std::string v) { JsonVal j; j.type = Str; j.s = std::move(v); return j; }
    static JsonVal make_arr() { JsonVal j; j.type = Arr; return j; }
    static JsonVal make_obj() { JsonVal j; j.type = Obj; return j; }

    int as_int(int def = 0) const { return type == Num ? (int)std::llround(n) : (type == Bool ? (b ? 1 : 0) : def); }
    double as_num(double def = 0.0) const { return type == Num ? n : def; }
    bool as_bool(bool def = false) const { return type == Bool ? b : (type == Num ? (n != 0.0) : def); }
    const std::string& as_str() const { static const std::string empty; return type == Str ? s : empty; }
    const JsonVal* get(const std::string& k) const {
        if (type != Obj) return nullptr;
        auto it = o.find(k);
        return it == o.end() ? nullptr : &it->second;
    }
};

inline std::string json_escape(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back((char)c);
                }
        }
    }
    out.push_back('"');
    return out;
}

inline void json_dump_impl(const JsonVal& v, std::string& out, int indent) {
    switch (v.type) {
        case JsonVal::Null: out += "null"; break;
        case JsonVal::Bool: out += (v.b ? "true" : "false"); break;
        case JsonVal::Num: {
            char buf[64];
            if (std::floor(v.n) == v.n && std::fabs(v.n) < 1e15) {
                std::snprintf(buf, sizeof(buf), "%lld", (long long)v.n);
            } else {
                std::snprintf(buf, sizeof(buf), "%.6g", v.n);
            }
            out += buf;
            break;
        }
        case JsonVal::Str: out += json_escape(v.s); break;
        case JsonVal::Arr:
            out += "[";
            for (size_t i = 0; i < v.a.size(); i++) {
                if (i) out += ",";
                json_dump_impl(v.a[i], out, indent);
            }
            out += "]";
            break;
        case JsonVal::Obj:
            out += "{";
            bool first = true;
            for (const auto& [k, val] : v.o) {
                if (!first) out += ",";
                first = false;
                out += json_escape(k) + ":";
                json_dump_impl(val, out, indent);
            }
            out += "}";
            break;
    }
}

inline std::string json_dump(const JsonVal& v) {
    std::string out;
    json_dump_impl(v, out, 0);
    return out;
}

// Permissive JSON parser (handles // comments, trailing commas, unquoted object keys in Data/*.txt)
struct JsonParser {
    const std::string& s;
    size_t i = 0;

    void skip_ws() {
        while (i < s.size()) {
            if (std::isspace((unsigned char)s[i])) { i++; continue; }
            if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '/') {
                i += 2;
                while (i < s.size() && s[i] != '\n') i++;
                continue;
            }
            if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '*') {
                i += 2;
                while (i + 1 < s.size() && !(s[i] == '*' && s[i + 1] == '/')) i++;
                if (i + 1 < s.size()) i += 2;
                continue;
            }
            break;
        }
    }

    std::string parse_string() {
        std::string out;
        if (i < s.size() && s[i] == '"') i++;
        while (i < s.size() && s[i] != '"') {
            if (s[i] == '\\' && i + 1 < s.size()) {
                i++;
                char c = s[i++];
                switch (c) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u':
                        if (i + 4 <= s.size()) {
                            uint32_t cp = (uint32_t)std::strtoul(s.substr(i, 4).c_str(), nullptr, 16);
                            i += 4;
                            utf8_append(out, cp);
                        }
                        break;
                    default: out.push_back(c); break;
                }
            } else {
                out.push_back(s[i++]);
            }
        }
        if (i < s.size() && s[i] == '"') i++;
        return out;
    }

    JsonVal parse_value() {
        skip_ws();
        if (i >= s.size()) return JsonVal::make_null();
        char c = s[i];
        if (c == '"') return JsonVal::make_str(parse_string());
        if (c == '{') {
            i++;
            JsonVal obj = JsonVal::make_obj();
            while (true) {
                skip_ws();
                if (i >= s.size() || s[i] == '}') { if (i < s.size()) i++; break; }
                std::string key;
                if (s[i] == '"') {
                    key = parse_string();
                } else {
                    size_t st = i;
                    while (i < s.size() && (std::isalnum((unsigned char)s[i]) || s[i] == '_')) i++;
                    key = s.substr(st, i - st);
                }
                skip_ws();
                if (i < s.size() && s[i] == ':') i++;
                obj.o[key] = parse_value();
                skip_ws();
                if (i < s.size() && s[i] == ',') i++;
            }
            return obj;
        }
        if (c == '[') {
            i++;
            JsonVal arr = JsonVal::make_arr();
            while (true) {
                skip_ws();
                if (i >= s.size() || s[i] == ']') { if (i < s.size()) i++; break; }
                arr.a.push_back(parse_value());
                skip_ws();
                if (i < s.size() && s[i] == ',') i++;
            }
            return arr;
        }
        if (s.compare(i, 4, "true") == 0) { i += 4; return JsonVal::make_bool(true); }
        if (s.compare(i, 5, "false") == 0) { i += 5; return JsonVal::make_bool(false); }
        if (s.compare(i, 4, "null") == 0) { i += 4; return JsonVal::make_null(); }
        // Number
        size_t st = i;
        if (s[i] == '-' || s[i] == '+') i++;
        while (i < s.size() && (std::isdigit((unsigned char)s[i]) || s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '-' || s[i] == '+')) i++;
        if (i > st) {
            return JsonVal::make_num(std::strtod(s.substr(st, i - st).c_str(), nullptr));
        }
        i++;
        return JsonVal::make_null();
    }
};

inline JsonVal json_parse(const std::string& text) {
    JsonParser p{text, 0};
    return p.parse_value();
}

} // namespace higu
