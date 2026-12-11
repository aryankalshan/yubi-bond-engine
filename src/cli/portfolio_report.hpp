#pragma once
#include <ostream>

#include "io/load.hpp"

namespace bond {

void write_portfolio(std::ostream& out, const Portfolio& portfolio,
                     const std::vector<Scenario>& scenarios, const Market& market,
                     const PortfolioResult& result, bool full_detail);

}  // namespace bond
