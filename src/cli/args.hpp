// Strict "--name value" option parsing.
#pragma once
#include <charconv>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "util/error.hpp"

namespace bond {

class Args {
 public:
  Args(const std::vector<std::string>& argv, const std::set<std::string>& allowed) {
    for (size_t i = 0; i < argv.size(); i += 2) {
      const std::string& name = argv[i];
      if (name.rfind("--", 0) != 0 || !allowed.count(name.substr(2)))
        throw Diag("USAGE", "unknown option '" + name + "' (see bondengine help)");
      if (i + 1 >= argv.size()) throw Diag("USAGE", "option " + name + " needs a value");
      if (!values_.emplace(name.substr(2), argv[i + 1]).second)
        throw Diag("USAGE", "option " + name + " was given twice");
    }
  }
  std::optional<std::string> get(const std::string& name) const {
    const auto it = values_.find(name);
    return it == values_.end() ? std::nullopt : std::optional<std::string>(it->second);
  }
  std::string require(const std::string& name) const {
    const auto v = get(name);
    if (!v) throw Diag("USAGE", "missing required option --" + name);
    return *v;
  }
  std::optional<double> number(const std::string& name) const {
    const auto v = get(name);
    if (!v) return std::nullopt;
    return parse_number(*v, name);
  }
  bool on_off(const std::string& name, bool fallback) const {
    const auto v = get(name);
    if (!v) return fallback;
    if (*v != "on" && *v != "off")
      throw Diag("USAGE", "--" + name + " must be on or off");
    return *v == "on";
  }
  long integer(const std::string& name, long fallback, long lo, long hi) const {
    const auto v = number(name);
    if (!v) return fallback;
    if (*v != std::floor(*v) || *v < lo || *v > hi)
      throw Diag("USAGE", "--" + name + " must be a whole number from " + std::to_string(lo) +
                              " to " + std::to_string(hi));
    return static_cast<long>(*v);
  }
  static double parse_number(const std::string& s, const std::string& name) {
    double out = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    if (ec != std::errc() || ptr != s.data() + s.size() || !std::isfinite(out))
      throw Diag("USAGE", "--" + name + " needs a finite number, got '" + s + "'");
    return out;
  }

 private:
  std::map<std::string, std::string> values_;
};

}  // namespace bond
