#pragma once

#include <Arduino.h>

#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using JsonInteger = int64_t;

struct DeserializationError {
    enum Code { Ok = 0, InvalidInput = 1, EmptyInput = 2 };
    Code code = Ok;

    DeserializationError() = default;
    DeserializationError(Code c) : code(c) {}

    bool operator==(Code c) const { return code == c; }
    bool operator!=(Code c) const { return code != c; }
    explicit operator bool() const { return code != Ok; }
};

class JsonObject;
class JsonObjectConst;
class JsonArray;
class JsonArrayConst;
class JsonVariant;
class JsonVariantConst;

namespace detail {

struct JsonNode {
    enum class Kind { Null, Bool, Int, Float, String, Array, Object };
    Kind kind = Kind::Null;
    bool bval = false;
    JsonInteger ival = 0;
    double fval = 0.0;
    std::string sval;
    std::vector<std::shared_ptr<JsonNode>> arr;
    std::vector<std::pair<std::string, std::shared_ptr<JsonNode>>> obj;

    std::shared_ptr<JsonNode> findMember(const char* key) const {
        if (!key || kind != Kind::Object) return nullptr;
        for (const auto& kv : obj) {
            if (kv.first == key) return kv.second;
        }
        return nullptr;
    }

    std::shared_ptr<JsonNode> getOrCreateMember(const char* key) {
        if (!key) return nullptr;
        if (kind != Kind::Object) {
            kind = Kind::Object;
            arr.clear();
            obj.clear();
        }
        for (auto& kv : obj) {
            if (kv.first == key) return kv.second;
        }
        auto child = std::make_shared<JsonNode>();
        obj.emplace_back(key, child);
        return child;
    }
};

class JsonParser {
public:
    explicit JsonParser(const char* input, size_t len)
        : cur_(input), end_(input + len) {}

    DeserializationError parse(std::shared_ptr<JsonNode>& outRoot) {
        skipWs();
        if (cur_ == end_) return DeserializationError::EmptyInput;
        auto root = std::make_shared<JsonNode>();
        if (!parseValue(*root, 0)) return DeserializationError::InvalidInput;
        skipWs();
        if (cur_ != end_) return DeserializationError::InvalidInput;
        outRoot = std::move(root);
        return DeserializationError::Ok;
    }

private:
    static constexpr int kMaxDepth = 64;
    const char* cur_;
    const char* end_;

    void skipWs() {
        while (cur_ < end_ && (*cur_ == ' ' || *cur_ == '\t' || *cur_ == '\r' || *cur_ == '\n')) {
            ++cur_;
        }
    }

    bool consume(char ch) {
        if (cur_ < end_ && *cur_ == ch) {
            ++cur_;
            return true;
        }
        return false;
    }

    bool parseValue(JsonNode& node, int depth) {
        if (depth > kMaxDepth) return false;
        skipWs();
        if (cur_ >= end_) return false;
        char c = *cur_;
        if (c == '{') return parseObject(node, depth + 1);
        if (c == '[') return parseArray(node, depth + 1);
        if (c == '"') {
            node.kind = JsonNode::Kind::String;
            return parseString(node.sval);
        }
        if (c == 't') return parseLiteral("true", 4, node, JsonNode::Kind::Bool, true);
        if (c == 'f') return parseLiteral("false", 5, node, JsonNode::Kind::Bool, false);
        if (c == 'n') return parseLiteral("null", 4, node, JsonNode::Kind::Null, false);
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(node);
        return false;
    }

    bool parseLiteral(const char* lit, size_t len, JsonNode& node,
                      JsonNode::Kind kind, bool bval) {
        if (static_cast<size_t>(end_ - cur_) < len) return false;
        if (std::memcmp(cur_, lit, len) != 0) return false;
        cur_ += len;
        node.kind = kind;
        node.bval = bval;
        return true;
    }

    bool parseString(std::string& out) {
        if (!consume('"')) return false;
        out.clear();
        while (cur_ < end_) {
            char c = *cur_++;
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (cur_ >= end_) return false;
            char esc = *cur_++;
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
                    if (end_ - cur_ < 4) return false;
                    uint32_t cp = 0;
                    for (int i = 0; i < 4; ++i) {
                        char h = *cur_++;
                        cp <<= 4;
                        if (h >= '0' && h <= '9') cp |= static_cast<uint32_t>(h - '0');
                        else if (h >= 'a' && h <= 'f') cp |= static_cast<uint32_t>(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') cp |= static_cast<uint32_t>(h - 'A' + 10);
                        else return false;
                    }
                    if (cp <= 0x7F) {
                        out.push_back(static_cast<char>(cp));
                    } else if (cp <= 0x7FF) {
                        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                    } else {
                        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                    }
                    break;
                }
                default: return false;
            }
        }
        return false;
    }

    bool parseNumber(JsonNode& node) {
        const char* start = cur_;
        if (*cur_ == '-') ++cur_;
        if (cur_ >= end_) return false;
        if (*cur_ == '0') {
            ++cur_;
            if (cur_ < end_ && *cur_ >= '0' && *cur_ <= '9') return false;
        } else if (*cur_ >= '1' && *cur_ <= '9') {
            while (cur_ < end_ && *cur_ >= '0' && *cur_ <= '9') ++cur_;
        } else {
            return false;
        }

        bool isFloat = false;
        if (cur_ < end_ && *cur_ == '.') {
            isFloat = true;
            ++cur_;
            if (cur_ >= end_ || *cur_ < '0' || *cur_ > '9') return false;
            while (cur_ < end_ && *cur_ >= '0' && *cur_ <= '9') ++cur_;
        }
        if (cur_ < end_ && (*cur_ == 'e' || *cur_ == 'E')) {
            isFloat = true;
            ++cur_;
            if (cur_ < end_ && (*cur_ == '+' || *cur_ == '-')) ++cur_;
            if (cur_ >= end_ || *cur_ < '0' || *cur_ > '9') return false;
            while (cur_ < end_ && *cur_ >= '0' && *cur_ <= '9') ++cur_;
        }

        std::string token(start, static_cast<size_t>(cur_ - start));
        errno = 0;
        if (isFloat) {
            char* ep = nullptr;
            double d = std::strtod(token.c_str(), &ep);
            if (errno == ERANGE || ep != token.c_str() + token.size()) return false;
            node.kind = JsonNode::Kind::Float;
            node.fval = d;
            return true;
        }
        char* ep = nullptr;
        long long v = std::strtoll(token.c_str(), &ep, 10);
        if (errno == ERANGE || ep != token.c_str() + token.size()) return false;
        node.kind = JsonNode::Kind::Int;
        node.ival = static_cast<JsonInteger>(v);
        return true;
    }

    bool parseArray(JsonNode& node, int depth) {
        if (!consume('[')) return false;
        node.kind = JsonNode::Kind::Array;
        node.arr.clear();
        skipWs();
        if (consume(']')) return true;
        for (;;) {
            auto elem = std::make_shared<JsonNode>();
            if (!parseValue(*elem, depth)) return false;
            node.arr.push_back(std::move(elem));
            skipWs();
            if (consume(']')) return true;
            if (!consume(',')) return false;
        }
    }

    bool parseObject(JsonNode& node, int depth) {
        if (!consume('{')) return false;
        node.kind = JsonNode::Kind::Object;
        node.obj.clear();
        skipWs();
        if (consume('}')) return true;
        for (;;) {
            skipWs();
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (!consume(':')) return false;
            auto val = std::make_shared<JsonNode>();
            if (!parseValue(*val, depth)) return false;
            bool replaced = false;
            for (auto& kv : node.obj) {
                if (kv.first == key) {
                    kv.second = val;
                    replaced = true;
                    break;
                }
            }
            if (!replaced) node.obj.emplace_back(std::move(key), std::move(val));
            skipWs();
            if (consume('}')) return true;
            if (!consume(',')) return false;
        }
    }
};

inline void serializeString(const std::string& s, std::string& out) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char hex[7];
                    std::snprintf(hex, sizeof(hex), "\\u%04x", c);
                    out += hex;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

inline void serializeNode(const JsonNode& node, std::string& out) {
    switch (node.kind) {
        case JsonNode::Kind::Null:
            out += "null";
            break;
        case JsonNode::Kind::Bool:
            out += (node.bval ? "true" : "false");
            break;
        case JsonNode::Kind::Int:
            out += std::to_string(node.ival);
            break;
        case JsonNode::Kind::Float: {
            if (!std::isfinite(node.fval)) {
                out += "null";
            } else {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.6g", node.fval);
                out += buf;
            }
            break;
        }
        case JsonNode::Kind::String:
            serializeString(node.sval, out);
            break;
        case JsonNode::Kind::Array:
            out.push_back('[');
            for (size_t i = 0; i < node.arr.size(); ++i) {
                if (i > 0) out.push_back(',');
                serializeNode(*node.arr[i], out);
            }
            out.push_back(']');
            break;
        case JsonNode::Kind::Object:
            out.push_back('{');
            for (size_t i = 0; i < node.obj.size(); ++i) {
                if (i > 0) out.push_back(',');
                serializeString(node.obj[i].first, out);
                out.push_back(':');
                serializeNode(*node.obj[i].second, out);
            }
            out.push_back('}');
            break;
    }
}

template <typename T>
inline bool nodeIs(const JsonNode* node) {
    if (!node) return false;
    if constexpr (std::is_same_v<T, bool>) {
        return node->kind == JsonNode::Kind::Bool;
    } else if constexpr (std::is_integral_v<T>) {
        if (node->kind != JsonNode::Kind::Int) return false;
        if constexpr (std::is_unsigned_v<T>) {
            return node->ival >= 0 &&
                   static_cast<uint64_t>(node->ival) <= std::numeric_limits<T>::max();
        } else {
            return node->ival >= std::numeric_limits<T>::min() &&
                   node->ival <= std::numeric_limits<T>::max();
        }
    } else if constexpr (std::is_floating_point_v<T>) {
        // Distinguish JSON floats from JSON integers so missing integer checks
        // in callers (e.g. zentri_normalize) are caught faithfully.
        return node->kind == JsonNode::Kind::Float;
    } else if constexpr (std::is_same_v<T, const char*>) {
        return node->kind == JsonNode::Kind::String;
    } else if constexpr (std::is_same_v<T, JsonObject> || std::is_same_v<T, JsonObjectConst>) {
        return node->kind == JsonNode::Kind::Object;
    } else if constexpr (std::is_same_v<T, JsonArray> || std::is_same_v<T, JsonArrayConst>) {
        return node->kind == JsonNode::Kind::Array;
    } else {
        return false;
    }
}

template <typename T>
inline T nodeAs(const JsonNode* node) {
    if (!node) return T{};
    if constexpr (std::is_same_v<T, bool>) {
        if (node->kind == JsonNode::Kind::Bool) return node->bval;
        if (node->kind == JsonNode::Kind::Int) return node->ival != 0;
        return false;
    } else if constexpr (std::is_integral_v<T>) {
        if (node->kind == JsonNode::Kind::Int) return static_cast<T>(node->ival);
        if (node->kind == JsonNode::Kind::Float) return static_cast<T>(node->fval);
        return T{};
    } else if constexpr (std::is_floating_point_v<T>) {
        if (node->kind == JsonNode::Kind::Float) return static_cast<T>(node->fval);
        if (node->kind == JsonNode::Kind::Int) return static_cast<T>(node->ival);
        return T{};
    } else if constexpr (std::is_same_v<T, const char*>) {
        return node->kind == JsonNode::Kind::String ? node->sval.c_str() : nullptr;
    } else {
        return T{};
    }
}

}  // namespace detail

class JsonVariantConst {
public:
    JsonVariantConst() = default;
    explicit JsonVariantConst(std::shared_ptr<const detail::JsonNode> node)
        : node_(std::move(node)) {}

    bool isNull() const {
        return !node_ || node_->kind == detail::JsonNode::Kind::Null;
    }

    template <typename T>
    bool is() const {
        return detail::nodeIs<T>(node_.get());
    }

    template <typename T>
    T as() const {
        return detail::nodeAs<T>(node_.get());
    }

    JsonVariantConst operator[](const char* key) const {
        if (!node_) return JsonVariantConst();
        return JsonVariantConst(node_->findMember(key));
    }

    size_t size() const {
        if (!node_) return 0;
        if (node_->kind == detail::JsonNode::Kind::Array) return node_->arr.size();
        if (node_->kind == detail::JsonNode::Kind::Object) return node_->obj.size();
        return 0;
    }

    JsonVariantConst operator[](size_t index) const {
        if (!node_ || node_->kind != detail::JsonNode::Kind::Array ||
            index >= node_->arr.size()) {
            return JsonVariantConst();
        }
        return JsonVariantConst(node_->arr[index]);
    }

    bool containsKey(const char* key) const {
        return node_ && node_->findMember(key) != nullptr;
    }

    int operator|(int def) const { return is<int>() ? as<int>() : def; }
    long operator|(long def) const { return is<long>() ? as<long>() : def; }
    float operator|(float def) const {
        if (node_ && (node_->kind == detail::JsonNode::Kind::Float ||
                      node_->kind == detail::JsonNode::Kind::Int)) {
            return as<float>();
        }
        return def;
    }
    double operator|(double def) const {
        if (node_ && (node_->kind == detail::JsonNode::Kind::Float ||
                      node_->kind == detail::JsonNode::Kind::Int)) {
            return as<double>();
        }
        return def;
    }
    const char* operator|(const char* def) const {
        return is<const char*>() ? as<const char*>() : def;
    }

private:
    std::shared_ptr<const detail::JsonNode> node_;
    friend class JsonObjectConst;
    friend class JsonArrayConst;
};

class JsonObjectConst {
public:
    JsonObjectConst() = default;
    explicit JsonObjectConst(std::shared_ptr<const detail::JsonNode> node) {
        if (node && node->kind == detail::JsonNode::Kind::Object) {
            node_ = std::move(node);
        }
    }

    bool isNull() const { return !node_; }
    size_t size() const { return node_ ? node_->obj.size() : 0; }
    bool containsKey(const char* key) const {
        return node_ && node_->findMember(key) != nullptr;
    }
    JsonVariantConst operator[](const char* key) const {
        if (!node_) return JsonVariantConst();
        return JsonVariantConst(node_->findMember(key));
    }

private:
    std::shared_ptr<const detail::JsonNode> node_;
};

class JsonArrayConst {
public:
    JsonArrayConst() = default;
    explicit JsonArrayConst(std::shared_ptr<const detail::JsonNode> node) {
        if (node && node->kind == detail::JsonNode::Kind::Array) {
            node_ = std::move(node);
        }
    }

    bool isNull() const { return !node_; }
    size_t size() const { return node_ ? node_->arr.size() : 0; }
    JsonVariantConst operator[](size_t index) const {
        if (!node_ || index >= node_->arr.size()) return JsonVariantConst();
        return JsonVariantConst(node_->arr[index]);
    }

private:
    std::shared_ptr<const detail::JsonNode> node_;
};

class JsonArray;

class JsonVariant {
public:
    JsonVariant() = default;
    explicit JsonVariant(std::shared_ptr<detail::JsonNode> node)
        : node_(std::move(node)) {}
    JsonVariant(std::shared_ptr<detail::JsonNode> parentObj,
                std::string key,
                std::shared_ptr<detail::JsonNode> node)
        : parentObj_(std::move(parentObj)),
          key_(std::move(key)),
          node_(std::move(node)) {}

    bool isNull() const {
        return !node_ || node_->kind == detail::JsonNode::Kind::Null;
    }

    template <typename T>
    bool is() const {
        return detail::nodeIs<T>(node_.get());
    }

    template <typename T>
    T as() const {
        return detail::nodeAs<T>(node_.get());
    }

    operator JsonVariantConst() const {
        return JsonVariantConst(node_);
    }

    operator JsonObjectConst() const {
        return JsonObjectConst(node_);
    }

    operator JsonObject() const;
    operator JsonArray() const;
    operator JsonArrayConst() const {
        return JsonArrayConst(node_);
    }

    JsonVariant operator[](const char* key) {
        if (!node_) return JsonVariant();
        return JsonVariant(node_, key ? key : "", node_->findMember(key));
    }

    JsonVariantConst operator[](const char* key) const {
        if (!node_) return JsonVariantConst();
        return JsonVariantConst(node_->findMember(key));
    }

    size_t size() const {
        if (!node_) return 0;
        if (node_->kind == detail::JsonNode::Kind::Array) return node_->arr.size();
        if (node_->kind == detail::JsonNode::Kind::Object) return node_->obj.size();
        return 0;
    }

    JsonVariant operator[](size_t index) const {
        if (!node_ || node_->kind != detail::JsonNode::Kind::Array ||
            index >= node_->arr.size()) {
            return JsonVariant();
        }
        return JsonVariant(node_->arr[index]);
    }

    bool containsKey(const char* key) const {
        return node_ && node_->findMember(key) != nullptr;
    }

    void remove(const char* key) {
        if (!node_ || !key || node_->kind != detail::JsonNode::Kind::Object) return;
        auto& members = node_->obj;
        for (auto it = members.begin(); it != members.end(); ++it) {
            if (it->first == key) {
                members.erase(it);
                return;
            }
        }
    }

    JsonVariant& operator=(bool v) {
        auto target = ensureTarget();
        if (target) {
            target->kind = detail::JsonNode::Kind::Bool;
            target->bval = v;
        }
        return *this;
    }

    JsonVariant& operator=(int v) { return assignInt(v); }
    JsonVariant& operator=(long v) { return assignInt(static_cast<JsonInteger>(v)); }
    JsonVariant& operator=(long long v) { return assignInt(static_cast<JsonInteger>(v)); }
    JsonVariant& operator=(unsigned int v) { return assignInt(static_cast<JsonInteger>(v)); }

    JsonVariant& operator=(float v) { return assignFloat(static_cast<double>(v)); }
    JsonVariant& operator=(double v) { return assignFloat(v); }

    JsonVariant& operator=(const char* v) {
        auto target = ensureTarget();
        if (target) {
            if (!v) {
                target->kind = detail::JsonNode::Kind::Null;
            } else {
                target->kind = detail::JsonNode::Kind::String;
                target->sval = v;
            }
        }
        return *this;
    }

    JsonVariant& operator=(const String& v) {
        return (*this = v.c_str());
    }

    int operator|(int def) const { return is<int>() ? as<int>() : def; }
    long operator|(long def) const { return is<long>() ? as<long>() : def; }
    float operator|(float def) const {
        if (node_ && (node_->kind == detail::JsonNode::Kind::Float ||
                      node_->kind == detail::JsonNode::Kind::Int)) {
            return as<float>();
        }
        return def;
    }
    double operator|(double def) const {
        if (node_ && (node_->kind == detail::JsonNode::Kind::Float ||
                      node_->kind == detail::JsonNode::Kind::Int)) {
            return as<double>();
        }
        return def;
    }
    const char* operator|(const char* def) const {
        return is<const char*>() ? as<const char*>() : def;
    }

private:
    std::shared_ptr<detail::JsonNode> parentObj_;
    std::string key_;
    std::shared_ptr<detail::JsonNode> node_;

    std::shared_ptr<detail::JsonNode> ensureTarget() {
        if (node_) return node_;
        if (parentObj_ && !key_.empty()) {
            node_ = parentObj_->getOrCreateMember(key_.c_str());
        }
        return node_;
    }

    JsonVariant& assignInt(JsonInteger v) {
        auto target = ensureTarget();
        if (target) {
            target->kind = detail::JsonNode::Kind::Int;
            target->ival = v;
        }
        return *this;
    }

    JsonVariant& assignFloat(double v) {
        auto target = ensureTarget();
        if (target) {
            target->kind = detail::JsonNode::Kind::Float;
            target->fval = v;
        }
        return *this;
    }
};

class JsonObject {
public:
    JsonObject() = default;
    explicit JsonObject(std::shared_ptr<detail::JsonNode> node) {
        if (node && node->kind == detail::JsonNode::Kind::Object) {
            node_ = std::move(node);
        }
    }

    bool isNull() const { return !node_; }
    size_t size() const { return node_ ? node_->obj.size() : 0; }
    bool containsKey(const char* key) const {
        return node_ && node_->findMember(key) != nullptr;
    }

    JsonVariant operator[](const char* key) {
        if (!node_) return JsonVariant();
        return JsonVariant(node_, key ? key : "", node_->findMember(key));
    }

    JsonVariantConst operator[](const char* key) const {
        if (!node_) return JsonVariantConst();
        return JsonVariantConst(node_->findMember(key));
    }

    void remove(const char* key) {
        if (node_) JsonVariant(node_).remove(key);
    }

    operator JsonObjectConst() const { return JsonObjectConst(node_); }

private:
    std::shared_ptr<detail::JsonNode> node_;
};

class JsonArray {
public:
    JsonArray() = default;
    explicit JsonArray(std::shared_ptr<detail::JsonNode> node) {
        if (node && node->kind == detail::JsonNode::Kind::Array) {
            node_ = std::move(node);
        }
    }

    bool isNull() const { return !node_; }
    size_t size() const { return node_ ? node_->arr.size() : 0; }
    JsonVariant operator[](size_t index) const {
        if (!node_ || index >= node_->arr.size()) return JsonVariant();
        return JsonVariant(node_->arr[index]);
    }
    bool add(const char* s) {
        if (!node_) return false;
        auto elem = std::make_shared<detail::JsonNode>();
        if (s) {
            elem->kind = detail::JsonNode::Kind::String;
            elem->sval = s;
        }
        node_->arr.push_back(std::move(elem));
        return true;
    }

    operator JsonArrayConst() const { return JsonArrayConst(node_); }

private:
    std::shared_ptr<detail::JsonNode> node_;
};

inline JsonVariant::operator JsonObject() const {
    return JsonObject(node_);
}

inline JsonVariant::operator JsonArray() const {
    return JsonArray(node_);
}

class JsonDocument {
public:
    JsonDocument() : root_(std::make_shared<detail::JsonNode>()) {}

    void clear() { root_ = std::make_shared<detail::JsonNode>(); }

    template <typename T>
    bool is() const {
        return detail::nodeIs<T>(root_.get());
    }

    template <typename T>
    T as() const {
        return detail::nodeAs<T>(root_.get());
    }

    bool containsKey(const char* key) const {
        return root_ && root_->findMember(key) != nullptr;
    }

    JsonVariant operator[](const char* key) {
        return JsonVariant(root_, key ? key : "", root_->findMember(key));
    }

    JsonVariantConst operator[](const char* key) const {
        return JsonVariantConst(root_->findMember(key));
    }

    const std::shared_ptr<detail::JsonNode>& root() const { return root_; }
    void setRoot(std::shared_ptr<detail::JsonNode> r) { root_ = std::move(r); }

private:
    std::shared_ptr<detail::JsonNode> root_;
};

inline DeserializationError deserializeJson(JsonDocument& doc, const char* input) {
    if (!input) return DeserializationError::EmptyInput;
    std::shared_ptr<detail::JsonNode> root;
    detail::JsonParser parser(input, std::strlen(input));
    DeserializationError err = parser.parse(root);
    if (err == DeserializationError::Ok) doc.setRoot(std::move(root));
    else doc.clear();
    return err;
}

inline DeserializationError deserializeJson(JsonDocument& doc, const String& input) {
    std::shared_ptr<detail::JsonNode> root;
    detail::JsonParser parser(input.c_str(), input.length());
    DeserializationError err = parser.parse(root);
    if (err == DeserializationError::Ok) doc.setRoot(std::move(root));
    else doc.clear();
    return err;
}

inline size_t serializeJson(const JsonDocument& doc, String& out) {
    if (!doc.root()) return 0;
    std::string buf;
    detail::serializeNode(*doc.root(), buf);
    out.concat(buf.data(), static_cast<unsigned int>(buf.size()));
    return buf.size();
}
