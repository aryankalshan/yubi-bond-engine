#include "util/json.hpp"

#include <charconv>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>

namespace bond::json {

const Value* Value::find(std::string_view key) const {
  for (const auto& [k, v] : object)
    if (k == key) return &v;
  return nullptr;
}

const char* Value::type_name() const {
  switch (type) {
    case Type::Null: return "null";
    case Type::Bool: return "boolean";
    case Type::Number: return "number";
    case Type::String: return "string";
    case Type::Array: return "array";
    case Type::Object: return "object";
  }
  return "unknown";
}

namespace {

constexpr int kMaxDepth = 100;

class Parser {
 public:
  Parser(std::string_view text, const std::string& source) : s_(text), source_(source) {}

  Value document() {
    skip_ws();
    Value v = value(0);
    skip_ws();
    if (pos_ != s_.size()) fail("unexpected content after the JSON document");
    return v;
  }

 private:
  [[noreturn]] void fail(const std::string& what) const {
    size_t line = 1, col = 1;
    for (size_t i = 0; i < pos_ && i < s_.size(); ++i) {
      if (s_[i] == '\n') {
        ++line;
        col = 1;
      } else {
        ++col;
      }
    }
    throw Diag("INVALID_JSON",
               what + " at line " + std::to_string(line) + ", column " + std::to_string(col), "",
               source_);
  }

  void skip_ws() {
    while (pos_ < s_.size() &&
           (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r'))
      ++pos_;
  }

  char peek() const { return pos_ < s_.size() ? s_[pos_] : '\0'; }

  void expect(char c) {
    if (peek() != c) fail(std::string("expected '") + c + "'");
    ++pos_;
  }

  void literal(std::string_view word) {
    if (s_.substr(pos_, word.size()) != word) fail("invalid literal");
    pos_ += word.size();
  }

  Value value(int depth) {
    if (depth > kMaxDepth) fail("nesting is too deep");
    Value v;
    switch (peek()) {
      case '{': {
        ++pos_;
        v.type = Value::Type::Object;
        std::set<std::string> seen;
        skip_ws();
        if (peek() == '}') {
          ++pos_;
          return v;
        }
        while (true) {
          skip_ws();
          if (peek() != '"') fail("expected a string key");
          std::string k = string();
          if (!seen.insert(k).second) fail("duplicate key '" + k + "'");
          skip_ws();
          expect(':');
          skip_ws();
          v.object.emplace_back(std::move(k), value(depth + 1));
          skip_ws();
          if (peek() == ',') {
            ++pos_;
            continue;
          }
          expect('}');
          return v;
        }
      }
      case '[': {
        ++pos_;
        v.type = Value::Type::Array;
        skip_ws();
        if (peek() == ']') {
          ++pos_;
          return v;
        }
        while (true) {
          skip_ws();
          v.array.push_back(value(depth + 1));
          skip_ws();
          if (peek() == ',') {
            ++pos_;
            continue;
          }
          expect(']');
          return v;
        }
      }
      case '"':
        v.type = Value::Type::String;
        v.string = string();
        return v;
      case 't':
        literal("true");
        v.type = Value::Type::Bool;
        v.boolean = true;
        return v;
      case 'f':
        literal("false");
        v.type = Value::Type::Bool;
        return v;
      case 'n':
        literal("null");
        return v;
      default:
        v.type = Value::Type::Number;
        v.number = number();
        return v;
    }
  }

  bool digit() const { return peek() >= '0' && peek() <= '9'; }

  double number() {
    const size_t start = pos_;
    if (peek() == '-') ++pos_;
    if (!digit()) fail("invalid value");
    if (peek() == '0') {
      ++pos_;
    } else {
      while (digit()) ++pos_;
    }
    if (peek() == '.') {
      ++pos_;
      if (!digit()) fail("invalid number");
      while (digit()) ++pos_;
    }
    if (peek() == 'e' || peek() == 'E') {
      ++pos_;
      if (peek() == '+' || peek() == '-') ++pos_;
      if (!digit()) fail("invalid exponent");
      while (digit()) ++pos_;
    }
    double out = 0.0;
    auto [ptr, ec] = std::from_chars(s_.data() + start, s_.data() + pos_, out);
    if (ec != std::errc() || ptr != s_.data() + pos_ || !std::isfinite(out))
      fail("number is outside the representable range");
    return out;
  }

  unsigned hex4() {
    unsigned code = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = peek();
      code <<= 4;
      if (c >= '0' && c <= '9') code |= static_cast<unsigned>(c - '0');
      else if (c >= 'a' && c <= 'f') code |= static_cast<unsigned>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') code |= static_cast<unsigned>(c - 'A' + 10);
      else fail("invalid unicode escape");
      ++pos_;
    }
    return code;
  }

  static void append_utf8(std::string& out, unsigned cp) {
    if (cp < 0x80) {
      out += static_cast<char>(cp);
    } else if (cp < 0x800) {
      out += static_cast<char>(0xC0 | (cp >> 6));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
      out += static_cast<char>(0xE0 | (cp >> 12));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (cp >> 18));
      out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    }
  }

  std::string string() {
    expect('"');
    std::string out;
    while (true) {
      if (pos_ >= s_.size()) fail("unterminated string");
      const char c = s_[pos_++];
      if (c == '"') return out;
      if (static_cast<unsigned char>(c) < 0x20) fail("control character in string");
      if (c != '\\') {
        const unsigned lead = static_cast<unsigned char>(c);
        if (lead >= 0x80) {
          const size_t start = pos_ - 1;
          unsigned cp = 0, minimum = 0;
          int remaining = 0;
          if (lead >= 0xC2 && lead <= 0xDF) {
            cp = lead & 0x1F; minimum = 0x80; remaining = 1;
          } else if (lead >= 0xE0 && lead <= 0xEF) {
            cp = lead & 0x0F; minimum = 0x800; remaining = 2;
          } else if (lead >= 0xF0 && lead <= 0xF4) {
            cp = lead & 0x07; minimum = 0x10000; remaining = 3;
          } else {
            fail("invalid UTF-8 in string");
          }
          for (int i = 0; i < remaining; ++i) {
            if (pos_ >= s_.size()) fail("incomplete UTF-8 in string");
            const unsigned next = static_cast<unsigned char>(s_[pos_++]);
            if ((next & 0xC0) != 0x80) fail("invalid UTF-8 continuation");
            cp = (cp << 6) | (next & 0x3F);
          }
          if (cp < minimum || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            fail("invalid UTF-8 code point");
          out.append(s_.substr(start, pos_ - start));
          continue;
        }
        out += c;
        continue;
      }
      const char e = peek();
      ++pos_;
      switch (e) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
          unsigned cp = hex4();
          if (cp >= 0xD800 && cp <= 0xDBFF) {
            literal("\\u");
            const unsigned low = hex4();
            if (low < 0xDC00 || low > 0xDFFF) fail("invalid surrogate pair");
            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
          } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
            fail("invalid surrogate pair");
          }
          append_utf8(out, cp);
          break;
        }
        default: fail("invalid escape");
      }
    }
  }

  std::string_view s_;
  std::string source_;
  size_t pos_ = 0;
};

}  // namespace

Value parse(std::string_view text, const std::string& source_name) {
  return Parser(text, source_name).document();
}

Value parse_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw Diag("FILE_NOT_FOUND", "cannot open input file", "", path);
  std::ostringstream buf;
  buf << in.rdbuf();
  if (in.bad()) throw Diag("FILE_READ_ERROR", "cannot read input file", "", path);
  const std::string contents = buf.str();
  std::string_view text = contents;
  // Windows editors and PowerShell often add a byte-order mark. RFC 8259 lets a parser
  // ignore one in UTF-8; UTF-16/32 files get a clear request to re-save as UTF-8.
  if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
  const bool wide_bom = text.starts_with("\xFF\xFE") || text.starts_with("\xFE\xFF");
  const bool wide_nul = text.size() >= 2 && (text[0] == '\0' || text[1] == '\0');
  if (wide_bom || wide_nul)
    throw Diag("INVALID_ENCODING",
               "file is UTF-16 or UTF-32; save it as UTF-8 (for example PowerShell: "
               "Set-Content -Encoding utf8)",
               "", path);
  return parse(text, path);
}

void Writer::newline() {
  if (!pretty_) return;
  out_.put('\n');
  for (size_t i = 0; i < has_items_.size(); ++i) out_.write("  ", 2);
}

void Writer::separator() {
  if (pending_key_) {
    pending_key_ = false;
    return;
  }
  if (!has_items_.empty()) {
    if (has_items_.back()) out_.put(',');
    has_items_.back() = true;
    newline();
  }
}

Writer& Writer::begin_object() {
  separator();
  out_.put('{');
  has_items_.push_back(false);
  return *this;
}

Writer& Writer::end_object() {
  const bool had = has_items_.back();
  has_items_.pop_back();
  if (had) newline();
  out_.put('}');
  if (has_items_.empty()) out_.put('\n');
  return *this;
}

Writer& Writer::begin_array() {
  separator();
  out_.put('[');
  has_items_.push_back(false);
  return *this;
}

Writer& Writer::end_array() {
  const bool had = has_items_.back();
  has_items_.pop_back();
  if (had) newline();
  out_.put(']');
  if (has_items_.empty()) out_.put('\n');
  return *this;
}

Writer& Writer::key(std::string_view k) {
  separator();
  raw_string(k);
  out_.put(':');
  if (pretty_) out_.put(' ');
  pending_key_ = true;
  return *this;
}

void Writer::raw_string(std::string_view s) {
  out_.put('"');
  for (const char c : s) {
    switch (c) {
      case '"': out_.write("\\\"", 2); break;
      case '\\': out_.write("\\\\", 2); break;
      case '\n': out_.write("\\n", 2); break;
      case '\r': out_.write("\\r", 2); break;
      case '\t': out_.write("\\t", 2); break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          static const char* hex = "0123456789abcdef";
          out_.write("\\u00", 4);
          out_.put(hex[(c >> 4) & 0xF]);
          out_.put(hex[c & 0xF]);
        } else {
          out_.put(c);
        }
    }
  }
  out_.put('"');
}

Writer& Writer::value(std::string_view v) {
  separator();
  raw_string(v);
  return *this;
}

Writer& Writer::value(double v) {
  if (!std::isfinite(v))
    throw Diag("NON_FINITE_RESULT", "a non-finite number cannot be written as a result");
  separator();
  if (v == 0.0) v = 0.0;  // normalise -0.0
  char buf[40];
  auto [ptr, ec] = std::to_chars(buf, buf + sizeof buf, v);
  out_.write(buf, ptr - buf);
  return *this;
}

Writer& Writer::value(int64_t v) {
  separator();
  out_ << v;
  return *this;
}

Writer& Writer::value(bool v) {
  separator();
  out_ << (v ? "true" : "false");
  return *this;
}

Writer& Writer::null() {
  separator();
  out_.write("null", 4);
  return *this;
}

}  // namespace bond::json
