#pragma once
#include <ostream>
#include <string>
#include <vector>

namespace bond {

inline constexpr const char* kVersion = "1.0.0";

// Exit codes: 0 complete, 2 some items failed (results still written), 1 nothing usable.
inline constexpr int kExitOk = 0;
inline constexpr int kExitError = 1;
inline constexpr int kExitPartial = 2;

// Results go to `out`; diagnostics and timings go to `err`.
int run_command(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);

int cmd_analyze(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);
int cmd_schedule(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);
int cmd_portfolio(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);
int cmd_demand(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);
int cmd_daycount(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);
int cmd_adjust(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);
int cmd_generate(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);
int cmd_bench(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);
int cmd_demo(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);

}  // namespace bond
