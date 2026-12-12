// Seeded synthetic workloads and the benchmark that measures them.
#if __has_include(<sys/resource.h>)
#include <sys/resource.h>
#define BOND_HAVE_RUSAGE 1
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <thread>

#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "io/load.hpp"
#include "util/json.hpp"

namespace bond {

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

// splitmix64: identical sequences on every platform and standard library.
struct Rng {
  uint64_t state;
  uint64_t next() {
    uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
  }
  int range(int lo, int hi) { return lo + static_cast<int>(next() % static_cast<uint64_t>(hi - lo + 1)); }
};

std::ofstream open_output(const fs::path& p) {
  std::ofstream f(p, std::ios::binary);
  if (!f) throw Diag("OUTPUT_ERROR", "cannot write file", "", p.string());
  return f;
}

void write_calendar(const fs::path& dir) {
  auto f = open_output(dir / "calendars.json");
  json::Writer w(f);
  w.begin_object().key("calendars").begin_array().begin_object();
  w.field("id", "SYNTH").field("source", "synthetic benchmark calendar");
  w.field("coverage_start", "1990-01-01").field("coverage_end", "2110-12-31");
  w.key("weekend").begin_array().value("SAT").value("SUN").end_array();
  w.key("holidays").begin_array();
  for (int y = 1990; y <= 2110; ++y)
    for (const auto& [m, d] : {std::pair{1, 26}, {8, 15}, {10, 2}, {12, 25}})
      w.value(Date::from_ymd(y, m, d).str());
  w.end_array().end_object().end_array().end_object();
}

const Date kAsOf = Date::from_ymd(2026, 12, 11);
const Date kSettle = Date::from_ymd(2026, 12, 14);

void write_market(const fs::path& dir) {
  auto f = open_output(dir / "market.json");
  json::Writer w(f);
  w.begin_object().field("snapshot_id", "SYNTH-2026-12-11").field("as_of", kAsOf.str());
  w.key("curves").begin_array().begin_object();
  w.field("id", "SYNTH-INR").field("currency", "INR").field("time_basis", "ACT/365F");
  w.field("type", "spot").field("compounding", "semiannual").field("rate_unit", "percent");
  w.key("pillars").begin_array();
  const std::pair<int, double> pillars[] = {{3, 6.20},   {6, 6.32},   {12, 6.45},  {24, 6.58},
                                            {36, 6.68},  {60, 6.82},  {84, 6.93},  {120, 7.02},
                                            {180, 7.11}, {240, 7.16}, {300, 7.19}, {360, 7.20},
                                            {420, 7.21}, {480, 7.21}};
  for (const auto& [months, rate] : pillars) {
    w.begin_object().field("date", kAsOf.add_months(months, false).str()).field("rate", rate);
    w.end_object();
  }
  w.end_array().end_object().end_array().end_object();
}

struct Mix {
  long bonds = 0;
  long flows = 0;
  size_t max_flows = 0;
};

void write_bonds(const fs::path& dir, long n, Rng& rng) {
  auto f = open_output(dir / "bonds.json");
  json::Writer w(f, false);
  w.begin_object().key("bonds").begin_array();
  const char* day_counts[] = {"ACT/365F", "ACT/ACT ICMA", "30E/360",
                              "ACT/360",  "ACT/ACT ISDA", "30U/360"};
  for (long i = 0; i < n; ++i) {
    const int kind = static_cast<int>(i % 20);  // 10 fixed, 3 zero, 3 step, 4 amortizing
    const char* type = kind < 10 ? "fixed" : kind < 13 ? "zero" : kind < 16 ? "step" : "amortizing";
    const int frequency = std::vector<int>{1, 2, 2, 4}[static_cast<size_t>(rng.range(0, 3))];
    const int tenor = rng.range(2, 30);
    const int age_months = rng.range(1, std::min(5, tenor - 1) * 12);  // >= 1: issued before settlement
    const Date anchor = kAsOf.add_months(-age_months, false);
    const Ymd a = anchor.ymd();
    const Date issue = Date::from_ymd(a.year, a.month, rng.range(1, 28));
    const Date maturity = issue.add_months(tenor * 12, false);
    const int periods = tenor * frequency;
    auto coupon_date = [&](int k) { return issue.add_months(k * 12 / frequency, false); };
    const char* dc = day_counts[rng.range(0, 5)];
    w.begin_object();
    w.field("id", "B" + std::to_string(i)).field("type", type).field("currency", "INR");
    w.field("face", 100.0).field("issue_date", issue.str()).field("maturity_date", maturity.str());
    w.field("frequency", frequency).field("day_count", dc);
    if (std::string(dc) == "30U/360") w.field("day_count_eom", true);
    w.field("calendar", "SYNTH");
    if (kind >= 10 && kind < 13) {
      w.field("redemption_roll", "Following");
    } else {
      w.field("coupon_rate", rng.range(400, 1100) / 10000.0);
      w.field("coupon_roll", "ModifiedFollowing");
    }
    w.field("end_of_month", false);
    if (kind >= 13 && kind < 16) {
      w.key("step_schedule").begin_array().begin_object();
      w.field("from", coupon_date(periods / 2).str());
      w.field("rate", rng.range(400, 1200) / 10000.0);
      w.end_object().end_array();
    }
    if (kind >= 16) {
      // Equal annual paydowns over the last (up to five) years.
      const int count = std::min(tenor, 5);
      w.key("amortization").begin_array();
      for (int k = count - 1; k >= 0; --k) {
        w.begin_object().field("date", coupon_date(periods - k * frequency).str());
        w.field("amount", 100.0 / count);
        w.end_object();
      }
      w.end_array();
    }
    if (kind == 4) {
      w.key("ex_coupon").begin_object().field("days", 7).field("day_type", "calendar").end_object();
    }
    w.end_object();
  }
  w.end_array().end_object();
}

void write_positions(const fs::path& dir, long n, Rng& rng) {
  auto f = open_output(dir / "portfolio.json");
  json::Writer w(f, false);
  w.begin_object().field("portfolio_id", "SYNTH").field("settlement", kSettle.str());
  w.key("positions").begin_array();
  for (long i = 0; i < n; ++i) {
    w.begin_object();
    w.field("position_id", "P" + std::to_string(i)).field("bond_id", "B" + std::to_string(i));
    w.field("quantity_face", rng.range(1, 500) * 10000);
    w.field("z_spread", rng.range(0, 300) / 10000.0);
    w.end_object();
  }
  w.end_array().end_object();
}

void write_scenarios(const fs::path& dir, long m) {
  auto f = open_output(dir / "scenarios.json");
  json::Writer w(f, false);
  w.begin_object().key("scenarios").begin_array();
  for (long j = 0; j < m; ++j) {
    w.begin_object().field("id", "S" + std::to_string(j));
    if (j > 0) {  // S0 is the zero shock
      const int shift = static_cast<int>((j * 37) % 601) - 300;
      switch (j % 3) {
        case 1:
          w.field("parallel_bp", shift);
          break;
        case 2:
          w.key("tenor_shifts_bp").begin_array();
          w.begin_object().field("years", 2).field("bp", -shift / 4.0).end_object();
          w.begin_object().field("years", 10).field("bp", shift / 4.0).end_object();
          w.end_array();
          break;
        default:
          w.field("spread_bp", std::abs(shift));
      }
    }
    w.end_object();
  }
  w.end_array().end_object();
}

double percentile(std::vector<double> v, double p) {
  // Nearest-rank percentile.
  std::sort(v.begin(), v.end());
  const size_t rank = static_cast<size_t>(std::ceil(p / 100.0 * static_cast<double>(v.size())));
  return v[std::min(v.size() - 1, rank == 0 ? 0 : rank - 1)];
}

void write_distribution(json::Writer& w, const char* key, const std::vector<double>& samples,
                        const char* unit, bool raw_samples = false) {
  w.key(key).begin_object();
  w.field("unit", unit).field("samples", static_cast<int>(samples.size()));
  w.field("p50", percentile(samples, 50)).field("p95", percentile(samples, 95));
  w.field("p99", percentile(samples, 99));
  if (raw_samples) {
    w.key("samples_ms").begin_array();
    for (double sample : samples) w.value(sample);
    w.end_array();
  }
  w.end_object();
}

double ms_since(Clock::time_point from) {
  return std::chrono::duration<double, std::milli>(Clock::now() - from).count();
}

double ns_since(Clock::time_point from) {
  return std::chrono::duration<double, std::nano>(Clock::now() - from).count();
}

double peak_rss_mib() {
#ifdef BOND_HAVE_RUSAGE
  rusage u{};
  getrusage(RUSAGE_SELF, &u);
  return static_cast<double>(u.ru_maxrss) / 1024.0;
#else
  return 0.0;  // not measured on this platform
#endif
}

std::string cpu_model() {
  std::ifstream f("/proc/cpuinfo");
  std::string line;
  while (std::getline(f, line))
    if (line.rfind("model name", 0) == 0) return line.substr(line.find(':') + 2);
  return "unknown";
}

}  // namespace

int cmd_generate(const std::vector<std::string>& argv, std::ostream&, std::ostream& err) {
  const Args args(argv, {"bonds", "scenarios", "seed", "out"});
  const long n = args.integer("bonds", 1000, 1, 200000);
  const long m = args.integer("scenarios", 10, 1, 100000);
  Rng rng{static_cast<uint64_t>(args.integer("seed", 20261211, 0, 1000000000))};
  const fs::path dir = args.require("out");
  fs::create_directories(dir);
  write_calendar(dir);
  write_market(dir);
  write_bonds(dir, n, rng);
  write_positions(dir, n, rng);
  write_scenarios(dir, m);
  err << "generated " << n << " bonds and " << m << " scenarios in " << dir.string() << "\n";
  return kExitOk;
}

int cmd_bench(const std::vector<std::string>& argv, std::ostream& out, std::ostream&) {
  const Args args(argv, {"dir", "workers", "repeat", "reference", "kernel-samples"});
  const fs::path dir = args.require("dir");
  const unsigned hardware = std::max(1u, std::thread::hardware_concurrency());
  const unsigned workers = static_cast<unsigned>(args.integer("workers", hardware, 1, 256));
  const long repeat = args.integer("repeat", 30, 1, 10000);
  const long kernel_samples = args.integer("kernel-samples", 100000, 100, 10000000);
  const bool reference = args.on_off("reference", true);

  auto clock = Clock::now();
  const CalendarSet calendars = load_calendars((dir / "calendars.json").string());
  const std::vector<LoadedBond> bonds = load_bonds((dir / "bonds.json").string(), calendars);
  const Market market = load_market((dir / "market.json").string());
  const std::vector<Scenario> scenarios = load_scenarios((dir / "scenarios.json").string());
  const Portfolio portfolio =
      load_portfolio((dir / "portfolio.json").string(), bonds, std::nullopt);
  const double load_ms = ms_since(clock);
  if (portfolio.positions.empty() || scenarios.empty())
    throw Diag("EMPTY_INPUT", "benchmark needs positions and scenarios");

  // Workload description.
  std::vector<Settled> settled;
  size_t flows = 0, max_flows = 0, valid = 0;
  for (const Position& p : portfolio.positions) {
    if (p.error || !p.schedule) throw Diag("EMPTY_INPUT", "benchmark workload must be fully valid");
    settled.push_back(settle(*p.schedule, p.settlement));
    if (settled.back().closed) continue;
    size_t n = 0;
    for (const Cashflow& c : settled.back().flows) n += c.eligible() ? 1 : 0;
    flows += n;
    max_flows = std::max(max_flows, n);
    ++valid;
  }

  // Each position is priced off its own curve, exactly as the portfolio engine does.
  std::vector<const Curve*> curve_of;
  for (const Position& p : portfolio.positions)
    curve_of.push_back(&market.select(p.schedule->terms.currency, p.curve_id));

  // Single-bond kernels, one timed call per sample, cycling through the bonds.
  std::vector<double> price_ns, path_ns, solve_ns;
  double sink = 0;
  for (long i = 0; i < kernel_samples; ++i) {
    const size_t k = static_cast<size_t>(i) % settled.size();
    if (settled[k].closed) continue;
    const Curve& curve = *curve_of[k];
    auto t = Clock::now();
    const Valuation v = value_from_curve(settled[k], curve, 0.01);
    price_ns.push_back(ns_since(t));
    sink += v.dirty;
    if (i % 10 == 0) {
      t = Clock::now();
      const Settled s = settle(*portfolio.positions[k].schedule, portfolio.positions[k].settlement);
      sink += value_from_curve(s, curve, 0.01).dirty;
      path_ns.push_back(ns_since(t));
      t = Clock::now();
      sink += implied_yield(settled[k], v.dirty).value;
      solve_ns.push_back(ns_since(t));
    }
  }

  const size_t np = portfolio.positions.size();
  const size_t ns = scenarios.size();
  const double valuations = static_cast<double>(np) * static_cast<double>(ns);

  auto measure = [&](unsigned w, std::vector<double>& compute_ms, PortfolioResult& last,
                     PhaseTimes& phases) {
    for (long r = 0; r < repeat; ++r) {
      const auto t = Clock::now();
      last = run_portfolio(portfolio.positions, scenarios, market, w, &phases);
      compute_ms.push_back(ms_since(t));
    }
  };
  std::vector<double> single_ms, multi_ms;
  PortfolioResult single, multi;
  PhaseTimes single_phases, multi_phases;
  measure(1, single_ms, single, single_phases);
  measure(workers, multi_ms, multi, multi_phases);
  bool identical = true;
  for (size_t i = 0; i < single.values.size(); ++i)
    identical = identical && single.values[i].dirty == multi.values[i].dirty &&
                single.values[i].value == multi.values[i].value;
  const double rss_optimized = peak_rss_mib();

  // Reference mode: shock the curve and call the general pricer for every pair.
  double reference_ms = 0, max_difference = 0;
  if (reference) {
    const auto t = Clock::now();
    for (size_t j = 0; j < ns; ++j) {
      const Scenario& s = scenarios[j];
      std::vector<Curve> shocked;
      for (const Curve& c : market.curves) shocked.push_back(shock_curve(c, s));
      for (size_t i = 0; i < np; ++i) {
        if (settled[i].closed) continue;
        const size_t c = static_cast<size_t>(curve_of[i] - market.curves.data());
        const bool applies = !s.currency || *s.currency == curve_of[i]->currency;
        const double z = multi.positions[i].z_spread + (applies ? s.spread_bp * 1e-4 : 0.0);
        const double dirty = value_from_curve(settled[i], shocked[c], z).dirty;
        max_difference = std::max(max_difference, std::fabs(dirty - single.values[i * ns + j].dirty));
      }
    }
    reference_ms = ms_since(t);
  }

  json::Writer w(out);
  w.begin_object();
  w.field("report", "benchmark").field("engine_version", kVersion);
  w.key("machine").begin_object();
  w.field("cpu", cpu_model()).field("hardware_threads", static_cast<int>(hardware));
#ifdef __VERSION__
  w.field("compiler", __VERSION__);
#endif
  w.end_object();
  w.key("workload").begin_object();
  w.field("positions", static_cast<uint64_t>(np)).field("scenarios", static_cast<uint64_t>(ns));
  w.field("bond_scenario_valuations", valuations);
  w.field("average_eligible_cash_flows", valid ? static_cast<double>(flows) / valid : 0.0);
  w.field("maximum_eligible_cash_flows", static_cast<uint64_t>(max_flows));
  w.field("mix", "50% fixed, 15% zero, 15% step, 20% amortizing");
  w.end_object();
  w.field("input_load_and_schedule_ms", load_ms);
  w.key("single_bond").begin_object();
  write_distribution(w, "price_and_risk_kernel", price_ns, "ns");
  write_distribution(w, "settle_then_price", path_ns, "ns");
  write_distribution(w, "implied_yield_solve", solve_ns, "ns");
  w.end_object();
  auto describe = [&](const char* key, unsigned count, const std::vector<double>& ms,
                      const PhaseTimes& phases) {
    w.key(key).begin_object();
    w.field("workers", static_cast<int>(count));
    write_distribution(w, "compute_only", ms, "ms", true);
    w.field("last_run_setup_ms", phases.setup_ms);
    w.field("last_run_valuation_ms", phases.valuation_ms);
    w.field("last_run_aggregation_ms", phases.aggregation_ms);
    w.field("bond_scenarios_per_second_at_p50", valuations / (percentile(ms, 50) / 1000.0));
    w.end_object();
  };
  describe("single_worker", 1, single_ms, single_phases);
  describe("multi_worker", workers, multi_ms, multi_phases);
  w.field("identical_across_worker_counts", identical);
  w.field("peak_rss_mib_before_reference_mode", rss_optimized);
  if (reference) {
    w.key("reference_mode").begin_object();
    w.field("compute_ms", reference_ms);
    w.field("max_abs_dirty_price_difference_per_100", max_difference);
    w.end_object();
  }
  w.field("checksum", sink);
  w.end_object();
  return identical ? kExitOk : kExitError;
}

}  // namespace bond
