#include "json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {

constexpr int kMaxDepth = 128;

void append_utf8(std::string& out, unsigned code) {
    if (code <= 0x7F) {
        out.push_back(static_cast<char>(code));
    } else if (code <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (code >> 6)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else if (code <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (code >> 12)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (code >> 18)));
        out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
}

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    bool parse(JsonValue& out, std::string& error) {
        skip_ws();
        if (!parse_value(out, 0)) {
            error = error_;
            return false;
        }
        skip_ws();
        if (pos_ != text_.size()) {
            fail("лишние символы после JSON");
            error = error_;
            return false;
        }
        return true;
    }

private:
    bool fail(const char* message) {
        if (error_.empty()) {
            error_.assign(message);
            error_ += " (позиция ";
            error_ += std::to_string(pos_ + 1);
            error_ += ")";
        }
        return false;
    }

    void skip_ws() {
        while (pos_ < text_.size()) {
            const char ch = text_[pos_];
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool consume(char expected) {
        if (pos_ < text_.size() && text_[pos_] == expected) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool parse_value(JsonValue& out, int depth) {
        if (depth > kMaxDepth) {
            return fail("слишком большая вложенность JSON");
        }
        skip_ws();
        if (pos_ >= text_.size()) {
            return fail("неожиданный конец JSON");
        }
        const char ch = text_[pos_];
        if (ch == '{') {
            return parse_object(out, depth);
        }
        if (ch == '[') {
            return parse_array(out, depth);
        }
        if (ch == '"') {
            std::string value;
            if (!parse_string(value)) {
                return false;
            }
            out = JsonValue(std::move(value));
            return true;
        }
        if (ch == 't' && text_.substr(pos_, 4) == "true") {
            pos_ += 4;
            out = JsonValue(true);
            return true;
        }
        if (ch == 'f' && text_.substr(pos_, 5) == "false") {
            pos_ += 5;
            out = JsonValue(false);
            return true;
        }
        if (ch == 'n' && text_.substr(pos_, 4) == "null") {
            pos_ += 4;
            out = JsonValue();
            return true;
        }
        if (ch == '-' || (ch >= '0' && ch <= '9')) {
            return parse_number(out);
        }
        return fail("некорректное значение JSON");
    }

    bool parse_object(JsonValue& out, int depth) {
        ++pos_;
        JsonValue::Object object;
        skip_ws();
        if (consume('}')) {
            out = JsonValue(std::move(object));
            return true;
        }
        while (true) {
            skip_ws();
            std::string key;
            if (!parse_string(key)) {
                return false;
            }
            skip_ws();
            if (!consume(':')) {
                return fail("ожидается ':'");
            }
            JsonValue value;
            if (!parse_value(value, depth + 1)) {
                return false;
            }
            object.emplace_back(std::move(key), std::move(value));
            skip_ws();
            if (consume('}')) {
                out = JsonValue(std::move(object));
                return true;
            }
            if (!consume(',')) {
                return fail("ожидается ',' или '}'");
            }
        }
    }

    bool parse_array(JsonValue& out, int depth) {
        ++pos_;
        JsonValue::Array array;
        skip_ws();
        if (consume(']')) {
            out = JsonValue(std::move(array));
            return true;
        }
        while (true) {
            JsonValue value;
            if (!parse_value(value, depth + 1)) {
                return false;
            }
            array.push_back(std::move(value));
            skip_ws();
            if (consume(']')) {
                out = JsonValue(std::move(array));
                return true;
            }
            if (!consume(',')) {
                return fail("ожидается ',' или ']'");
            }
        }
    }

    bool parse_hex4(unsigned& value) {
        if (pos_ + 4 > text_.size()) {
            return fail("незавершённый \\u-код");
        }
        value = 0;
        for (int i = 0; i < 4; ++i) {
            const char ch = text_[pos_ + static_cast<std::size_t>(i)];
            unsigned digit = 0;
            if (ch >= '0' && ch <= '9') {
                digit = static_cast<unsigned>(ch - '0');
            } else if (ch >= 'a' && ch <= 'f') {
                digit = static_cast<unsigned>(ch - 'a' + 10);
            } else if (ch >= 'A' && ch <= 'F') {
                digit = static_cast<unsigned>(ch - 'A' + 10);
            } else {
                return fail("некорректный \\u-код");
            }
            value = (value << 4) | digit;
        }
        pos_ += 4;
        return true;
    }

    bool parse_string(std::string& out) {
        skip_ws();
        if (!consume('"')) {
            return fail("ожидается строка");
        }
        out.clear();
        while (pos_ < text_.size()) {
            const unsigned char ch = static_cast<unsigned char>(text_[pos_++]);
            if (ch == '"') {
                return true;
            }
            if (ch < 0x20) {
                return fail("управляющий символ в строке");
            }
            if (ch != '\\') {
                out.push_back(static_cast<char>(ch));
                continue;
            }
            if (pos_ >= text_.size()) {
                return fail("незавершённая escape-последовательность");
            }
            const char escaped = text_[pos_++];
            switch (escaped) {
            case '"':
                out.push_back('"');
                break;
            case '\\':
                out.push_back('\\');
                break;
            case '/':
                out.push_back('/');
                break;
            case 'b':
                out.push_back('\b');
                break;
            case 'f':
                out.push_back('\f');
                break;
            case 'n':
                out.push_back('\n');
                break;
            case 'r':
                out.push_back('\r');
                break;
            case 't':
                out.push_back('\t');
                break;
            case 'u': {
                unsigned code = 0;
                if (!parse_hex4(code)) {
                    return false;
                }
                if (code >= 0xD800 && code <= 0xDBFF) {
                    if (pos_ + 2 > text_.size() || text_[pos_] != '\\' || text_[pos_ + 1] != 'u') {
                        return fail("незавершённая суррогатная пара");
                    }
                    pos_ += 2;
                    unsigned low = 0;
                    if (!parse_hex4(low)) {
                        return false;
                    }
                    if (low < 0xDC00 || low > 0xDFFF) {
                        return fail("некорректная суррогатная пара");
                    }
                    code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                } else if (code >= 0xDC00 && code <= 0xDFFF) {
                    return fail("одиночный низкий суррогат");
                }
                append_utf8(out, code);
                break;
            }
            default:
                return fail("неизвестная escape-последовательность");
            }
        }
        return fail("незакрытая строка");
    }

    bool parse_number(JsonValue& out) {
        const std::size_t start = pos_;
        consume('-');
        if (pos_ >= text_.size()) {
            return fail("некорректное число");
        }
        if (text_[pos_] == '0') {
            ++pos_;
        } else if (text_[pos_] >= '1' && text_[pos_] <= '9') {
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
        } else {
            return fail("некорректное число");
        }
        if (pos_ < text_.size() && text_[pos_] == '.') {
            ++pos_;
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
                return fail("некорректная дробная часть");
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) {
                ++pos_;
            }
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
                return fail("некорректная экспонента");
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
        }
        const std::string token(text_.substr(start, pos_ - start));
        char* end = nullptr;
        const double value = std::strtod(token.c_str(), &end);
        if (end == nullptr || *end != '\0' || !std::isfinite(value)) {
            return fail("некорректное число");
        }
        out = JsonValue(value);
        return true;
    }

    std::string_view text_;
    std::size_t pos_ = 0;
    std::string error_;
};

void append_indent(std::string& out, int depth) {
    out.append(static_cast<std::size_t>(depth) * 2, ' ');
}

void stringify_value(const JsonValue& value, std::string& out, int depth, int indent) {
    switch (value.type()) {
    case JsonValue::Type::Null:
        out += "null";
        break;
    case JsonValue::Type::Bool:
        out += value.as_bool() ? "true" : "false";
        break;
    case JsonValue::Type::Number: {
        const double number = value.as_number();
        if (std::floor(number) == number && number >= -9007199254740992.0 &&
            number <= 9007199254740992.0) {
            out += std::to_string(static_cast<long long>(number));
        } else {
            char buf[64]{};
            std::snprintf(buf, sizeof(buf), "%.17g", number);
            out += buf;
        }
        break;
    }
    case JsonValue::Type::String:
        out += json_escape_string(value.as_string());
        break;
    case JsonValue::Type::Array: {
        const auto& array = value.as_array();
        if (array.empty()) {
            out += "[]";
            break;
        }
        out += '[';
        for (std::size_t i = 0; i < array.size(); ++i) {
            if (i != 0) {
                out += ',';
            }
            if (indent > 0) {
                out += '\n';
                append_indent(out, depth + 1);
            }
            stringify_value(array[i], out, depth + 1, indent);
        }
        if (indent > 0) {
            out += '\n';
            append_indent(out, depth);
        }
        out += ']';
        break;
    }
    case JsonValue::Type::Object: {
        const auto& object = value.as_object();
        if (object.empty()) {
            out += "{}";
            break;
        }
        out += '{';
        for (std::size_t i = 0; i < object.size(); ++i) {
            if (i != 0) {
                out += ',';
            }
            if (indent > 0) {
                out += '\n';
                append_indent(out, depth + 1);
            }
            out += json_escape_string(object[i].first);
            out += indent > 0 ? ": " : ":";
            stringify_value(object[i].second, out, depth + 1, indent);
        }
        if (indent > 0) {
            out += '\n';
            append_indent(out, depth);
        }
        out += '}';
        break;
    }
    }
}

}  // namespace

double JsonValue::as_number(double fallback) const noexcept {
    return type_ == Type::Number ? number_ : fallback;
}

long long JsonValue::as_int(long long fallback) const noexcept {
    if (type_ != Type::Number || !std::isfinite(number_)) {
        return fallback;
    }
    if (number_ < static_cast<double>(std::numeric_limits<long long>::min()) ||
        number_ > static_cast<double>(std::numeric_limits<long long>::max())) {
        return fallback;
    }
    return static_cast<long long>(number_);
}

const JsonValue* JsonValue::find(std::string_view key) const noexcept {
    if (type_ != Type::Object) {
        return nullptr;
    }
    for (const auto& entry : object_) {
        if (entry.first == key) {
            return &entry.second;
        }
    }
    return nullptr;
}

bool JsonValue::parse(std::string_view text, JsonValue& out, std::string& error) {
    error.clear();
    Parser parser(text);
    return parser.parse(out, error);
}

std::string JsonValue::stringify(const JsonValue& value, int indent) {
    std::string out;
    stringify_value(value, out, 0, indent);
    if (indent > 0) {
        out += '\n';
    }
    return out;
}

std::string json_escape_string(std::string_view text) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(text.size() + 2);
    out.push_back('"');
    for (const unsigned char ch : text) {
        switch (ch) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (ch < 0x20) {
                out += "\\u00";
                out.push_back(kHex[(ch >> 4) & 0x0F]);
                out.push_back(kHex[ch & 0x0F]);
            } else {
                out.push_back(static_cast<char>(ch));
            }
            break;
        }
    }
    out.push_back('"');
    return out;
}
