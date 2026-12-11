// Minimal strict JSON (RFC 8259) reader and deterministic streaming writer.
#pragma once
#include <cstdint>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "util/error.hpp"

namespace bond::json {

class Value {
 public:
  enum class Type { Null, Bool, Number, String, Array, Object };
  Type type = Type::Null;
  bool boolean = false;
  double number = 0.0;
  std::string string;
  std::vector<Value> array;
  std::vector<std::pair<std::string, Value>> object;  // file order preserved

  const Value* find(std::string_view key) const;
  const char* type_name() const;
};

// Rejects duplicate keys, trailing content, NaN/Infinity and nesting deeper than 100.
Value parse(std::string_view text, const std::string& source_name);
Value parse_file(const std::string& path);

class Writer {
 public:
  explicit Writer(std::ostream& out, bool pretty = true) : out_(out), pretty_(pretty) {}
  Writer& begin_object();
  Writer& end_object();
  Writer& begin_array();
  Writer& end_array();
  Writer& key(std::string_view k);
  Writer& value(std::string_view v);
  Writer& value(const std::string& v) { return value(std::string_view(v)); }
  Writer& value(const char* v) { return value(std::string_view(v)); }
  Writer& value(double v);  // throws Diag on non-finite input
  Writer& value(int64_t v);
  Writer& value(int v) { return value(static_cast<int64_t>(v)); }
  Writer& value(uint64_t v) { return value(static_cast<int64_t>(v)); }
  Writer& value(bool v);
  Writer& null();
  template <class T>
  Writer& field(std::string_view k, const T& v) {
    key(k);
    return value(v);
  }
  Writer& null_field(std::string_view k) {
    key(k);
    return null();
  }

 private:
  void separator();
  void newline();
  void raw_string(std::string_view s);
  std::ostream& out_;
  bool pretty_;
  bool pending_key_ = false;
  std::vector<bool> has_items_;
};

}  // namespace bond::json
