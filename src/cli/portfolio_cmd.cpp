// portfolio, demand and the verification helpers (daycount, adjust).
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <thread>

#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "cli/portfolio_report.hpp"
#include "io/load.hpp"
#include "util/json.hpp"

namespace bond {

namespace {

using Clock = std::chrono::steady_clock;

double ms_since(Clock::time_point from) {
  return std::chrono::duration<double, std::milli>(Clock::now() - from).count();
}

void write_totals(json::Writer& w, const std::vector<CurrencyTotal>& totals, bool base,
                  int unknown) {
  w.key("by_currency").begin_array();
  for (const CurrencyTotal& t : totals) {
    const bool complete = t.failed == 0 && unknown == 0;
    w.begin_object();
    w.field("currency", t.currency).field("value", t.value);
    if (base)
      w.field("dv01_value", t.dv01);
    else
      w.field("change_vs_base", t.change);
    w.field("positions_included", t.included).field("positions_failed", t.failed);
    w.field("complete", complete);
    w.end_object();
  }
  w.end_array();
}

}  // namespace

void write_portfolio(std::ostream& out, const Portfolio& portfolio,
                     const std::vector<Scenario>& scenarios, const Market& market,
                     const PortfolioResult& r, bool full_detail) {
  json::Writer w(out, full_detail && r.values.size() <= 20000);
  w.begin_object();
  w.field("report", "portfolio_scenarios").field("engine_version", kVersion);
  w.field("portfolio_id", portfolio.id).field("snapshot_id", market.snapshot_id);
  w.field("status", r.complete ? "complete" : "partial");
  w.field("value_basis", "dirty price per 100 original face x quantity_face / 100");
  w.field("failed_positions", r.failed_positions);
  w.field("failed_positions_with_unknown_currency", r.unknown_currency_failures);
  if (portfolio.positions.empty()) w.field("note", "EMPTY_PORTFOLIO");

  const size_t ns = scenarios.size();
  w.key("base_totals").begin_object();
  write_totals(w, r.base_totals, true, r.unknown_currency_failures);
  w.end_object();
  w.key("scenario_totals").begin_array();
  for (size_t j = 0; j < ns; ++j) {
    w.begin_object();
    w.field("scenario_id", scenarios[j].id);
    write_totals(w, r.scenario_totals[j], false, r.unknown_currency_failures);
    w.end_object();
  }
  w.end_array();

  // Failures are always listed, whatever the detail level.
  w.key("errors").begin_array();
  for (size_t i = 0; i < r.positions.size(); ++i) {
    const PositionResult& p = r.positions[i];
    if (p.error) {
      w.begin_object();
      w.field("position_id", portfolio.positions[i].position_id);
      w.field("bond_id", portfolio.positions[i].bond_id);
      w.field("code", p.error->code).field("field", p.error->field);
      w.field("message", p.error->what());
      w.end_object();
      continue;
    }
    for (size_t j = 0; j < ns; ++j)
      if (!r.values[i * ns + j].ok) {
        w.begin_object();
        w.field("position_id", portfolio.positions[i].position_id);
        w.field("scenario_id", scenarios[j].id);
        w.field("code", "NON_FINITE_OR_OUT_OF_DOMAIN");
        w.field("message", "the shocked valuation is outside the supported numerical domain");
        w.end_object();
      }
  }
  w.end_array();

  if (full_detail) {
    w.key("positions").begin_array();
    for (size_t i = 0; i < r.positions.size(); ++i) {
      const PositionResult& p = r.positions[i];
      const Position& in = portfolio.positions[i];
      w.begin_object();
      w.field("position_id", in.position_id).field("bond_id", in.bond_id);
      w.field("status", p.status);
      if (p.status == "FAILED") {
        w.field("error_code", p.error->code);
        w.end_object();
        continue;
      }
      w.field("currency", p.currency).field("curve_id", p.curve_id);
      w.field("settlement_date", in.settlement.str()).field("quantity_face", in.quantity_face);
      w.key("base").begin_object();
      if (p.status == "CLOSED") {
        w.field("value", 0.0);
      } else {
        w.field("z_spread", p.z_spread);
        w.field("dirty_price", p.base.dirty).field("clean_price", p.base.clean);
        w.field("accrued_interest", p.base.accrued).field("value", p.base_value);
        w.field("effective_duration_years", p.base.risk.modified_duration);
        w.field("dv01_value", p.dv01_value);
      }
      w.end_object();
      w.key("scenarios").begin_array();
      for (size_t j = 0; j < ns; ++j) {
        const ScenarioValue& v = r.values[i * ns + j];
        w.begin_object();
        w.field("scenario_id", scenarios[j].id);
        if (!v.ok) {
          w.field("status", "FAILED");
        } else {
          w.field("dirty_price", v.dirty).field("value", v.value);
          w.field("change_vs_base", v.change);
        }
        w.end_object();
      }
      w.end_array();
      w.end_object();
    }
    w.end_array();
  }
  w.end_object();
}

int cmd_portfolio(const std::vector<std::string>& argv, std::ostream& out, std::ostream& err) {
  const Args args(argv, {"portfolio", "bonds", "calendars", "market", "scenarios", "settlement",
                         "workers", "detail", "timings"});
  const auto started = Clock::now();
  const unsigned hardware = std::max(1u, std::thread::hardware_concurrency());
  const unsigned workers = static_cast<unsigned>(args.integer("workers", hardware, 1, 256));
  const std::string detail = args.get("detail").value_or("full");
  if (detail != "full" && detail != "totals")
    throw Diag("USAGE", "--detail must be full or totals");
  const bool timings = args.on_off("timings", false);

  const CalendarSet calendars = load_calendars(args.require("calendars"));
  const std::vector<LoadedBond> bonds = load_bonds(args.require("bonds"), calendars);
  const Market market = load_market(args.require("market"));
  const std::vector<Scenario> scenarios = load_scenarios(args.require("scenarios"));
  std::optional<Date> settlement;
  if (const auto s = args.get("settlement")) settlement = Date::parse(*s);
  const Portfolio portfolio = load_portfolio(args.require("portfolio"), bonds, settlement);
  const double load_ms = ms_since(started);

  PhaseTimes phases;
  const PortfolioResult r =
      run_portfolio(portfolio.positions, scenarios, market, workers, &phases);
  for (size_t i = 0; i < r.positions.size(); ++i)
    if (r.positions[i].error)
      err << "position " << portfolio.positions[i].position_id << ": "
          << r.positions[i].error->describe() << "\n";

  const auto writing = Clock::now();
  write_portfolio(out, portfolio, scenarios, market, r, detail == "full");
  out.flush();
  if (!out) throw Diag("OUTPUT_ERROR", "could not write the result");
  if (timings) {
    char line[256];
    std::snprintf(line, sizeof line,
                  "timings_ms load=%.3f setup=%.3f valuation=%.3f aggregation=%.3f output=%.3f "
                  "total=%.3f workers=%u\n",
                  load_ms, phases.setup_ms, phases.valuation_ms, phases.aggregation_ms,
                  ms_since(writing), ms_since(started), workers);
    err << line;
  }
  return r.complete ? kExitOk : kExitPartial;
}

namespace {

void write_elasticity(json::Writer& w, const Elasticity& e, bool with_points) {
  w.field("status", e.status);
  if (with_points) {
    w.field("price_from", e.price_from).field("price_to", e.price_to);
    w.field("demand_from", e.quantity_from).field("demand_to", e.quantity_to);
  }
  if (e.value)
    w.field("arc_elasticity", *e.value);
  else
    w.null_field("arc_elasticity");
}

void optional_field(json::Writer& w, const char* key, const std::optional<double>& v) {
  if (v)
    w.field(key, *v);
  else
    w.null_field(key);
}

std::string num(const std::optional<double>& v) {
  if (!v) return "-";
  char buf[48];
  std::snprintf(buf, sizeof buf, "%.6g", *v);
  return buf;
}

}  // namespace

int cmd_demand(const std::vector<std::string>& argv, std::ostream& out, std::ostream&) {
  const Args args(argv, {"book", "sizes", "format"});
  const Book book = load_book(args.require("book"));
  std::vector<double> sizes = book.sizes;
  if (const auto list = args.get("sizes")) {
    sizes.clear();
    size_t from = 0;
    while (from <= list->size()) {
      const size_t comma = std::min(list->find(',', from), list->size());
      sizes.push_back(Args::parse_number(list->substr(from, comma - from), "sizes"));
      from = comma + 1;
    }
  }
  const std::string format = args.get("format").value_or("json");
  if (format != "json" && format != "text") throw Diag("USAGE", "--format must be json or text");

  const std::vector<Level> levels = demand_ladder(book);
  const std::vector<Elasticity> elasticities = ladder_elasticities(levels);
  std::vector<Execution> runs;
  for (const double s : sizes) runs.push_back(execute(book, levels, s));
  bool all_named = !book.bids.empty();
  for (const Bid& b : book.bids) all_named = all_named && !b.bidder.empty();
  const double total = levels.empty() ? 0.0 : levels.back().cumulative;
  const char* coverage_note =
      book.partial ? "PARTIAL BOOK: demand beyond the supplied bids is unknown, not zero"
                   : "book declared complete by the input";

  if (format == "text") {
    out << "Book " << book.id << " (" << book.security_id << ", " << book.currency << ", "
        << book.quantity_unit << "; " << book.price_basis << ")\n  " << coverage_note << "\n";
    out << "  price        quantity   cumulative   arc elasticity to next level\n";
    char line[200];
    for (size_t i = 0; i < levels.size(); ++i) {
      std::snprintf(line, sizeof line, "  %-10.6g %10.6g %12.6g   %s\n", levels[i].price,
                    levels[i].quantity, levels[i].cumulative,
                    i < elasticities.size() ? num(elasticities[i].value).c_str() : "-");
      out << line;
    }
    for (const Execution& x : runs)
      out << "  size " << num(x.requested) << ": " << x.status << ", filled " << num(x.filled)
          << ", unfilled " << num(x.unfilled) << ", marginal bid " << num(x.marginal_price)
          << ", uniform clearing price " << num(x.clearing_price) << ", pay-as-bid VWAP "
          << num(x.vwap) << "\n";
    for (size_t i = 0; i + 1 < runs.size(); ++i) {
      const Elasticity e = size_elasticity(runs[i], runs[i + 1]);
      out << "  demand elasticity between sizes " << num(runs[i].requested) << " and "
          << num(runs[i + 1].requested) << ": "
          << (e.value ? num(e.value) : e.status) << "\n";
    }
    return kExitOk;
  }

  json::Writer w(out);
  w.begin_object();
  w.field("report", "demand_and_auction").field("engine_version", kVersion);
  w.field("book_id", book.id).field("security_id", book.security_id);
  w.field("currency", book.currency).field("quantity_unit", book.quantity_unit);
  w.field("price_basis", book.price_basis);
  w.field("book_coverage", book.partial ? "partial" : "complete");
  w.field("coverage_note", coverage_note);
  w.field("total_demand_in_supplied_bids", total);
  w.field("elasticity_definition",
          "midpoint arc elasticity of cumulative demand: (dQ / mean Q) / (dP / mean P)");
  w.key("demand_curve").begin_array();
  for (const Level& l : levels) {
    w.begin_object();
    w.field("price", l.price).field("incremental_quantity", l.quantity);
    w.field("cumulative_quantity", l.cumulative).field("bid_count", static_cast<int>(l.bids.size()));
    w.end_object();
  }
  w.end_array();
  w.key("level_elasticity").begin_array();
  for (const Elasticity& e : elasticities) {
    w.begin_object();
    write_elasticity(w, e, true);
    w.end_object();
  }
  w.end_array();
  if (levels.size() < 2)
    w.field("level_elasticity_note", "UNDEFINED: at least two price levels are required");

  w.key("sizes").begin_array();
  for (const Execution& x : runs) {
    w.begin_object();
    w.field("requested", x.requested).field("status", x.status);
    w.field("filled", x.filled).field("unfilled", x.unfilled);
    optional_field(w, "marginal_bid_price", x.marginal_price);
    optional_field(w, "pay_as_bid_vwap", x.vwap);
    optional_field(w, "uniform_price_clearing_price", x.clearing_price);
    optional_field(w, "cutoff_pro_rata_ratio", x.cutoff_ratio);
    if (all_named) {
      w.key("allocations_by_bid").begin_array();
      for (const Allocation& al : x.allocations) {
        w.begin_object();
        w.field("bidder", al.bidder).field("input_row", static_cast<int>(al.bid_index));
        w.field("price", al.price).field("bid_quantity", al.bid_quantity);
        w.field("allocated", al.allocated);
        w.end_object();
      }
      w.end_array();
    } else {
      w.field("allocation_note", "bidder detail not supplied for every bid; level totals only");
    }
    w.end_object();
  }
  w.end_array();

  w.key("elasticity_between_sizes").begin_array();
  for (size_t i = 0; i + 1 < runs.size(); ++i) {
    const Elasticity e = size_elasticity(runs[i], runs[i + 1]);
    w.begin_object();
    w.field("size_from", runs[i].requested).field("size_to", runs[i + 1].requested);
    write_elasticity(w, e, e.value.has_value() || e.status == "UNDEFINED_PRICE_UNCHANGED");
    w.end_object();
  }
  w.end_array();
  w.end_object();
  return kExitOk;
}

namespace {

void probe_object(const json::Value& v, const std::set<std::string>& keys) {
  if (v.type != json::Value::Type::Object)
    throw Diag("INVALID_TYPE", "expected an object");
  for (const auto& [key, unused] : v.object) {
    (void)unused;
    if (!keys.count(key) && key != "description" && key != "notes")
      throw Diag("UNKNOWN_FIELD", "unknown field '" + key + "'", key);
  }
}

const json::Value* probe_field(const json::Value& v, const char* key,
                               json::Value::Type type, bool required = true) {
  const auto* field = v.find(key);
  if (!field && required) throw Diag("MISSING_FIELD", "required field is missing", key);
  if (field && field->type != type)
    throw Diag("INVALID_TYPE", "unexpected field type", key);
  return field;
}

}  // namespace

int cmd_daycount(const std::vector<std::string>& argv, std::ostream& out, std::ostream&) {
  const Args args(argv, {"input"});
  const json::Value doc = json::parse_file(args.require("input"));
  probe_object(doc, {"cases"});
  const auto* cases = probe_field(doc, "cases", json::Value::Type::Array);
  std::vector<double> fractions;
  for (const json::Value& c : cases->array) {
    probe_object(c, {"convention", "start", "end", "eom", "reference", "frequency"});
    const auto* conv = probe_field(c, "convention", json::Value::Type::String);
    const auto* start = probe_field(c, "start", json::Value::Type::String);
    const auto* end = probe_field(c, "end", json::Value::Type::String);
    const DayCount dc = parse_day_count(conv->string, "convention");
    const auto* eom = probe_field(c, "eom", json::Value::Type::Bool, false);
    std::vector<Date> grid;
    if (const auto* ref = probe_field(c, "reference", json::Value::Type::Array, false)) {
      for (const json::Value& d : ref->array) {
        if (d.type != json::Value::Type::String)
          throw Diag("INVALID_TYPE", "reference dates must be strings", "reference");
        const Date date = Date::parse(d.string);
        if (!grid.empty() && date <= grid.back())
          throw Diag("INVALID_REFERENCE_PERIOD", "reference dates must strictly increase", "reference");
        grid.push_back(date);
      }
    }
    const auto* freq = probe_field(c, "frequency", json::Value::Type::Number, false);
    if (freq && (freq->number < 1 || freq->number > std::numeric_limits<int>::max() ||
                 freq->number != std::floor(freq->number)))
      throw Diag("INVALID_FREQUENCY", "frequency must be a positive integer within int range", "frequency");
    const ReferenceGrid rg{&grid, freq ? static_cast<int>(freq->number) : 0};
    fractions.push_back(year_fraction(dc, Date::parse(start->string), Date::parse(end->string),
                                      eom && eom->boolean, rg));
  }
  json::Writer w(out, false);
  w.begin_object();
  w.key("fractions").begin_array();
  for (const double fraction : fractions) w.value(fraction);
  w.end_array();
  w.end_object();
  return kExitOk;
}

int cmd_adjust(const std::vector<std::string>& argv, std::ostream& out, std::ostream&) {
  const Args args(argv, {"calendars", "input"});
  const CalendarSet calendars = load_calendars(args.require("calendars"));
  const json::Value doc = json::parse_file(args.require("input"));
  probe_object(doc, {"calendar", "cases"});
  const auto* cases = probe_field(doc, "cases", json::Value::Type::Array);
  const auto* name = probe_field(doc, "calendar", json::Value::Type::String);
  const auto cal = calendars.find(name->string);
  if (cal == calendars.end()) throw Diag("MISSING_CALENDAR", "unknown calendar", "calendar");
  std::vector<std::string> dates;
  for (const json::Value& c : cases->array) {
    probe_object(c, {"date", "roll"});
    const auto* date = probe_field(c, "date", json::Value::Type::String);
    const auto* roll = probe_field(c, "roll", json::Value::Type::String);
    dates.push_back(cal->second.adjust(Date::parse(date->string), parse_roll(roll->string, "roll")).str());
  }
  json::Writer w(out, false);
  w.begin_object();
  w.key("dates").begin_array();
  for (const auto& date : dates) w.value(date);
  w.end_array();
  w.end_object();
  return kExitOk;
}

}  // namespace bond
