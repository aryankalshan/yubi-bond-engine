// F7, F8 and N1: demand, auction, scenarios and determinism.
#include <algorithm>

#include "core/demand.hpp"
#include "core/portfolio.hpp"
#include "test.hpp"

using namespace bond;
using test::curve;
using test::D;
using test::terms;
using test::weekends;

namespace {

Book book(std::vector<Bid> bids) {
  Book b;
  b.id = "B";
  b.bids = std::move(bids);
  return b;
}

}  // namespace

TEST(ladder_normalises_ties) {
  const Book b = book({{"a", 100, 10}, {"b", 101, 5}, {"c", 100, 20}, {"d", 99, 15}});
  const auto levels = demand_ladder(b);
  CHECK(levels.size() == 3);
  CHECK_NEAR(levels[0].price, 101, 0);
  CHECK_NEAR(levels[1].quantity, 30, 0);
  CHECK_NEAR(levels[2].cumulative, 50, 0);
  const auto e = ladder_elasticities(levels);
  // Q 5 -> 35 as P 101 -> 100: (30 / 20) / (-1 / 100.5)
  CHECK_NEAR(*e[0].value, (30.0 / 20.0) / (-1.0 / 100.5), 1e-12);
}

TEST(tied_cutoff_is_pro_rata) {
  const Book b = book({{"a", 101, 40}, {"b", 100, 30}, {"c", 100, 90}});
  const Execution x = execute(b, demand_ladder(b), 100);
  CHECK(x.status == "FILLED");
  CHECK_NEAR(*x.marginal_price, 100, 0);
  CHECK_NEAR(*x.clearing_price, 100, 0);
  CHECK_NEAR(*x.cutoff_ratio, 0.5, 1e-15);
  CHECK_NEAR(*x.vwap, (40 * 101 + 60 * 100) / 100.0, 1e-12);
  CHECK_NEAR(x.allocations[1].allocated, 15, 1e-12);
  CHECK_NEAR(x.allocations[2].allocated, 45, 1e-12);
  double total = 0;
  for (const auto& a : x.allocations) total += a.allocated;
  CHECK_NEAR(total, x.filled, 1e-12);
}

TEST(undersubscribed_empty_and_zero_size) {
  const Book b = book({{"a", 101, 40}});
  const auto levels = demand_ladder(b);
  const Execution x = execute(b, levels, 100);
  CHECK(x.status == "UNDERSUBSCRIBED");
  CHECK_NEAR(x.filled, 40, 0);
  CHECK_NEAR(x.unfilled, 60, 0);
  CHECK(!x.clearing_price);
  CHECK(execute(b, levels, 0).status == "ZERO_SIZE");
  CHECK(!execute(b, levels, 0).vwap);
  const Book empty = book({});
  CHECK(execute(empty, demand_ladder(empty), 10).status == "NO_BIDS");
  CHECK(ladder_elasticities(levels).empty());
  CHECK_DIAG(execute(b, levels, -1), "INVALID_SIZE");
}

TEST(flat_and_undefined_elasticity) {
  const Book b = book({{"a", 101, 0}, {"b", 100, 0}, {"c", 99, 10}, {"d", 98, 0}});
  const auto e = ladder_elasticities(demand_ladder(b));
  CHECK(e[0].status == "UNDEFINED_NO_DEMAND");
  CHECK(!e[0].value);
  CHECK(e[2].status == "OK");
  CHECK_NEAR(*e[2].value, 0.0, 0.0);  // flat interval
  CHECK(arc_elasticity(100, 5, 100, 10).status == "UNDEFINED_PRICE_UNCHANGED");
}

TEST(random_books_keep_invariants) {
  test::Rng rng{33};
  for (int i = 0; i < 3000; ++i) {
    std::vector<Bid> bids;
    const int n = rng.range(0, 12);
    for (int k = 0; k < n; ++k)
      bids.push_back({"x", 99.0 + rng.range(0, 6) * 0.25, rng.uniform(0, 50)});
    const Book b = book(bids);
    const auto levels = demand_ladder(b);
    for (size_t k = 1; k < levels.size(); ++k) {
      CHECK_MSG(levels[k].price < levels[k - 1].price, "seed 33 case " << i);
      CHECK_MSG(levels[k].cumulative >= levels[k - 1].cumulative, "seed 33 case " << i);
    }
    const double total = levels.empty() ? 0 : levels.back().cumulative;
    const double size = rng.range(0, 3) == 0 ? total : rng.uniform(0, 400);
    const Execution x = execute(b, levels, size);
    CHECK_MSG(x.filled <= size + 1e-9 && x.filled <= total + 1e-9, "seed 33 case " << i);
    CHECK_MSG(std::fabs(x.filled + x.unfilled - size) <= 1e-9, "seed 33 case " << i);
    double allocated = 0;
    for (const auto& a : x.allocations) {
      allocated += a.allocated;
      CHECK_MSG(a.allocated <= a.bid_quantity * (1 + 1e-12), "seed 33 case " << i);
    }
    CHECK_MSG(std::fabs(allocated - x.filled) <= 1e-9, "seed 33 case " << i);
    if (x.vwap) CHECK_MSG(*x.vwap >= *x.marginal_price - 1e-9, "seed 33 case " << i);
  }
}

namespace {

struct World {
  std::vector<Schedule> schedules;
  std::vector<Position> positions;
  std::vector<Scenario> scenarios;
  Market market;
};

World make_world(int n) {
  World w;
  w.market.snapshot_id = "S";
  w.market.curves = {curve("2026-12-11", 0.065, 0.0002)};
  Curve usd = curve("2026-12-11", 0.04);
  usd.id = "U";
  usd.currency = "USD";
  w.market.curves.push_back(usd);
  test::Rng rng{44};
  for (int i = 0; i < n; ++i) {
    BondTerms t = terms("2025-06-15", "2030-06-15", rng.uniform(0.02, 0.12));
    t.maturity = t.issue.add_months(12 * rng.range(3, 30), false);
    if (i % 3 == 0) t.currency = "USD";
    w.schedules.push_back(build_schedule(t, weekends()));
  }
  for (int i = 0; i < n; ++i) {
    Position p;
    p.position_id = "P" + std::to_string(i);
    p.bond_id = "T";
    p.quantity_face = (i % 7 == 0 ? -1 : 1) * rng.range(1, 1000) * 1000.0;
    p.settlement = D("2026-12-14");
    p.z_spread = rng.uniform(0, 0.03);
    p.schedule = &w.schedules[static_cast<size_t>(i)];
    w.positions.push_back(p);
  }
  const auto named = [](const char* id) {
    Scenario s;
    s.id = id;
    return s;
  };
  Scenario zero = named("zero"), up = named("up"), twist = named("twist"), wide = named("wide");
  up.parallel_bp = 100;
  twist.tenor_bp = {{2, -50}, {10, 50}};
  wide.spread_bp = 75;
  w.scenarios = {zero, up, twist, wide};
  return w;
}

}  // namespace

TEST(zero_shock_reproduces_base_and_totals_reconcile) {
  const World w = make_world(101);
  const PortfolioResult r = run_portfolio(w.positions, w.scenarios, w.market, 1);
  CHECK(r.complete);
  for (size_t i = 0; i < w.positions.size(); ++i) {
    CHECK(r.values[i * 4].dirty == r.positions[i].base.dirty);
    CHECK(r.values[i * 4].change == 0.0);
    CHECK(r.values[i * 4 + 1].dirty < r.positions[i].base.dirty);
    CHECK(r.values[i * 4 + 3].dirty < r.positions[i].base.dirty);
  }
  CHECK(r.base_totals.size() == 2);
  for (size_t j = 0; j < w.scenarios.size(); ++j)
    for (const CurrencyTotal& total : r.scenario_totals[j]) {
      double sum = 0;
      for (size_t i = 0; i < w.positions.size(); ++i)
        if (r.positions[i].currency == total.currency) {
          // Reconcile against each bond valued on its own with the shocked curve.
          const Curve& base = w.market.select(total.currency, "");
          const Settled s = settle(w.schedules[i], w.positions[i].settlement);
          const double spread = w.positions[i].z_spread + w.scenarios[j].spread_bp * 1e-4;
          const double dirty =
              value_from_curve(s, shock_curve(base, w.scenarios[j]), spread).dirty;
          CHECK_NEAR(r.values[i * 4 + j].dirty, dirty, 1e-11);
          sum += dirty / 100 * w.positions[i].quantity_face;
        }
      CHECK_NEAR(total.value, sum, 1e-6);
    }
}

TEST(results_do_not_depend_on_worker_count) {
  const World w = make_world(500);
  const PortfolioResult one = run_portfolio(w.positions, w.scenarios, w.market, 1);
  for (const unsigned workers : {2u, 3u, 8u, 64u}) {
    const PortfolioResult many = run_portfolio(w.positions, w.scenarios, w.market, workers);
    bool same = one.values.size() == many.values.size();
    for (size_t i = 0; same && i < one.values.size(); ++i)
      same = one.values[i].dirty == many.values[i].dirty &&
             one.values[i].value == many.values[i].value;
    for (size_t j = 0; same && j < w.scenarios.size(); ++j)
      for (size_t k = 0; k < one.scenario_totals[j].size(); ++k)
        same = same && one.scenario_totals[j][k].value == many.scenario_totals[j][k].value;
    CHECK_MSG(same, "workers " << workers);
  }
}

TEST(failed_positions_are_isolated) {
  World w = make_world(6);
  w.positions[1].error = Diag("UNKNOWN_BOND", "no such bond");
  w.positions[1].schedule = nullptr;
  w.positions[2].settlement = D("2020-01-01");
  w.positions[3].curve_id = "MISSING";
  const PortfolioResult r = run_portfolio(w.positions, w.scenarios, w.market, 3);
  CHECK(!r.complete);
  CHECK(r.failed_positions == 3);
  CHECK(r.unknown_currency_failures == 1);
  CHECK(r.positions[0].status == "OK" && r.positions[4].status == "OK");
  CHECK(r.positions[2].error->code == "SETTLEMENT_BEFORE_ISSUE");
  CHECK(r.positions[3].error->code == "MISSING_CURVE");
}

TEST(empty_portfolio_and_closed_positions) {
  World w = make_world(1);
  const PortfolioResult empty = run_portfolio({}, w.scenarios, w.market, 4);
  CHECK(empty.complete && empty.values.empty() && empty.base_totals.empty());
  w.positions[0].settlement = D("2099-01-01");
  const PortfolioResult closed = run_portfolio(w.positions, w.scenarios, w.market, 1);
  CHECK(closed.complete);
  CHECK(closed.positions[0].status == "CLOSED");
  CHECK(closed.values[1].value == 0.0);
}

TEST(overflowing_shock_is_flagged_not_serialised) {
  for (double bp : {-1e7, -99999.0, 100000.0}) {
    World w = make_world(3);
    Scenario wild;
    wild.id = "wild";
    wild.parallel_bp = bp;
    w.scenarios.push_back(wild);
    const PortfolioResult r = run_portfolio(w.positions, w.scenarios, w.market, 1);
    CHECK(!r.complete);
    for (size_t i = 0; i < w.positions.size(); ++i) {
      CHECK(r.values[i * 5].ok);
      const ScenarioValue& v = r.values[i * 5 + 4];
      CHECK(!v.ok && v.value == 0.0);
    }
    for (const CurrencyTotal& total : r.scenario_totals[4]) {
      CHECK(total.failed > 0 && total.included == 0);
    }
  }
  World w = make_world(6);
  Scenario usd;
  usd.id = "usd-invalid";
  usd.currency = "USD";
  usd.parallel_bp = -99999;
  const PortfolioResult filtered = run_portfolio(w.positions, {usd}, w.market, 4);
  CHECK(!filtered.complete);
  for (size_t i = 0; i < w.positions.size(); ++i) {
    CHECK(filtered.values[i].ok == (filtered.positions[i].currency != "USD"));
  }
  for (double rate : {kMinSpread, kMaxSpread}) {
    World boundary = make_world(3);
    for (Curve& c : boundary.market.curves)
      for (size_t k = 1; k < c.times.size(); ++k) c.log_df[k] = -rate * c.times[k];
    CHECK(run_portfolio(boundary.positions, {Scenario{}}, boundary.market, 1).complete);
  }
}

TEST(currency_filtered_shock_preserves_other_currencies) {
  World w = make_world(6);
  Scenario usd;
  usd.id = "usd-only";
  usd.currency = "USD";
  usd.parallel_bp = 100;
  usd.spread_bp = 50;
  const PortfolioResult r = run_portfolio(w.positions, {usd}, w.market, 3);
  CHECK(r.complete);
  for (size_t i = 0; i < w.positions.size(); ++i) {
    if (r.positions[i].currency == "INR") {
      CHECK(r.values[i].dirty == r.positions[i].base.dirty);
      CHECK(r.values[i].change == 0);
    } else {
      CHECK(r.values[i].dirty < r.positions[i].base.dirty);
    }
  }
}

TEST(exactly_offsetting_positions_have_zero_currency_totals) {
  World w = make_world(1);
  w.positions[0].quantity_face = 123456;
  Position short_position = w.positions[0];
  short_position.position_id = "offset";
  short_position.quantity_face = -123456;
  w.positions.push_back(short_position);
  const PortfolioResult r = run_portfolio(w.positions, w.scenarios, w.market, 64);
  CHECK(r.complete);
  CHECK(r.base_totals.size() == 1);
  CHECK_NEAR(r.base_totals[0].value, 0, 0);
  CHECK_NEAR(r.base_totals[0].dv01, 0, 0);
  for (const auto& totals : r.scenario_totals) {
    CHECK(totals.size() == 1);
    CHECK_NEAR(totals[0].value, 0, 0);
    CHECK_NEAR(totals[0].change, 0, 0);
  }
}
