#pragma once

#include <cstdint>
#include <map>
#include <stdexcept>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace traynest::json {

class Value;
class ParseError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

using Array = std::vector<Value>;
using Object = std::map<std::string, Value>;

class Value {
 public:
  enum class Type { Null, Bool, Number, String, Array, Object };

  Value() = default;
  Value(std::nullptr_t) {}
  Value(bool v);
  Value(double v);
  Value(int v);
  Value(std::int64_t v);
  Value(const char* v);
  Value(std::string v);
  Value(Array v);
  Value(Object v);

  Type GetType() const;
  bool IsNull() const;
  bool AsBool() const;
  double AsNumber() const;
  const std::string& AsString() const;
  const Array& AsArray() const;
  const Object& AsObject() const;

  Array& AsArray();
  Object& AsObject();

  std::string Serialize(bool pretty = false, int indent = 0) const;

 private:
  using Storage = std::variant<std::monostate, bool, double, std::string, Array, Object>;
  Storage data_{std::monostate{}};
};

Value Parse(std::string_view text);
std::string Serialize(const Value& v, bool pretty = false);

}  // namespace traynest::json