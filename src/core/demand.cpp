#include "core/demand.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "util/error.hpp"

namespace bond {

std::vector<Level> demand_ladder(const Book& book) {
  std::vector<size_t> order(book.bids.size());
  std::iota(order.begin(), order.end(), size_t{0});
  std::stable_sort(order.begin(), order.end(),
                   [&](size_t a, size_t b) { return book.bids[a].price > book.bids[b].price; });
  std::vector<Level> levels;
  double cumulative = 0;
  for (const size_t i : order) {
    const Bid& bid = book.bids[i];
    if (levels.empty() || levels.back().price != bid.price) levels.push_back({bid.price, 0, 0, {}});
    levels.back().quantity += bid.quantity;
    levels.back().bids.push_back(i);
    cumulative += bid.quantity;
    if (!std::isfinite(cumulative))
      throw Diag("INVALID_BIDS", "total bid quantity is not representable", "bids", book.id);
    levels.back().cumulative = cumulative;
  }
  return levels;
}

Elasticity arc_elasticity(double p1, double q1, double p2, double q2) {
  Elasticity e{p1, p2, q1, q2, std::nullopt, "OK"};
  if (p1 == p2) {
    e.status = "UNDEFINED_PRICE_UNCHANGED";
  } else if (q1 + q2 <= 0) {
    e.status = "UNDEFINED_NO_DEMAND";
  } else {
    // Halve before adding so very large quantities cannot overflow.
    const double dq = (q2 - q1) / (0.5 * q1 + 0.5 * q2);
    const double dp = (p2 - p1) / (0.5 * p1 + 0.5 * p2);
    const double value = dq / dp;
    if (std::isfinite(value))
      e.value = value;
    else
      e.status = "UNDEFINED_NUMERICAL_RANGE";
  }
  return e;
}

std::vector<Elasticity> ladder_elasticities(const std::vector<Level>& levels) {
  std::vector<Elasticity> out;
  for (size_t i = 0; i + 1 < levels.size(); ++i)
    out.push_back(arc_elasticity(levels[i].price, levels[i].cumulative, levels[i + 1].price,
                                 levels[i + 1].cumulative));
  return out;
}

Execution execute(const Book& book, const std::vector<Level>& levels, double size) {
  if (!std::isfinite(size) || size < 0)
    throw Diag("INVALID_SIZE", "requested size must be zero or positive", "sizes", book.id);
  Execution x;
  x.requested = size;
  if (size == 0) {
    x.status = "ZERO_SIZE";
    return x;
  }
  const double total = levels.empty() ? 0.0 : levels.back().cumulative;
  if (total <= 0) {
    x.status = "NO_BIDS";
    x.unfilled = size;
    return x;
  }
  const double tolerance = 1e-12 * size;
  double remaining = size;
  double vwap = 0;  // running average, so price x quantity cannot overflow
  for (const Level& level : levels) {
    if (remaining <= tolerance) break;
    if (level.quantity <= 0) continue;
    const bool partial = level.quantity > remaining + tolerance;
    const double take = partial ? remaining : level.quantity;
    const double ratio = partial ? take / level.quantity : 1.0;
    for (const size_t i : level.bids) {
      const Bid& bid = book.bids[i];
      x.allocations.push_back({bid.bidder, i, bid.price, bid.quantity, bid.quantity * ratio});
    }
    x.filled += take;
    vwap += (level.price - vwap) * (take / x.filled);
    remaining -= take;
    x.marginal_price = level.price;
    x.cutoff_ratio = ratio;
    x.demand_at_marginal = level.cumulative;
  }
  x.filled = std::min({x.filled, size, total});
  x.vwap = vwap;
  if (size - x.filled <= tolerance) {
    x.status = "FILLED";
    x.filled = size <= total ? size : x.filled;
    x.clearing_price = x.marginal_price;
  } else {
    x.status = "UNDERSUBSCRIBED";
    x.unfilled = size - x.filled;
  }
  return x;
}

Elasticity size_elasticity(const Execution& a, const Execution& b) {
  Elasticity e;
  if (a.status != "FILLED" || b.status != "FILLED") {
    e.status = "UNDEFINED_SIZE_NOT_FILLED";
    return e;
  }
  return arc_elasticity(*a.marginal_price, *a.demand_at_marginal, *b.marginal_price,
                        *b.demand_at_marginal);
}

}  // namespace bond
