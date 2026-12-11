#pragma once
#include <stdexcept>
#include <string>

namespace bond {

// A diagnostic with a stable machine code, the affected field/row and the owning entity.
struct Diag : std::runtime_error {
  std::string code;
  std::string field;
  std::string entity;
  Diag(std::string code_, const std::string& message, std::string field_ = "",
       std::string entity_ = "")
      : std::runtime_error(message),
        code(std::move(code_)),
        field(std::move(field_)),
        entity(std::move(entity_)) {}

  std::string describe() const {
    std::string s = code;
    if (!entity.empty()) s += " [" + entity + "]";
    if (!field.empty()) s += " field '" + field + "'";
    return s + ": " + what();
  }
};

}  // namespace bond
