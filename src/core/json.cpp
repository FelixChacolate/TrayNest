#include "core/json.hpp"

#include <cstdio>
#include <charconv>
#include <sstream>

namespace traynest::json {
namespace {

struct Parser {
  std::string_view src;
  std::size_t i = 0;

  void SkipWs() {
    while (i < src.size() && (src[i] == ' ' || src[i] == '\t' || src[i] == '\n' ||
                              src[i] == '\r')) {
      ++i;
    }
  }

  char Peek() const {
    return i < src.size() ? src[i] : '\0';
  }

  char Take() {
    return i < src.size() ? src[i++] : '\0';
  }

  void Expect(char c) {
    if (Take() != c) {
      throw ParseError("unexpected character");
    }
  }

  std::string ParseString() {
    Expect('"');
    std::string out;
    while (i < src.size()) {
      char c = Take();
      if (c == '"') {
        return out;
      }
      if (c == '\\') {
        if (i >= src.size()) {
          throw ParseError("bad escape");
        }
        c = Take();
        switch (c) {
          case '"':
          case '\\':
          case '/':
            out.push_back(c);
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
            auto hex4 = [&]() -> std::uint32_t {
              std::uint32_t v = 0;
              for (int k = 0; k < 4; ++k) {
                const char h = Take();
                v <<= 4;
                if (h >= '0' && h <= '9') {
                  v |= static_cast<std::uint32_t>(h - '0');
                } else if (h >= 'a' && h <= 'f') {
                  v |= static_cast<std::uint32_t>(h - 'a' + 10);
                } else if (h >= 'A' && h <= 'F') {
                  v |= static_cast<std::uint32_t>(h - 'A' + 10);
                } else {
                  throw ParseError("bad unicode escape");
                }
              }
              return v;
            };
            std::uint32_t cp = hex4();
            if (cp >= 0xD800 && cp <= 0xDBFF) {
              if (Peek() != '\\') {
                throw ParseError("lone surrogate");
              }
              Take();
              if (Peek() != 'u') {
                throw ParseError("lone surrogate");
              }
              Take();
              const std::uint32_t low = hex4();
              if (low < 0xDC00 || low > 0xDFFF) {
                throw ParseError("bad surrogate pair");
              }
              cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
            }
            if (cp <= 0x7F) {
              out.push_back(static_cast<char>(cp));
            } else if (cp <= 0x7FF) {
              out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
              out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else if (cp <= 0xFFFF) {
              out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
              out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
              out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else {
              out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
              out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
              out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
              out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
            break;
          }
          default:
            throw ParseError("bad escape");
        }
      } else {
        out.push_back(c);
      }
    }
    throw ParseError("unterminated string");
  }

  Value ParseNumber() {
    const std::size_t start = i;
    if (Peek() == '-') {
      ++i;
    }
    while (i < src.size() && src[i] >= '0' && src[i] <= '9') {
      ++i;
    }
    if (i < src.size() && src[i] == '.') {
      ++i;
      while (i < src.size() && src[i] >= '0' && src[i] <= '9') {
        ++i;
      }
    }
    if (i < src.size() && (src[i] == 'e' || src[i] == 'E')) {
      ++i;
      if (i < src.size() && (src[i] == '+' || src[i] == '-')) {
        ++i;
      }
      while (i < src.size() && src[i] >= '0' && src[i] <= '9') {
        ++i;
      }
    }
    const std::string_view num = src.substr(start, i - start);
    double value = 0.0;
    const auto parsed = std::from_chars(num.data(), num.data() + num.size(), value);
    if (parsed.ec != std::errc{}) {
      throw ParseError("bad number");
    }
    return Value(value);
  }

  Value ParseValue() {
    SkipWs();
    const char c = Peek();
    if (c == '"') {
      return Value(ParseString());
    }
    if (c == '{') {
      return ParseObject();
    }
    if (c == '[') {
      return ParseArray();
    }
    if (c == 't') {
      if (src.substr(i, 4) == "true") {
        i += 4;
        return Value(true);
      }
      throw ParseError("bad literal");
    }
    if (c == 'f') {
      if (src.substr(i, 5) == "false") {
        i += 5;
        return Value(false);
      }
      throw ParseError("bad literal");
    }
    if (c == 'n') {
      if (src.substr(i, 4) == "null") {
        i += 4;
        return Value(nullptr);
      }
      throw ParseError("bad literal");
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
      return ParseNumber();
    }
    throw ParseError("unexpected token");
  }

  Value ParseArray() {
    Expect('[');
    Array arr;
    SkipWs();
    if (Peek() == ']') {
      Take();
      return Value(std::move(arr));
    }
    while (true) {
      arr.push_back(ParseValue());
      SkipWs();
      const char c = Take();
      if (c == ']') {
        break;
      }
      if (c != ',') {
        throw ParseError("expected , or ]");
      }
      SkipWs();
    }
    return Value(std::move(arr));
  }

  Value ParseObject() {
    Expect('{');
    Object obj;
    SkipWs();
    if (Peek() == '}') {
      Take();
      return Value(std::move(obj));
    }
    while (true) {
      SkipWs();
      if (Peek() != '"') {
        throw ParseError("expected string key");
      }
      std::string key = ParseString();
      SkipWs();
      Expect(':');
      obj.emplace(std::move(key), ParseValue());
      SkipWs();
      const char c = Take();
      if (c == '}') {
        break;
      }
      if (c != ',') {
        throw ParseError("expected , or }");
      }
    }
    return Value(std::move(obj));
  }
};

void AppendEscaped(std::string& out, std::string_view s) {
  out.push_back('"');
  for (unsigned char uc : s) {
    const char c = static_cast<char>(uc);
    switch (c) {
      case '"':
        out.append("\\\"");
        break;
      case '\\':
        out.append("\\\\");
        break;
      case '\b':
        out.append("\\b");
        break;
      case '\f':
        out.append("\\f");
        break;
      case '\n':
        out.append("\\n");
        break;
      case '\r':
        out.append("\\r");
        break;
      case '\t':
        out.append("\\t");
        break;
      default:
        if (uc < 0x20) {
          char buf[7];
          std::snprintf(buf, sizeof(buf), "\\u%04x", uc);
          out.append(buf);
        } else {
          out.push_back(c);
        }
    }
  }
  out.push_back('"');
}

void SerializeImpl(const Value& v, std::string& out, bool pretty, int indent) {
  switch (v.GetType()) {
    case Value::Type::Null:
      out.append("null");
      break;
    case Value::Type::Bool:
      out.append(v.AsBool() ? "true" : "false");
      break;
    case Value::Type::Number: {
      std::ostringstream oss;
      oss << v.AsNumber();
      out.append(oss.str());
      break;
    }
    case Value::Type::String:
      AppendEscaped(out, v.AsString());
      break;
    case Value::Type::Array: {
      out.push_back('[');
      const auto& arr = v.AsArray();
      for (std::size_t idx = 0; idx < arr.size(); ++idx) {
        if (pretty && idx > 0) {
          out.push_back(',');
        }
        if (pretty) {
          out.push_back('\n');
          out.append(static_cast<std::size_t>(indent + 2), ' ');
        } else if (idx > 0) {
          out.push_back(',');
        }
        SerializeImpl(arr[idx], out, pretty, indent + 2);
      }
      if (pretty && !arr.empty()) {
        out.push_back('\n');
        out.append(static_cast<std::size_t>(indent), ' ');
      }
      out.push_back(']');
      break;
    }
    case Value::Type::Object: {
      out.push_back('{');
      const auto& obj = v.AsObject();
      std::size_t idx = 0;
      for (const auto& [k, val] : obj) {
        if (pretty && idx > 0) {
          out.push_back(',');
        }
        if (pretty) {
          out.push_back('\n');
          out.append(static_cast<std::size_t>(indent + 2), ' ');
        } else if (idx > 0) {
          out.push_back(',');
        }
        AppendEscaped(out, k);
        out.append(pretty ? ": " : ":");
        SerializeImpl(val, out, pretty, indent + 2);
        ++idx;
      }
      if (pretty && !obj.empty()) {
        out.push_back('\n');
        out.append(static_cast<std::size_t>(indent), ' ');
      }
      out.push_back('}');
      break;
    }
  }
}

}  // namespace

Value::Value(bool v) : data_(v) {}
Value::Value(const char* v) : data_(std::string(v ? v : "")) {}
Value::Value(double v) : data_(v) {}
Value::Value(int v) : data_(static_cast<double>(v)) {}
Value::Value(std::int64_t v) : data_(static_cast<double>(v)) {}
Value::Value(std::string v) : data_(std::move(v)) {}
Value::Value(Array v) : data_(std::move(v)) {}
Value::Value(Object v) : data_(std::move(v)) {}

Value::Type Value::GetType() const {
  if (std::holds_alternative<std::monostate>(data_)) {
    return Type::Null;
  }
  if (std::holds_alternative<bool>(data_)) {
    return Type::Bool;
  }
  if (std::holds_alternative<double>(data_)) {
    return Type::Number;
  }
  if (std::holds_alternative<std::string>(data_)) {
    return Type::String;
  }
  if (std::holds_alternative<Array>(data_)) {
    return Type::Array;
  }
  return Type::Object;
}

bool Value::IsNull() const { return GetType() == Type::Null; }

bool Value::AsBool() const { return std::get<bool>(data_); }

double Value::AsNumber() const { return std::get<double>(data_); }

const std::string& Value::AsString() const { return std::get<std::string>(data_); }

const Array& Value::AsArray() const { return std::get<Array>(data_); }

const Object& Value::AsObject() const { return std::get<Object>(data_); }

Array& Value::AsArray() { return std::get<Array>(data_); }

Object& Value::AsObject() { return std::get<Object>(data_); }

std::string Value::Serialize(bool pretty, int indent) const {
  std::string out;
  SerializeImpl(*this, out, pretty, indent);
  return out;
}

Value Parse(std::string_view text) {
  Parser p{text};
  Value v = p.ParseValue();
  p.SkipWs();
  if (p.i != p.src.size()) {
    throw ParseError("trailing data");
  }
  return v;
}

std::string Serialize(const Value& v, bool pretty) { return v.Serialize(pretty); }

}  // namespace traynest::json