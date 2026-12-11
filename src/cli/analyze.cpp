// analyze and schedule: where a price comes from.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

#include "cli/args.hpp"
#include "cli/commands.hpp"
#include "io/load.hpp"
#include "util/json.hpp"

namespace bond {

namespace {

struct Analysis {
  std::string id;
  std::string status = "OK";  // OK, CLOSED, PARTIAL, FAILED
  const Schedule* schedule = nullptr;
  std::optional<Diag> error;
  std::optional<Settled> settled;
  double outstanding = 0;

  std::optional<Quote> quote;
  std::optional<Valuation> by_yield;
  std::string yield_source;
  double yield = 0;
  std::optional<Diag> yield_error;

  std::optional<Valuation> by_curve;
  std::string curve_id;
  double z_spread = 0;
  std::optional<Diag> curve_error;

  std::optional<double> quote_dirty;
  std::optional<Solve> implied_ytm;
  std::optional<Solve> implied_z;
};

struct Request {
  Date settlement;
  const Market* market = nullptr;
  std::string curve_id;
  double z_spread = 0;
};

Analysis analyze(const LoadedBond& bond, const std::optional<Quote>& quote, const Request& rq) {
  Analysis a;
  a.id = bond.id;
  a.quote = quote;
  try {
    if (bond.error) throw *bond.error;
    a.schedule = &*bond.schedule;
    a.settled = settle(*a.schedule, rq.settlement);
    for (const PrincipalFlow& p : a.schedule->principal)
      if (p.payment > rq.settlement) a.outstanding += p.amount;
  } catch (const Diag& d) {
    a.status = "FAILED";
    a.error = d;
    return a;
  }
  const Settled& s = *a.settled;
  if (s.closed) {
    a.status = "CLOSED";
    return a;
  }

  if (quote) {
    try {
      double yield = quote->value;
      if (quote->type == "yield") {
        a.yield_source = "input_yield";
      } else {
        const double dirty = quote->type == "clean" ? quote->value + s.accrued : quote->value;
        a.quote_dirty = dirty;
        a.implied_ytm = implied_yield(s, dirty);
        a.yield_source = "implied_from_quote";
        if (!a.implied_ytm->ok()) a.status = "PARTIAL";
        yield = a.implied_ytm->value;
      }
      if (quote->type == "yield" || a.implied_ytm->ok()) {
        a.yield = yield;
        a.by_yield = value_from_yield(s, yield);
        if (quote->type == "yield") a.quote_dirty = a.by_yield->dirty;
      }
    } catch (const Diag& d) {
      a.yield_error = d;
      a.status = "PARTIAL";
    }
  }
  if (rq.market) {
    try {
      const Curve& curve = rq.market->select(a.schedule->terms.currency, rq.curve_id);
      a.curve_id = curve.id;
      a.z_spread = rq.z_spread;
      a.by_curve = value_from_curve(s, curve, rq.z_spread);
      if (a.quote_dirty) {
        a.implied_z = implied_z_spread(s, curve, *a.quote_dirty);
        if (!a.implied_z->ok()) a.status = "PARTIAL";
      }
    } catch (const Diag& d) {
      a.curve_error = d;
      a.status = "PARTIAL";
    }
  }
  return a;
}

void write_error(json::Writer& w, const Diag& d) {
  w.key("error").begin_object();
  w.field("code", d.code).field("field", d.field).field("entity", d.entity).field("message",
                                                                                 d.what());
  w.end_object();
}

void write_instrument(json::Writer& w, const BondTerms& t) {
  w.key("instrument").begin_object();
  w.field("type", bond_type_name(t.type)).field("currency", t.currency).field("face", t.face);
  w.field("issue_date", t.issue.str()).field("maturity_date", t.maturity.str());
  w.field("coupon_rate", t.coupon_rate).field("frequency", t.frequency);
  w.field("day_count", day_count_name(t.day_count));
  if (t.day_count == DayCount::Thirty360US) w.field("day_count_eom", t.day_count_eom);
  w.field("calendar", t.calendar_id);
  w.field("coupon_roll", roll_name(t.coupon_roll));
  w.field("redemption_roll", roll_name(t.redemption_roll));
  w.field("end_of_month", t.end_of_month);
  if (t.ex_coupon) {
    w.key("ex_coupon").begin_object();
    w.field("days", t.ex_coupon->days);
    w.field("day_type", t.ex_coupon->business_days ? "business" : "calendar");
    w.end_object();
  }
  w.end_object();
}

void write_risk(json::Writer& w, const Risk& r, const char* basis, bool yield_basis) {
  w.key("risk").begin_object();
  w.field("shock_basis", basis);
  if (yield_basis) {
    w.field("macaulay_duration_years", r.macaulay_duration);
    w.field("modified_duration_years", r.modified_duration);
    w.field("convexity_years_squared", r.convexity);
  } else {
    w.field("effective_duration_years", r.modified_duration);
    w.field("effective_convexity_years_squared", r.convexity);
  }
  w.field("dv01_per_100_face_price_fall_for_plus_1bp", r.dv01);
  w.end_object();
}

void write_solve(json::Writer& w, const char* name, const Solve& s) {
  w.key(name).begin_object();
  w.field("status", s.status);
  if (s.ok()) {
    w.field("value", s.value);
    w.field("price_residual_per_100", s.residual);
    w.field("iterations", s.iterations);
  } else {
    w.null_field("value");
  }
  w.end_object();
}

void write_cashflows(json::Writer& w, const Analysis& a) {
  const Settled& s = *a.settled;
  w.key("cashflows").begin_array();
  for (size_t i = 0; i < s.flows.size(); ++i) {
    const Cashflow& c = s.flows[i];
    w.begin_object();
    w.field("kind", c.kind == FlowKind::Coupon ? "coupon" : "principal");
    if (c.period) {
      w.field("accrual_start", c.period->start.str()).field("accrual_end", c.period->end.str());
      w.field("accrual_fraction", c.period->accrual_fraction);
      w.field("irregular_period", c.period->irregular);
      w.field("rate", c.period->rate);
      w.field("outstanding_principal_per_100", c.period->outstanding);
    }
    w.field("contractual_date", c.contractual.str()).field("payment_date", c.payment.str());
    if (c.period && c.period->ex_start) w.field("ex_coupon_from", c.period->ex_start->str());
    w.field("amount_per_100", c.amount);
    w.field("eligibility", eligibility_name(c.eligibility));
    if (c.eligible() && a.by_yield) {
      w.field("yield_time_years", a.by_yield->flow_time[i]);
      w.field("yield_discount_factor", a.by_yield->flow_discount[i]);
      w.field("yield_pv_per_100", a.by_yield->flow_pv[i]);
    }
    if (c.eligible() && a.by_curve) {
      w.field("curve_time_years", a.by_curve->flow_time[i]);
      w.field("curve_discount_factor", a.by_curve->flow_discount[i]);
      w.field("curve_pv_per_100", a.by_curve->flow_pv[i]);
    }
    w.end_object();
  }
  w.end_array();
}

void write_prices(json::Writer& w, const Valuation& v) {
  w.field("dirty_price", v.dirty).field("clean_price", v.clean);
  w.field("accrued_interest", v.accrued);
}

void write_analysis(json::Writer& w, const Analysis& a, const Request& rq) {
  w.begin_object();
  w.field("bond_id", a.id).field("status", a.status);
  if (a.error) {
    write_error(w, *a.error);
    w.end_object();
    return;
  }
  const BondTerms& t = a.schedule->terms;
  write_instrument(w, t);
  w.field("settlement_date", rq.settlement.str());
  w.field("price_basis", "per 100 original face");
  w.field("currency", t.currency);
  w.field("outstanding_principal_per_100", a.outstanding);
  w.field("accrued_interest", a.settled->accrued);
  write_cashflows(w, a);

  if (a.status == "CLOSED") {
    w.null_field("yield_valuation").null_field("curve_valuation");
    w.field("note", "no payments remain; yield and risk metrics are undefined");
    w.end_object();
    return;
  }
  if (a.quote) {
    w.key("quote").begin_object();
    w.field("type", a.quote->type).field("value", a.quote->value);
    if (a.quote_dirty) w.field("dirty_equivalent", *a.quote_dirty);
    w.end_object();
  }
  if (a.implied_ytm || a.implied_z) {
    w.key("implied").begin_object();
    if (a.implied_ytm) write_solve(w, "yield_to_maturity", *a.implied_ytm);
    if (a.implied_z) write_solve(w, "z_spread", *a.implied_z);
    w.field("z_spread_convention", "constant continuously compounded spread over zero rates");
    w.end_object();
  }
  if (a.by_yield || a.yield_error) {
    w.key("yield_valuation").begin_object();
    if (a.yield_error) {
      write_error(w, *a.yield_error);
    } else {
      w.field("source", a.yield_source);
      w.field("yield", a.yield).field("compounding_periods_per_year", t.frequency);
      w.field("time_basis", "quasi-coupon periods from settlement to payment date");
      write_prices(w, *a.by_yield);
      write_risk(w, a.by_yield->risk, "parallel change in the quoted periodic yield", true);
    }
    w.end_object();
  }
  if (a.by_curve || a.curve_error) {
    w.key("curve_valuation").begin_object();
    if (a.curve_error) {
      write_error(w, *a.curve_error);
    } else {
      w.field("snapshot_id", rq.market->snapshot_id).field("curve_id", a.curve_id);
      w.field("z_spread", a.z_spread);
      write_prices(w, *a.by_curve);
      write_risk(w, a.by_curve->risk, "parallel change in continuously compounded zero rates",
                 false);
    }
    w.end_object();
  }
  w.end_object();
}

std::string money(double v) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.6f", v);
  return buf;
}

void write_text(std::ostream& out, const Analysis& a, const Request& rq) {
  out << "\nBond " << a.id << "  [" << a.status << "]\n";
  if (a.error) {
    out << "  " << a.error->describe() << "\n";
    return;
  }
  const BondTerms& t = a.schedule->terms;
  out << "  " << bond_type_name(t.type) << " " << t.currency << ", " << day_count_name(t.day_count)
      << ", " << t.frequency << "/yr, settlement " << rq.settlement.str()
      << ", prices per 100 original face\n";
  char line[200];
  std::snprintf(line, sizeof line, "  %-9s %-10s %-10s %-10s %12s %12s  %s\n", "kind", "from", "to",
                "pays", "amount", "PV", "entitlement");
  out << line;
  const Valuation* v = a.by_yield ? &*a.by_yield : (a.by_curve ? &*a.by_curve : nullptr);
  for (size_t i = 0; i < a.settled->flows.size(); ++i) {
    const Cashflow& c = a.settled->flows[i];
    std::snprintf(line, sizeof line, "  %-9s %-10s %-10s %-10s %12.6f %12s  %s\n",
                  c.kind == FlowKind::Coupon ? "coupon" : "principal",
                  c.period ? c.period->start.str().c_str() : "",
                  c.period ? c.period->end.str().c_str() : c.contractual.str().c_str(),
                  c.payment.str().c_str(), c.amount,
                  v && c.eligible() ? money(v->flow_pv[i]).c_str() : "-",
                  eligibility_name(c.eligibility));
    out << line;
  }
  out << "  accrued interest " << money(a.settled->accrued) << "\n";
  auto block = [&](const char* name, const Valuation& x) {
    out << "  " << name << ": dirty " << money(x.dirty) << " - accrued " << money(x.accrued)
        << " = clean " << money(x.clean) << "\n    duration " << money(x.risk.modified_duration)
        << ", convexity " << money(x.risk.convexity) << ", DV01 " << money(x.risk.dv01) << "\n";
  };
  if (a.by_yield) {
    out << "  yield " << money(a.yield * 100) << "% (" << a.yield_source << ")\n";
    block("yield price (PV column)", *a.by_yield);
  }
  if (a.implied_ytm && !a.implied_ytm->ok())
    out << "  yield: no inverse (" << a.implied_ytm->status << ")\n";
  if (a.by_curve) block(("curve " + a.curve_id).c_str(), *a.by_curve);
  if (a.implied_z)
    out << (a.implied_z->ok()
                ? "  implied z-spread " + money(a.implied_z->value * 1e4) + " bp\n"
                : "  z-spread: no inverse (" + a.implied_z->status + ")\n");
  if (a.yield_error) out << "  " << a.yield_error->describe() << "\n";
  if (a.curve_error) out << "  " << a.curve_error->describe() << "\n";
}

std::vector<LoadedBond> load_selected(const Args& args) {
  const CalendarSet calendars = load_calendars(args.require("calendars"));
  std::vector<LoadedBond> bonds = load_bonds(args.require("bonds"), calendars);
  if (const auto id = args.get("bond-id")) {
    std::vector<LoadedBond> one;
    for (LoadedBond& b : bonds)
      if (b.id == *id) one.push_back(std::move(b));
    if (one.empty()) throw Diag("UNKNOWN_BOND", "no bond with that id", "bond-id", *id);
    one.resize(1);
    return one;
  }
  if (bonds.empty()) throw Diag("EMPTY_INPUT", "the bond file holds no bonds");
  return bonds;
}

int exit_code(size_t failed) { return failed == 0 ? kExitOk : kExitPartial; }

}  // namespace

int cmd_analyze(const std::vector<std::string>& argv, std::ostream& out, std::ostream& err) {
  const Args args(argv, {"bonds", "calendars", "bond-id", "settlement", "market", "curve-id",
                         "z-spread", "quotes", "yield", "clean", "dirty", "format"});
  const std::vector<LoadedBond> bonds = load_selected(args);

  Request rq;
  rq.settlement = Date::parse(args.require("settlement"));
  std::optional<Market> market;
  if (const auto path = args.get("market")) {
    market = load_market(*path);
    rq.market = &*market;
  } else if (args.get("z-spread") || args.get("curve-id")) {
    throw Diag("USAGE", "--z-spread and --curve-id need --market");
  }
  rq.curve_id = args.get("curve-id").value_or("");
  rq.z_spread = args.number("z-spread").value_or(0.0);

  std::optional<Quote> single;
  int given = args.get("quotes") ? 1 : 0;
  for (const char* type : {"yield", "clean", "dirty"})
    if (const auto v = args.number(type)) {
      single = Quote{type, *v};
      ++given;
    }
  if (given > 1) throw Diag("USAGE", "give only one of --quotes, --yield, --clean, --dirty");
  std::map<std::string, Quote> quotes;
  if (const auto path = args.get("quotes")) quotes = load_quotes(*path);
  // A quote that matches nothing is probably a typo in a bond id; refuse to drop it silently.
  if (!args.get("bond-id"))
    for (const auto& [id, quote] : quotes)
      if (std::none_of(bonds.begin(), bonds.end(), [&](const LoadedBond& b) { return b.id == id; }))
        throw Diag("UNKNOWN_BOND", "quote refers to a bond that is not in the bond file", "bond_id",
                   id);

  const std::string format = args.get("format").value_or("json");
  if (format != "json" && format != "text") throw Diag("USAGE", "--format must be json or text");

  std::vector<Analysis> results;
  for (const LoadedBond& b : bonds) {
    std::optional<Quote> q = single;
    if (const auto it = quotes.find(b.id); it != quotes.end()) q = it->second;
    results.push_back(analyze(b, q, rq));
  }

  size_t bad = 0;
  for (const Analysis& a : results) {
    if (a.status == "FAILED" || a.status == "PARTIAL") ++bad;
    if (a.error) err << a.error->describe() << "\n";
    if (a.yield_error) err << "[" << a.id << "] " << a.yield_error->describe() << "\n";
    if (a.curve_error) err << "[" << a.id << "] " << a.curve_error->describe() << "\n";
    if (a.implied_ytm && !a.implied_ytm->ok())
      err << "[" << a.id << "] no implied yield: " << a.implied_ytm->status << "\n";
    if (a.implied_z && !a.implied_z->ok())
      err << "[" << a.id << "] no implied z-spread: " << a.implied_z->status << "\n";
  }

  if (format == "text") {
    for (const Analysis& a : results) write_text(out, a, rq);
  } else {
    json::Writer w(out);
    w.begin_object();
    w.field("report", "bond_analysis").field("engine_version", kVersion);
    w.field("status", bad == 0 ? "complete" : "partial");
    w.key("results").begin_array();
    for (const Analysis& a : results) write_analysis(w, a, rq);
    w.end_array();
    w.end_object();
  }
  return exit_code(bad);
}

int cmd_schedule(const std::vector<std::string>& argv, std::ostream& out, std::ostream& err) {
  const Args args(argv, {"bonds", "calendars", "bond-id"});
  const std::vector<LoadedBond> bonds = load_selected(args);
  size_t bad = 0;
  json::Writer w(out);
  w.begin_object();
  w.field("report", "schedule").field("engine_version", kVersion);
  w.key("results").begin_array();
  for (const LoadedBond& b : bonds) {
    w.begin_object();
    w.field("bond_id", b.id);
    if (b.error) {
      ++bad;
      err << b.error->describe() << "\n";
      w.field("status", "FAILED");
      write_error(w, *b.error);
      w.end_object();
      continue;
    }
    const Schedule& s = *b.schedule;
    w.field("status", "OK");
    write_instrument(w, s.terms);
    w.key("coupon_periods").begin_array();
    for (const CouponPeriod& c : s.coupons) {
      w.begin_object();
      w.field("accrual_start", c.start.str()).field("accrual_end", c.end.str());
      w.field("payment_date", c.payment.str());
      if (c.ex_start) w.field("ex_coupon_from", c.ex_start->str());
      w.field("accrual_fraction", c.accrual_fraction).field("irregular_period", c.irregular);
      w.field("rate", c.rate).field("outstanding_principal_per_100", c.outstanding);
      w.field("coupon_per_100", c.amount);
      w.end_object();
    }
    w.end_array();
    w.key("principal").begin_array();
    for (const PrincipalFlow& p : s.principal) {
      w.begin_object();
      w.field("contractual_date", p.contractual.str()).field("payment_date", p.payment.str());
      w.field("amount_per_100", p.amount);
      w.end_object();
    }
    w.end_array();
    w.end_object();
  }
  w.end_array();
  w.end_object();
  return exit_code(bad);
}

}  // namespace bond
