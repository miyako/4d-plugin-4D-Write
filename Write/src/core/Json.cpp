#include "Json.h"
#include "Text.h"
#include <cmath>
#include <cstdio>
#include <locale>
#include <sstream>
#include <unordered_set>

namespace wr::json {

bool Value::isInteger() const { return isNumber() && std::fabs(number_) < 9.2e18 && number_ == std::trunc(number_); }
std::int32_t Value::integer(std::int32_t fallback) const {
    if (!isNumber() || !(number_ >= -2147483648.0 && number_ <= 2147483647.0)) return fallback;
    return std::int32_t(number_);
}
const Value* Value::find(std::string_view key) const {
    for (const auto& m : members_) if (m.first == key) return &m.second;
    return nullptr;
}
const Value& Value::operator[](std::string_view key) const {
    static const Value none;
    const Value* v = find(key);
    return v ? *v : none;
}
Value& Value::set(std::string key, Value v) {
    type_ = Type::object;
    for (auto& m : members_) if (m.first == key) { m.second = std::move(v); return m.second; }
    members_.emplace_back(std::move(key), std::move(v));
    return members_.back().second;
}
bool Value::operator==(const Value& o) const {
    if (type_ != o.type_) return false;
    switch (type_) {
        case Type::null: return true;
        case Type::boolean: case Type::number: return number_ == o.number_;
        case Type::string: return string_ == o.string_;
        case Type::array: return items_ == o.items_;
        case Type::object:
            if (members_.size() != o.members_.size()) return false;
            for (const auto& m : members_) {
                const Value* v = o.find(m.first);
                if (!v || !(m.second == *v)) return false;
            }
            return true;
    }
    return false;
}

std::string formatNumber(double v) {
    if (!std::isfinite(v)) return "null";
    if (v == 0) return "0";
    char b[40];
    if (v == std::trunc(v) && std::fabs(v) < 1e15) {
        std::snprintf(b, sizeof b, "%lld", static_cast<long long>(v));
        return b;
    }
    for (int digits = 15; digits <= 17; ++digits) {
        std::snprintf(b, sizeof b, "%.*g", digits, v);
        for (char* p = b; *p; ++p) if (*p == ',') *p = '.';
        double back = 0;
        if (parseNumber(b, back) && back == v) break;
    }
    return b;
}

double readNumber(const char* text, char** end) {
    const char* p = text;
    while (*p == ' ' || (*p >= '\t' && *p <= '\r')) ++p;
    const char* q = p;
    if (*q == '-' || *q == '+') ++q;
    const char* digits = q;
    while ((*q >= '0' && *q <= '9') || *q == '.') ++q;
    if (q > digits && (*q == 'e' || *q == 'E')) {
        const char* x = q + 1;
        if (*x == '-' || *x == '+') ++x;
        if (*x >= '0' && *x <= '9') { while (*x >= '0' && *x <= '9') ++x; q = x; }
    }
    double v = 0;
    while (q > p && !parseNumber({p, std::size_t(q - p)}, v)) --q;                // "1.2.3" ends before the second point
    if (end) *end = const_cast<char*>(q > p ? q : text);
    return q > p ? v : 0;
}
bool parseNumber(std::string_view s, double& out) {
    static const double pow10[] = {1, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12,
                                   1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
    std::size_t i = 0;
    bool negative = false;
    if (i < s.size() && (s[i] == '-' || s[i] == '+')) negative = s[i++] == '-';
    std::uint64_t mantissa = 0;
    int digits = 0, exponent = 0, seen = 0;
    auto digit = [&](bool fraction) {
        for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) {
            ++seen;
            if (digits || s[i] != '0') ++digits;
            if (digits <= 18) { mantissa = mantissa * 10 + std::uint64_t(s[i] - '0'); if (fraction) --exponent; }
            else if (!fraction) ++exponent;
        }
    };
    digit(false);
    if (i < s.size() && s[i] == '.') { ++i; digit(true); }
    if (!seen) return false;
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        bool minus = false;
        if (i < s.size() && (s[i] == '-' || s[i] == '+')) minus = s[i++] == '-';
        int e = 0, n = 0;
        for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i, ++n) if (e < 10000) e = e * 10 + (s[i] - '0');
        if (!n) return false;
        exponent += minus ? -e : e;
    }
    if (i != s.size()) return false;
    if (digits <= 18 && mantissa <= (1ull << 53) && exponent >= -22 && exponent <= 22) {
        double v = double(mantissa);
        out = exponent < 0 ? v / pow10[-exponent] : v * pow10[exponent];
        if (negative) out = -out;
        return true;
    }
    if (!mantissa) { out = negative ? -0.0 : 0.0; return true; }
    std::istringstream in{std::string(s)};
    in.imbue(std::locale::classic());
    double v = 0;
    in >> v;
    out = v;
    if (in.fail()) return std::fabs(v) < 1;       // underflow is accepted, overflow is not
    return std::isfinite(v);
}

namespace {

void writeString(std::string& out, const std::string& s) {
    static const char hex[] = "0123456789abcdef";
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) { out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15]; }
                else out += char(c);
        }
    }
    out += '"';
}

struct Parser {
    std::string_view s;
    std::size_t i = 0;
    std::string error;

    bool fail(const char* m) {
        if (error.empty()) error = std::string(m) + " at offset " + std::to_string(i);
        return false;
    }
    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) ++i; }
    bool word(std::string_view w) {
        if (s.substr(i, w.size()) != w) return fail("invalid literal");
        i += w.size();
        return true;
    }
    bool hex4(std::uint32_t& v) {
        if (i + 4 > s.size()) return fail("truncated escape");
        v = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s[i++];
            int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return fail("invalid escape");
            v = v << 4 | std::uint32_t(d);
        }
        return true;
    }
    bool string(std::string& out) {
        if (i >= s.size() || s[i] != '"') return fail("expected a string");
        ++i;
        std::size_t start = i;
        while (i < s.size() && s[i] != '"') {
            unsigned char c = static_cast<unsigned char>(s[i]);
            if (c < 0x20) return fail("control character in string");
            if (c != '\\') { ++i; continue; }
            out.append(s.substr(start, i - start));
            if (++i >= s.size()) return fail("truncated string");
            switch (s[i++]) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    std::uint32_t cp = 0, lo = 0;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xDC00 && cp < 0xE000) return fail("unpaired surrogate");
                    if (cp >= 0xD800 && cp < 0xDC00) {
                        if (s.substr(i, 2) != "\\u") return fail("unpaired surrogate");
                        i += 2;
                        if (!hex4(lo)) return false;
                        if (lo < 0xDC00 || lo >= 0xE000) return fail("unpaired surrogate");
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default: return fail("invalid escape");
            }
            start = i;
        }
        if (i >= s.size()) return fail("unterminated string");
        out.append(s.substr(start, i - start));
        ++i;
        return true;
    }
    bool number(Value& out) {
        std::size_t start = i;
        if (s[i] == '-') ++i;
        auto digits = [&] { std::size_t b = i; while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i; return i - b; };
        if (i < s.size() && s[i] == '0') ++i;
        else if (!digits()) return fail("invalid value");
        if (i < s.size() && s[i] == '.') { ++i; if (!digits()) return fail("invalid number"); }
        if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
            ++i;
            if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
            if (!digits()) return fail("invalid number");
        }
        double v = 0;
        if (!parseNumber(s.substr(start, i - start), v)) return fail("number out of range");
        out = Value(v);
        return true;
    }
    bool value(Value& out, int depth) {
        if (depth > kMaxNesting) return fail("nesting too deep");
        ws();
        if (i >= s.size()) return fail("unexpected end");
        switch (s[i]) {
            case '{': {
                ++i;
                out = Value::object();
                std::unordered_set<std::string> keys;
                ws();
                if (i < s.size() && s[i] == '}') { ++i; return true; }
                for (;;) {
                    ws();
                    std::string key;
                    if (!string(key)) return false;
                    if (!keys.insert(key).second) return fail("duplicate key");
                    ws();
                    if (i >= s.size() || s[i] != ':') return fail("expected ':'");
                    ++i;
                    Value v;
                    if (!value(v, depth + 1)) return false;
                    out.append(std::move(key), std::move(v));
                    ws();
                    if (i < s.size() && s[i] == ',') { ++i; continue; }
                    if (i < s.size() && s[i] == '}') { ++i; return true; }
                    return fail("expected ',' or '}'");
                }
            }
            case '[': {
                ++i;
                out = Value::array();
                ws();
                if (i < s.size() && s[i] == ']') { ++i; return true; }
                for (;;) {
                    Value v;
                    if (!value(v, depth + 1)) return false;
                    out.push(std::move(v));
                    ws();
                    if (i < s.size() && s[i] == ',') { ++i; continue; }
                    if (i < s.size() && s[i] == ']') { ++i; return true; }
                    return fail("expected ',' or ']'");
                }
            }
            case '"': { std::string t; if (!string(t)) return false; out = Value(std::move(t)); return true; }
            case 't': out = Value(true); return word("true");
            case 'f': out = Value(false); return word("false");
            case 'n': out = Value(); return word("null");
            default: return number(out);
        }
    }
};

}  // namespace

void Value::write(std::string& out, int indent, int level) const {
    auto line = [&](int l) { if (indent >= 0) { out += '\n'; out.append(std::size_t(indent * l), ' '); } };
    switch (type_) {
        case Type::null: out += "null"; break;
        case Type::boolean: out += number_ != 0 ? "true" : "false"; break;
        case Type::number: out += formatNumber(number_); break;
        case Type::string: writeString(out, string_); break;
        case Type::array:
            out += '[';
            for (std::size_t k = 0; k < items_.size(); ++k) {
                if (k) out += ',';
                line(level + 1);
                items_[k].write(out, indent, level + 1);
            }
            if (!items_.empty()) line(level);
            out += ']';
            break;
        case Type::object:
            out += '{';
            for (std::size_t k = 0; k < members_.size(); ++k) {
                if (k) out += ',';
                line(level + 1);
                writeString(out, members_[k].first);
                out += indent >= 0 ? ": " : ":";
                members_[k].second.write(out, indent, level + 1);
            }
            if (!members_.empty()) line(level);
            out += '}';
            break;
    }
}
std::string Value::dump(int indent) const {
    std::string out;
    write(out, indent, 0);
    return out;
}

bool parse(std::string_view text, Value& out, std::string* error) {
    Parser p{text, 0, {}};
    Value v;
    bool ok = validUtf8(text) ? p.value(v, 1) : p.fail("invalid UTF-8");
    if (ok) { p.ws(); if (p.i != text.size()) ok = p.fail("trailing characters"); }
    if (!ok) { if (error) *error = p.error; return false; }
    out = std::move(v);
    return true;
}

}  // namespace wr::json
