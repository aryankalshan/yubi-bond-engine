#include "core/portfolio.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <exception>
#include <thread>

namespace bond {

const Curve& Market::select(const std::string& currency, const std::string& curve_id) const {
  if (!curve_id.empty()) {
    for (const Curve& c : curves)
      if (c.id == curve_id) {
        if (c.currency != currency)
          throw Diag("CURRENCY_MISMATCH",
                     "curve " + curve_id + " is in " + c.currency + ", bond is in " + currency,
                     "curve_id");
        return c;
      }
    throw Diag("MISSING_CURVE", "no curve named " + curve_id + " in the snapshot", "curve_id");
  }
  const Curve* only = nullptr;
  const Curve* preferred = nullptr;
  int matches = 0;
  for (const Curve& c : curves) {
    if (c.currency != currency) continue;
    ++matches;
    only = &c;
    if (c.is_default) preferred = &c;
  }
  if (preferred) return *preferred;
  if (matches == 1) return *only;
  throw Diag("MISSING_CURVE",
             matches == 0 ? "the snapshot has no curve in " + currency
                          : "several curves in " + currency + "; set curve_id or a default",
             "curve_id");
}

double scenario_shift(const Scenario& s, double t) {
  double bp = s.parallel_bp;
  const auto& n = s.tenor_bp;
  if (!n.empty()) {
    if (t <= n.front().years) {
      bp += n.front().bp;
    } else if (t >= n.back().years) {
      bp += n.back().bp;
    } else {
      size_t k = 0;
      while (n[k + 1].years < t) ++k;
      const double w = (t - n[k].years) / (n[k + 1].years - n[k].years);
      bp += (1.0 - w) * n[k].bp + w * n[k + 1].bp;
    }
  }
  return bp * 1e-4;
}

Curve shock_curve(const Curve& curve, const Scenario& s) {
  Curve out = curve;
  if (s.currency && *s.currency != curve.currency) return out;
  for (size_t i = 1; i < out.times.size(); ++i)
    out.log_df[i] = curve.log_df[i] - scenario_shift(s, curve.times[i]) * curve.times[i];
  return out;
}

namespace {

// A cash flow reduced to what a scenario needs.
struct Flow {
  double amount;
  double tau;  // years from settlement
  double w;
  size_t k;
};

struct Prepared {
  const Curve* curve = nullptr;
  size_t curve_index = 0;
  Interp settle{0, 0};
  std::vector<Flow> flows;
  bool closed = false;
};

double interpolate(const std::vector<double>& log_df, size_t k, double w) {
  return (1.0 - w) * log_df[k] + w * log_df[k + 1];
}

Prepared prepare(const Position& p, const Market& market, PositionResult& r) {
  Prepared out;
  const BondTerms& t = p.schedule->terms;
  r.currency = t.currency;
  const Curve& curve = market.select(t.currency, p.curve_id);
  r.curve_id = curve.id;
  out.curve = &curve;
  out.curve_index = static_cast<size_t>(&curve - market.curves.data());

  const Settled s = settle(*p.schedule, p.settlement);
  if (s.closed) {
    r.status = "CLOSED";
    out.closed = true;
    return out;
  }
  double z = p.z_spread;
  if (p.quote) {
    double dirty = p.quote->value;
    if (p.quote->type == "clean") dirty += s.accrued;
    if (p.quote->type == "yield") dirty = value_from_yield(s, p.quote->value).dirty;
    const Solve solve = implied_z_spread(s, curve, dirty);
    if (!solve.ok())
      throw Diag("SOLVE_FAILED", "cannot imply a z-spread from the quote: " + solve.status,
                 "quote");
    z = solve.value;
  }
  r.z_spread = z;
  r.base = value_from_curve(s, curve, z);
  r.base_value = r.base.dirty / 100.0 * p.quantity_face;
  r.dv01_value = r.base.risk.dv01 / 100.0 * p.quantity_face;
  if (!std::isfinite(r.base_value) || !std::isfinite(r.dv01_value))
    throw Diag("NON_FINITE_RESULT", "position value is outside the numerical range",
               "quantity_face");

  out.settle = curve.locate(p.settlement);
  const double t0 = curve.time(p.settlement);
  out.flows.reserve(s.flows.size());
  for (const Cashflow& c : s.flows) {
    if (!c.eligible()) continue;
    const Interp i = curve.locate(c.payment);
    out.flows.push_back({c.amount, curve.time(c.payment) - t0, i.w, i.k});
  }
  return out;
}

// Runs fn(i) for i in [0, n) on `workers` threads. Each index writes only its own slot.
template <class Fn>
void parallel_for(size_t n, unsigned workers, Fn&& fn) {
  workers = static_cast<unsigned>(std::min<size_t>(std::max(1u, workers), std::max<size_t>(n, 1)));
  if (workers == 1) {
    for (size_t i = 0; i < n; ++i) fn(i);
    return;
  }
  std::atomic<size_t> next{0};
  std::vector<std::exception_ptr> errors(workers);
  std::vector<std::thread> pool;
  const size_t chunk = std::max<size_t>(1, n / (workers * 16));
  for (unsigned w = 0; w < workers; ++w)
    pool.emplace_back([&, w] {
      try {
        for (size_t begin = next.fetch_add(chunk); begin < n; begin = next.fetch_add(chunk))
          for (size_t i = begin; i < std::min(n, begin + chunk); ++i) fn(i);
      } catch (...) {
        errors[w] = std::current_exception();
      }
    });
  for (std::thread& t : pool) t.join();
  for (const std::exception_ptr& e : errors)
    if (e) std::rethrow_exception(e);
}

double elapsed_ms(std::chrono::steady_clock::time_point from) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
}

CurrencyTotal& total_for(std::vector<CurrencyTotal>& totals, const std::string& currency) {
  for (CurrencyTotal& t : totals)
    if (t.currency == currency) return t;
  totals.push_back({currency});
  return totals.back();
}

}  // namespace

PortfolioResult run_portfolio(const std::vector<Position>& positions,
                              const std::vector<Scenario>& scenarios, const Market& market,
                              unsigned workers, PhaseTimes* times) {
  auto clock = std::chrono::steady_clock::now();
  const size_t np = positions.size();
  const size_t ns = scenarios.size();
  PortfolioResult out;
  out.positions.resize(np);
  out.values.resize(np * ns);
  std::vector<Prepared> prepared(np);

  // Shocked curve nodes, shared by every position on that curve.
  std::vector<std::vector<std::vector<double>>> shocked(ns);
  std::vector<std::vector<bool>> curve_in_domain(ns);
  for (size_t j = 0; j < ns; ++j)
    for (const Curve& c : market.curves) {
      auto nodes = shock_curve(c, scenarios[j]).log_df;
      bool valid = true;
      for (size_t k = 1; k < c.times.size(); ++k) {
        // -log_df / t must be in [kMinSpread, kMaxSpread]. Compare in log-DF
        // space so division round-off cannot reject an inclusive endpoint.
        valid = valid && std::isfinite(nodes[k]) && nodes[k] >= -kMaxSpread * c.times[k] &&
                nodes[k] <= -kMinSpread * c.times[k];
      }
      curve_in_domain[j].push_back(valid);
      shocked[j].push_back(std::move(nodes));
    }

  parallel_for(np, workers, [&](size_t i) {
    const Position& p = positions[i];
    PositionResult& r = out.positions[i];
    try {
      if (p.error) throw *p.error;
      prepared[i] = prepare(p, market, r);
    } catch (const Diag& d) {
      r.status = "FAILED";
      r.error = d;
      if (r.error->entity.empty()) r.error->entity = p.position_id;
      if (r.currency.empty() && p.schedule) r.currency = p.schedule->terms.currency;
    }
  });
  if (times) times->setup_ms = elapsed_ms(clock);
  clock = std::chrono::steady_clock::now();

  parallel_for(np, workers, [&](size_t i) {
    const PositionResult& r = out.positions[i];
    const Prepared& p = prepared[i];
    ScenarioValue* row = out.values.data() + i * ns;
    if (r.status == "FAILED") {
      for (size_t j = 0; j < ns; ++j) row[j].ok = false;
      return;
    }
    if (p.closed) return;
    for (size_t j = 0; j < ns; ++j) {
      if (!curve_in_domain[j][p.curve_index]) {
        row[j] = ScenarioValue{0, 0, 0, false};
        continue;
      }
      const Scenario& s = scenarios[j];
      const std::vector<double>& nodes = shocked[j][p.curve_index];
      const bool applies = !s.currency || *s.currency == r.currency;
      const double z = r.z_spread + (applies ? s.spread_bp * 1e-4 : 0.0);
      const double base = interpolate(nodes, p.settle.k, p.settle.w);
      double dirty = 0;
      for (const Flow& f : p.flows)
        dirty += f.amount * std::exp(interpolate(nodes, f.k, f.w) - base - z * f.tau);
      ScenarioValue& v = row[j];
      v.dirty = dirty;
      v.value = dirty / 100.0 * positions[i].quantity_face;
      v.change = v.value - r.base_value;
      v.ok = std::isfinite(v.value) && std::isfinite(v.change) && z >= kMinSpread && z <= kMaxSpread;
      if (!v.ok) v = ScenarioValue{0, 0, 0, false};
    }
  });
  if (times) times->valuation_ms = elapsed_ms(clock);
  clock = std::chrono::steady_clock::now();

  // Serial aggregation in input order keeps floating-point sums identical for any worker count.
  out.scenario_totals.resize(ns);
  for (size_t i = 0; i < np; ++i) {
    const PositionResult& r = out.positions[i];
    const bool failed = r.status == "FAILED";
    if (failed) ++out.failed_positions;
    bool scenario_failed = false;
    if (r.currency.empty()) {
      ++out.unknown_currency_failures;
    } else {
      CurrencyTotal& b = total_for(out.base_totals, r.currency);
      if (failed || !std::isfinite(b.value + r.base_value) ||
          !std::isfinite(b.dv01 + r.dv01_value)) {
        ++b.failed;
        out.complete = false;
      } else {
        ++b.included;
        b.value += r.base_value;
        b.dv01 += r.dv01_value;
      }
      for (size_t j = 0; j < ns; ++j) {
        const ScenarioValue& v = out.values[i * ns + j];
        CurrencyTotal& t = total_for(out.scenario_totals[j], r.currency);
        // A total that would overflow is reported as incomplete rather than as infinity.
        if (v.ok && std::isfinite(t.value + v.value) && std::isfinite(t.change + v.change)) {
          ++t.included;
          t.value += v.value;
          t.change += v.change;
        } else {
          ++t.failed;
          scenario_failed = true;
        }
      }
    }
    if (failed || scenario_failed) out.complete = false;
  }
  auto by_currency = [](const CurrencyTotal& a, const CurrencyTotal& b) {
    return a.currency < b.currency;
  };
  std::sort(out.base_totals.begin(), out.base_totals.end(), by_currency);
  for (auto& t : out.scenario_totals) std::sort(t.begin(), t.end(), by_currency);
  if (times) times->aggregation_ms = elapsed_ms(clock);
  return out;
}

}  // namespace bond
