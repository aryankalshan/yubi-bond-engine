#include <cstring>
#include <iostream>

#include "test.hpp"

namespace test {

std::vector<Case>& registry() {
  static std::vector<Case> cases;
  return cases;
}

static int failures = 0;

void fail(const char* file, int line, const std::string& message) {
  ++failures;
  if (failures <= 40) std::cerr << "  " << file << ":" << line << ": " << message << "\n";
}

}  // namespace test

int main(int argc, char** argv) {
  int run = 0, failed = 0;
  for (const test::Case& c : test::registry()) {
    if (argc > 1 && !std::strstr(c.name, argv[1])) continue;
    const int before = test::failures;
    try {
      c.run();
    } catch (const bond::Diag& d) {
      test::fail(c.name, 0, "unexpected " + d.describe());
    } catch (const std::exception& e) {
      test::fail(c.name, 0, std::string("unexpected exception: ") + e.what());
    }
    ++run;
    if (test::failures != before) {
      ++failed;
      std::cerr << "FAIL " << c.name << "\n";
    }
  }
  std::cout << run << " tests, " << failed << " failed\n";
  return failed == 0 && run > 0 ? 0 : 1;
}
