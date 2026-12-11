// Observed demand from a discrete bid ladder: cumulative demand, arc elasticity, fills.
#pragma once
#include <optional>
#include <string>
#include <vector>

namespace bond {

struct Bid {
  std::string bidder;  // empty when not supplied
  double price = 0;
  double quantity = 0;  // incremental
};

struct Book {
  std::string id;
  std::string security_id;
  std::string currency;
  std::string quantity_unit;
  std::string price_basis;
  bool partial = false;  // the supplied bids are only part of the book
  std::vector<Bid> bids;
  std::vector<double> sizes;
};

struct Level {
  double price = 0;
  double quantity = 0;
  double cumulative = 0;
  std::vector<size_t> bids;  // indices into Book::bids, input order
};

// Elasticity of cumulative demand between two (price, quantity) points.
struct Elasticity {
  double price_from = 0, price_to = 0, quantity_from = 0, quantity_to = 0;
  std::optional<double> value;
  std::string status = "OK";
};

struct Allocation {
  std::string bidder;
  size_t bid_index = 0;
  double price = 0, bid_quantity = 0, allocated = 0;
};

struct Execution {
  double requested = 0, filled = 0, unfilled = 0;
  std::string status;  // FILLED, UNDERSUBSCRIBED, ZERO_SIZE, NO_BIDS
  std::optional<double> marginal_price;   // price of the last unit filled
  std::optional<double> clearing_price;   // uniform-price auction; only when fully subscribed
  std::optional<double> vwap;             // if every fill executes at its own bid
  std::optional<double> cutoff_ratio;     // pro-rata share of the marginal level
  std::optional<double> demand_at_marginal;  // cumulative demand at the marginal price
  std::vector<Allocation> allocations;    // by bid, in price priority then input order
};

std::vector<Level> demand_ladder(const Book& book);
Elasticity arc_elasticity(double p1, double q1, double p2, double q2);
std::vector<Elasticity> ladder_elasticities(const std::vector<Level>& levels);
Execution execute(const Book& book, const std::vector<Level>& levels, double size);
// Demand elasticity between the marginal prices reached by two sizes.
Elasticity size_elasticity(const Execution& a, const Execution& b);

}  // namespace bond
