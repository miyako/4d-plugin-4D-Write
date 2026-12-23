// JSON value, strict parser and deterministic writer. Members keep their order.
#pragma once
#include "Types.h"
#include <string_view>

namespace wr::json {

class Value {
public:
    enum class Type { null, boolean, number, string, array, object };
    using Member = std::pair<std::string, Value>;

    Value() = default;
    Value(std::nullptr_t) {}
    Value(bool b) : type_(Type::boolean), number_(b) {}
    Value(int v) : type_(Type::number), number_(v) {}
    Value(unsigned v) : type_(Type::number), number_(v) {}
    Value(std::int64_t v) : type_(Type::number), number_(double(v)) {}
    Value(std::size_t v) : type_(Type::number), number_(double(v)) {}
    Value(double v) : type_(Type::number), number_(v) {}
    Value(const char* s) : type_(Type::string), string_(s) {}
    Value(std::string s) : type_(Type::string), string_(std::move(s)) {}
    static Value array() { Value v; v.type_ = Type::array; return v; }
    static Value object() { Value v; v.type_ = Type::object; return v; }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::null; }
    bool isBool() const { return type_ == Type::boolean; }
    bool isNumber() const { return type_ == Type::number; }
    bool isInteger() const;                       // a number without a fraction, in int64 range
    bool isString() const { return type_ == Type::string; }
    bool isArray() const { return type_ == Type::array; }
    bool isObject() const { return type_ == Type::object; }

    bool boolean(bool fallback = false) const { return isBool() ? number_ != 0 : fallback; }
    double number(double fallback = 0) const { return isNumber() ? number_ : fallback; }
    std::int32_t integer(std::int32_t fallback = 0) const;
    const std::string& string() const { return string_; }

    std::size_t size() const { return isObject() ? members_.size() : items_.size(); }
    const std::vector<Value>& items() const { return items_; }
    std::vector<Value>& items() { return items_; }
    const std::vector<Member>& members() const { return members_; }
    void push(Value v) { type_ = Type::array; items_.push_back(std::move(v)); }
    const Value* find(std::string_view key) const;
    const Value& operator[](std::string_view key) const;   // a null value when absent
    bool has(std::string_view key) const { return find(key) != nullptr; }
    Value& set(std::string key, Value v);         // replaces, or appends
    void append(std::string key, Value v) { type_ = Type::object; members_.emplace_back(std::move(key), std::move(v)); }

    bool operator==(const Value&) const;          // member order is ignored
    std::string dump(int indent = -1) const;

private:
    void write(std::string& out, int indent, int level) const;
    Type type_ = Type::null;
    double number_ = 0;
    std::string string_;
    std::vector<Value> items_;
    std::vector<Member> members_;
};

inline constexpr int kMaxNesting = 128;
// Rejects duplicate keys, invalid UTF-8, unpaired surrogates and nesting over kMaxNesting.
bool parse(std::string_view text, Value& out, std::string* error = nullptr);
std::string formatNumber(double);                 // shortest form that reads back equal, '.' only
bool parseNumber(std::string_view, double& out);  // whole text, '.' only
double readNumber(const char* text, char** end);  // strtod with '.' in every locale

}  // namespace wr::json
