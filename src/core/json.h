#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace rei::core::json {

struct Value;
using Array = std::vector<Value>;
using Object = std::map<std::string, Value>;

struct Value {
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;
    Storage data = nullptr;

    Value() = default;
    Value(std::nullptr_t) : data(nullptr) {}
    Value(bool b) : data(b) {}
    Value(int i) : data(static_cast<double>(i)) {}
    Value(int64_t i) : data(static_cast<double>(i)) {}
    Value(double d) : data(d) {}
    Value(const char* s) : data(std::string(s)) {}
    Value(std::string s) : data(std::move(s)) {}
    Value(Array a) : data(std::move(a)) {}
    Value(Object o) : data(std::move(o)) {}

    bool isNull() const { return std::holds_alternative<std::nullptr_t>(data); }
    bool isBool() const { return std::holds_alternative<bool>(data); }
    bool isNumber() const { return std::holds_alternative<double>(data); }
    bool isString() const { return std::holds_alternative<std::string>(data); }
    bool isArray() const { return std::holds_alternative<Array>(data); }
    bool isObject() const { return std::holds_alternative<Object>(data); }

    bool asBool(bool def = false) const { return isBool() ? std::get<bool>(data) : def; }
    double asNumber(double def = 0.0) const { return isNumber() ? std::get<double>(data) : def; }
    int64_t asInt(int64_t def = 0) const { return isNumber() ? static_cast<int64_t>(std::get<double>(data)) : def; }
    const std::string& asString() const {
        static const std::string kEmpty;
        return isString() ? std::get<std::string>(data) : kEmpty;
    }
    const Array& asArray() const {
        static const Array kEmpty;
        return isArray() ? std::get<Array>(data) : kEmpty;
    }
    const Object& asObject() const {
        static const Object kEmpty;
        return isObject() ? std::get<Object>(data) : kEmpty;
    }

    const Value* get(const std::string& key) const {
        if (!isObject()) return nullptr;
        const auto& obj = std::get<Object>(data);
        auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }
    std::string getString(const std::string& key, const std::string& def = "") const {
        const Value* v = get(key);
        return (v && v->isString()) ? v->asString() : def;
    }
    int64_t getInt(const std::string& key, int64_t def = 0) const {
        const Value* v = get(key);
        return (v && v->isNumber()) ? v->asInt() : def;
    }
    bool contains(const std::string& key) const { return get(key) != nullptr; }
};

bool parse(std::string_view input, Value& out, std::string* err = nullptr);
// Parses a single JSON value from the start of `input` (skipping leading whitespace).
// Returns true and sets `consumed` to the byte offset right after the value.
bool parsePrefix(std::string_view input, Value& out, size_t& consumed, std::string* err = nullptr);
std::string stringify(const Value& value, bool pretty = false, int indent = 0);

} // namespace rei::core::json
