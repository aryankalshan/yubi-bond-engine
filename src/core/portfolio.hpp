// Scenario repricing of a portfolio; results are independent of the worker count.
#pragma once
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/valuation.hpp"
#include "util/error.hpp"

namespace bond {

struct TenorShift {
  double years;
  double bp;
};

struct Scenario {
  std::string id;
  double parallel_bp = 0;
  std::vector<TenorShift> tenor_bp;  // strictly increasing years
  double spread_bp = 0;
  std::optional<std::string> currency;  // restrict to one currency's curve
};

struct Quote {
  std::string type;  // "clean", "dirty" or "yield"
  double value = 0;
};

struct Market {
  std::string snapshot_id;
  std::vector<Curve> curves;

  // The named curve, or the only/default curve for the currency.
  const Curve& select(const std::string& currency, const std::string& curve_id) const;
};

struct Position {
  std::string position_id;
  std::string bond_id;
  double quantity_face = 0;
  Date settlement;
  std::string curve_id;  // optional
  double z_spread = 0;
  std::optional<Quote> quote;  // implies the spread held across scenarios
  const Schedule* schedule = nullptr;
  std::optional<Diag> error;  // set by the loader when the position cannot be used
};

struct ScenarioValue {
  double dirty = 0;
  double value = 0;
  double change = 0;
  bool ok = true;
};

struct PositionResult {
  std::string status = "OK";  // OK, CLOSED, FAILED
  std::optional<Diag> error;
  std::string currency;
  std::string curve_id;
  double z_spread = 0;
  Valuation base;
  double base_value = 0;
  double dv01_value = 0;
};

struct CurrencyTotal {
  std::string currency;
  double value = 0;
  double change = 0;
  double dv01 = 0;  // base only
  int included = 0;
  int failed = 0;
};

struct PortfolioResult {
  std::vector<PositionResult> positions;
  // values[position * scenarios + scenario]
  std::vector<ScenarioValue> values;
  std::vector<CurrencyTotal> base_totals;                  // sorted by currency
  std::vector<std::vector<CurrencyTotal>> scenario_totals;  // per scenario
  int failed_positions = 0;
  int unknown_currency_failures = 0;
  bool complete = true;
};

struct PhaseTimes {
  double setup_ms = 0;
  double valuation_ms = 0;
  double aggregation_ms = 0;
};

PortfolioResult run_portfolio(const std::vector<Position>& positions,
                              const std::vector<Scenario>& scenarios, const Market& market,
                              unsigned workers, PhaseTimes* times = nullptr);

// Zero-rate shift (decimal) of a scenario at curve time t.
double scenario_shift(const Scenario& s, double t);
// The curve after a scenario's rate shocks (spread shocks are applied at valuation).
Curve shock_curve(const Curve& curve, const Scenario& s);

}  // namespace bond
