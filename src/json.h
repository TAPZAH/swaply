#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

class JsonValue {
public:
    enum class Type {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object,
    };

    using Array = std::vector<JsonValue>;
    using Object = std::vector<std::pair<std::string, JsonValue>>;

    JsonValue() = default;
    explicit JsonValue(bool value) : type_(Type::Bool), bool_(value) {}
    explicit JsonValue(double value) : type_(Type::Number), number_(value) {}
    explicit JsonValue(long long value) : type_(Type::Number), number_(static_cast<double>(value)) {}
    explicit JsonValue(std::string value) : type_(Type::String), string_(std::move(value)) {}
    explicit JsonValue(Array value) : type_(Type::Array), array_(std::move(value)) {}
    explicit JsonValue(Object value) : type_(Type::Object), object_(std::move(value)) {}

    [[nodiscard]] Type type() const noexcept { return type_; }
    [[nodiscard]] bool is_null() const noexcept { return type_ == Type::Null; }
    [[nodiscard]] bool is_bool() const noexcept { return type_ == Type::Bool; }
    [[nodiscard]] bool is_number() const noexcept { return type_ == Type::Number; }
    [[nodiscard]] bool is_string() const noexcept { return type_ == Type::String; }
    [[nodiscard]] bool is_array() const noexcept { return type_ == Type::Array; }
    [[nodiscard]] bool is_object() const noexcept { return type_ == Type::Object; }

    [[nodiscard]] bool as_bool(bool fallback = false) const noexcept {
        return type_ == Type::Bool ? bool_ : fallback;
    }
    [[nodiscard]] double as_number(double fallback = 0.0) const noexcept;
    [[nodiscard]] long long as_int(long long fallback = 0) const noexcept;
    [[nodiscard]] const std::string& as_string() const noexcept { return string_; }
    [[nodiscard]] const Array& as_array() const noexcept { return array_; }
    [[nodiscard]] const Object& as_object() const noexcept { return object_; }

    [[nodiscard]] const JsonValue* find(std::string_view key) const noexcept;

    static bool parse(std::string_view text, JsonValue& out, std::string& error);
    [[nodiscard]] static std::string stringify(const JsonValue& value, int indent = 2);

private:
    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0.0;
    std::string string_;
    Array array_;
    Object object_;
};

[[nodiscard]] std::string json_escape_string(std::string_view text);
