// JSON input contracts. Unknown keys are rejected so that typos cannot become defaults.
#pragma once
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/demand.hpp"
#include "core/portfolio.hpp"

namespace bond {

using CalendarSet = std::map<std::string, Calendar>;

struct LoadedBond {
  std::string id;
  std::optional<Schedule> schedule;
  std::optional<Diag> error;
};

struct Portfolio {
  std::string id;
  std::vector<Position> positions;  // schedule pointers refer into the bond list
};

CalendarSet load_calendars(const std::string& path);
// A bad bond is reported on its own entry; the other bonds still load.
std::vector<LoadedBond> load_bonds(const std::string& path, const CalendarSet& calendars);
Market load_market(const std::string& path);
std::map<std::string, Quote> load_quotes(const std::string& path);
std::vector<Scenario> load_scenarios(const std::string& path);
// `settlement` overrides the portfolio-level date; a position's own date overrides both.
Portfolio load_portfolio(const std::string& path, const std::vector<LoadedBond>& bonds,
                         const std::optional<Date>& settlement);
Book load_book(const std::string& path);

}  // namespace bond
