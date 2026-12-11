#include <exception>

#include "cli/commands.hpp"
#include "util/error.hpp"

namespace bond {

namespace {

constexpr const char* kHelp = R"(bondengine - deterministic bond pricing, scenarios and auction demand

  analyze    --bonds F --calendars F --settlement DATE [--bond-id ID]
             [--market F [--curve-id ID] [--z-spread Z]]
             [--quotes F | --yield Y | --clean P | --dirty P] [--format json|text]
  schedule   --bonds F --calendars F [--bond-id ID]
  portfolio  --portfolio F --bonds F --calendars F --market F --scenarios F
             [--settlement DATE] [--workers N] [--detail full|totals] [--timings on]
  demand     --book F [--sizes 100,250] [--format json|text]
  demo       --data examples --out out
  generate   --bonds N --scenarios M --out DIR [--seed S]
  bench      --dir DIR [--workers N] [--repeat R] [--reference on|off]
  daycount   --input F            (verification helper)
  adjust     --calendars F --input F   (verification helper)
  version

Rates and yields are decimals; scenario shocks are basis points; prices are per 100
original face. Exit codes: 0 complete, 2 some items failed, 1 input or usage error.
)";

}  // namespace

int run_command(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
  if (args.empty()) {
    err << kHelp;
    return kExitError;
  }
  const std::string& command = args.front();
  const std::vector<std::string> rest(args.begin() + 1, args.end());
  try {
    if (command == "help" || command == "--help") {
      out << kHelp;
      return kExitOk;
    }
    if (command == "version") {
      out << "bondengine " << kVersion << "\n";
      return kExitOk;
    }
    if (command == "analyze") return cmd_analyze(rest, out, err);
    if (command == "schedule") return cmd_schedule(rest, out, err);
    if (command == "portfolio") return cmd_portfolio(rest, out, err);
    if (command == "demand") return cmd_demand(rest, out, err);
    if (command == "daycount") return cmd_daycount(rest, out, err);
    if (command == "adjust") return cmd_adjust(rest, out, err);
    if (command == "generate") return cmd_generate(rest, out, err);
    if (command == "bench") return cmd_bench(rest, out, err);
    if (command == "demo") return cmd_demo(rest, out, err);
    err << "USAGE: unknown command '" << command << "'\n" << kHelp;
  } catch (const Diag& d) {
    err << d.describe() << "\n";
  } catch (const std::exception& e) {
    err << "INTERNAL_ERROR: " << e.what() << "\n";
  }
  return kExitError;
}

}  // namespace bond
