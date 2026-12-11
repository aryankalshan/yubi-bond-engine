// One command that runs every sample workflow through the public command interface.
#include <filesystem>
#include <fstream>
#include <sstream>

#include "cli/args.hpp"
#include "cli/commands.hpp"

namespace bond {

namespace {

namespace fs = std::filesystem;

struct Step {
  std::string file;
  std::string title;
  std::vector<std::string> args;
  int expected = kExitOk;
};

std::string read_all(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::ostringstream s;
  s << f.rdbuf();
  return s.str();
}

}  // namespace

int cmd_demo(const std::vector<std::string>& argv, std::ostream& out, std::ostream& err) {
  const Args args(argv, {"data", "out"});
  const fs::path data = args.get("data").value_or("examples");
  const fs::path dir = args.get("out").value_or("out");
  if (!fs::exists(data / "bonds.json"))
    throw Diag("FILE_NOT_FOUND", "sample data directory has no bonds.json", "data", data.string());
  fs::create_directories(dir);
  auto in = [&](const char* name) { return (data / name).string(); };

  const std::vector<std::string> common = {"--calendars", in("calendars.json")};
  auto with = [&](std::vector<std::string> head) {
    head.insert(head.end(), common.begin(), common.end());
    return head;
  };
  auto portfolio = [&](const char* file, const std::string& workers) {
    return with({"portfolio", "--portfolio", in(file), "--bonds", in("bonds.json"), "--market",
                 in("market.json"), "--scenarios", in("scenarios.json"), "--workers", workers});
  };
  const std::string workload = (dir / "workload").string();

  const std::vector<Step> steps = {
      {"01-four-instruments.json", "price fixed, zero, step and amortizing bonds",
       with({"analyze", "--bonds", in("bonds.json"), "--market", in("market.json"), "--quotes",
             in("quotes.json"), "--settlement", "2026-12-14"})},
      {"02-price-trace.txt", "where one price comes from (text)",
       with({"analyze", "--bonds", in("bonds.json"), "--bond-id", "FIX-2031", "--market",
             in("market.json"), "--clean", "101.25", "--settlement", "2026-12-14", "--format",
             "text"})},
      {"03-edge-schedules.json", "month-end leap February, long/short stubs, opposite rolls",
       with({"schedule", "--bonds", in("bonds_edge.json")})},
      {"04-pending-payment.txt", "holiday-adjusted coupon still pending after accrual end",
       with({"analyze", "--bonds", in("bonds_edge.json"), "--bond-id", "OPPOSITE-ROLLS", "--yield",
             "0.07", "--settlement", "2027-08-15", "--format", "text"})},
      {"05-ex-coupon.txt", "ex-coupon settlement with negative accrued interest",
       with({"analyze", "--bonds", in("bonds_edge.json"), "--bond-id", "EX-COUPON", "--yield",
             "0.07", "--settlement", "2027-03-10", "--format", "text"})},
      {"06-negative-yield-and-spread.json", "negative yield and negative z-spread",
       with({"analyze", "--bonds", in("bonds.json"), "--bond-id", "ZERO-2029", "--market",
             in("market.json"), "--clean", "100.8", "--settlement", "2026-12-14"})},
      {"06b-negative-rate-curve.json", "negative-rate curve with discount factors above one",
       with({"analyze", "--bonds", in("bonds.json"), "--bond-id", "FIX-2031", "--market",
             in("market_negative_rates.json"), "--settlement", "2026-12-14"})},
      {"07-invalid-bonds.json", "malformed bonds are diagnosed, valid ones still price",
       with({"analyze", "--bonds", in("bonds_invalid.json"), "--yield", "0.07", "--settlement",
             "2026-12-14"}),
       kExitPartial},
      {"08-demand.txt", "bid ladder at several sizes, tied cutoff, undersubscription",
       {"demand", "--book", in("book.json"), "--format", "text"}},
      {"09-demand.json", "the same auction as machine-readable output",
       {"demand", "--book", in("book.json")}},
      {"10-portfolio.json", "portfolio under rate, curve-shape and spread shocks (1 worker)",
       portfolio("portfolio.json", "1")},
      {"11-portfolio-4-workers.json", "the same portfolio with 4 workers",
       portfolio("portfolio.json", "4")},
      {"12-portfolio-mixed.json", "failed positions stay visible; valid ones are valued",
       portfolio("portfolio_mixed.json", "2"), kExitPartial},
      {"13-generate.log", "synthetic 1,000 x 10 workload",
       {"generate", "--bonds", "1000", "--scenarios", "10", "--out", workload}},
      {"14-benchmark.json", "quick benchmark of that workload",
       {"bench", "--dir", workload, "--repeat", "10", "--kernel-samples", "20000"}},
  };

  bool all_ok = true;
  for (const Step& step : steps) {
    std::ostringstream result, diagnostics;
    const int code = run_command(step.args, result, diagnostics);
    // Commands that only report on stderr (generate) keep that text in their result file.
    std::ofstream(dir / step.file, std::ios::binary)
        << (result.str().empty() ? diagnostics.str() : result.str());
    if (!diagnostics.str().empty() && !result.str().empty())
      std::ofstream(dir / (step.file + ".diagnostics.txt"), std::ios::binary) << diagnostics.str();
    const bool ok = code == step.expected;
    all_ok = all_ok && ok;
    out << (ok ? "PASS " : "FAIL ") << step.file << "  " << step.title << " (exit " << code
        << ")\n";
    if (!ok) err << diagnostics.str();
    if (step.file.ends_with(".txt")) out << result.str() << "\n";
  }
  const bool same =
      read_all(dir / "10-portfolio.json") == read_all(dir / "11-portfolio-4-workers.json");
  out << (same ? "PASS " : "FAIL ") << "1-worker and 4-worker portfolio output is byte-identical\n";
  all_ok = all_ok && same;
  out << (all_ok ? "\nAll sample workflows completed. Results are in "
                 : "\nSome sample workflows failed. See ")
      << dir.string() << "\n";
  return all_ok ? kExitOk : kExitError;
}

}  // namespace bond
