#include "io/load.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>

#include "util/json.hpp"

namespace bond {

namespace {

using json::Value;
using Type = Value::Type;

// Typed access to one JSON object; done() rejects keys that were never read.
class Obj {
 public:
  Obj(const Value& v, std::string path, std::string entity)
      : v_(v), path_(std::move(path)), entity_(std::move(entity)) {
    if (v.type != Type::Object)
      throw Diag("INVALID_TYPE", std::string("expected an object, got ") + v.type_name(), path_,
                 entity_);
  }

  void set_entity(const std::string& e) { entity_ = e; }
  const std::string& entity() const { return entity_; }
  std::string where(const std::string& key) const {
    return path_.empty() ? key : path_ + "." + key;
  }
  Diag fail(const std::string& code, const std::string& msg, const std::string& key) const {
    return Diag(code, msg, where(key), entity_);
  }

  const Value* optional(const std::string& key) {
    used_.insert(key);
    return v_.find(key);
  }
  const Value& require(const std::string& key, Type type) {
    const Value* v = optional(key);
    if (!v) throw fail("MISSING_FIELD", "required field is missing", key);
    check(*v, type, key);
    return *v;
  }
  void check(const Value& v, Type type, const std::string& key) const {
    if (v.type == type) return;
    Value expected;
    expected.type = type;
    throw fail("INVALID_TYPE",
               std::string("expected ") + expected.type_name() + ", got " + v.type_name(), key);
  }

  std::string str(const std::string& key) {
    const Value& v = require(key, Type::String);
    if (v.string.empty()) throw fail("INVALID_VALUE", "must not be empty", key);
    return v.string;
  }
  std::optional<std::string> opt_str(const std::string& key) {
    return optional(key) ? std::optional<std::string>(str(key)) : std::nullopt;
  }
  double number(const std::string& key) { return require(key, Type::Number).number; }
  std::optional<double> opt_number(const std::string& key) {
    return optional(key) ? std::optional<double>(number(key)) : std::nullopt;
  }
  bool boolean(const std::string& key) { return require(key, Type::Bool).boolean; }
  Date date(const std::string& key) {
    const std::string s = str(key);
    try {
      return Date::parse(s);
    } catch (const Diag& d) {
      throw fail(d.code, d.what(), key);
    }
  }
  std::optional<Date> opt_date(const std::string& key) {
    return optional(key) ? std::optional<Date>(date(key)) : std::nullopt;
  }
  const std::vector<Value>& array(const std::string& key) { return require(key, Type::Array).array; }

  void done() {
    used_.insert("description");
    used_.insert("notes");
    for (const auto& [k, v] : v_.object)
      if (!used_.count(k)) throw fail("UNKNOWN_FIELD", "unknown field", k);
  }

 private:
  const Value& v_;
  std::string path_;
  std::string entity_;
  std::set<std::string> used_;
};

std::string index(const std::string& base, size_t i) {
  return base + "[" + std::to_string(i) + "]";
}

std::string currency_code(Obj& o) {
  const std::string c = o.str("currency");
  if (c.size() != 3 || !std::all_of(c.begin(), c.end(), [](char x) { return x >= 'A' && x <= 'Z'; }))
    throw o.fail("INVALID_VALUE", "currency must be a three-letter upper-case code", "currency");
  return c;
}

int whole_number(Obj& o, const std::string& key, int lo, int hi) {
  const double v = o.number(key);
  if (v != std::floor(v) || v < lo || v > hi)
    throw o.fail("INVALID_VALUE",
                 "must be a whole number from " + std::to_string(lo) + " to " + std::to_string(hi),
                 key);
  return static_cast<int>(v);
}

Roll roll_field(Obj& o, const std::string& key) {
  const std::string s = o.str(key);
  try {
    return parse_roll(s, o.where(key));
  } catch (const Diag& d) {
    throw Diag(d.code, d.what(), d.field, o.entity());
  }
}

BondTerms parse_bond(Obj& o) {
  BondTerms t;
  t.id = o.str("id");
  o.set_entity(t.id);
  const std::string type = o.str("type");
  if (type == "fixed") t.type = BondType::Fixed;
  else if (type == "zero") t.type = BondType::Zero;
  else if (type == "step") t.type = BondType::Step;
  else if (type == "amortizing") t.type = BondType::Amortizing;
  else
    throw o.fail("UNSUPPORTED_INSTRUMENT",
                 "type '" + type + "' is not supported (fixed, zero, step, amortizing)", "type");
  const bool zero = t.type == BondType::Zero;
  t.currency = currency_code(o);
  t.face = o.number("face");
  t.issue = o.date("issue_date");
  t.maturity = o.date("maturity_date");
  t.frequency = whole_number(o, "frequency", 1, 12);
  const std::string dc = o.str("day_count");
  try {
    t.day_count = parse_day_count(dc, "day_count");
  } catch (const Diag& d) {
    throw o.fail(d.code, d.what(), "day_count");
  }
  if (t.day_count == DayCount::Thirty360US)
    t.day_count_eom = o.boolean("day_count_eom");
  else if (o.optional("day_count_eom"))
    throw o.fail("UNSUPPORTED_TERMS", "day_count_eom applies only to 30U/360", "day_count_eom");
  t.calendar_id = o.str("calendar");
  if (zero) {
    t.coupon_rate = o.opt_number("coupon_rate").value_or(0.0);
    t.redemption_roll = roll_field(o, "redemption_roll");
    t.coupon_roll = o.optional("coupon_roll") ? roll_field(o, "coupon_roll") : t.redemption_roll;
  } else {
    // For step bonds coupon_rate is the rate before the first step.
    t.coupon_rate = o.number("coupon_rate");
    t.coupon_roll = roll_field(o, "coupon_roll");
    t.redemption_roll =
        o.optional("redemption_roll") ? roll_field(o, "redemption_roll") : t.coupon_roll;
  }
  t.end_of_month = o.boolean("end_of_month");
  t.first_coupon_date = o.opt_date("first_coupon_date");
  t.penultimate_coupon_date = o.opt_date("penultimate_coupon_date");
  if (o.optional("step_schedule")) {
    const auto& a = o.array("step_schedule");
    for (size_t i = 0; i < a.size(); ++i) {
      Obj s(a[i], index("step_schedule", i), t.id);
      t.steps.push_back({s.date("from"), s.number("rate")});
      s.done();
    }
  }
  if (o.optional("amortization")) {
    const auto& a = o.array("amortization");
    for (size_t i = 0; i < a.size(); ++i) {
      Obj s(a[i], index("amortization", i), t.id);
      t.amortization.push_back({s.date("date"), s.number("amount")});
      s.done();
    }
  }
  if (const Value* ex = o.optional("ex_coupon")) {
    Obj e(*ex, "ex_coupon", t.id);
    ExCoupon x;
    x.days = whole_number(e, "days", 0, 60);
    const std::string kind = e.str("day_type");
    if (kind != "calendar" && kind != "business")
      throw e.fail("INVALID_VALUE", "must be 'calendar' or 'business'", "day_type");
    x.business_days = kind == "business";
    e.done();
    t.ex_coupon = x;
  }
  o.done();
  return t;
}

Quote parse_quote(Obj& o) {
  Quote q;
  q.type = o.str("type");
  if (q.type != "clean" && q.type != "dirty" && q.type != "yield")
    throw o.fail("INVALID_VALUE", "quote type must be 'clean', 'dirty' or 'yield'", "type");
  q.value = o.number("value");
  return q;
}

}  // namespace

CalendarSet load_calendars(const std::string& path) {
  const Value doc = json::parse_file(path);
  Obj root(doc, "", path);
  CalendarSet out;
  const auto& list = root.array("calendars");
  root.done();
  static const char* kDays[] = {"MON", "TUE", "WED", "THU", "FRI", "SAT", "SUN"};
  for (size_t i = 0; i < list.size(); ++i) {
    Obj o(list[i], index("calendars", i), path);
    Calendar c;
    c.id = o.str("id");
    o.set_entity(c.id);
    c.source = o.str("source");
    c.coverage_start = o.date("coverage_start");
    c.coverage_end = o.date("coverage_end");
    if (c.coverage_end < c.coverage_start)
      throw o.fail("CONFLICTING_DATES", "coverage ends before it starts", "coverage_end");
    for (const Value& d : o.array("weekend")) {
      const auto it = std::find_if(std::begin(kDays), std::end(kDays), [&](const char* n) {
        return d.type == Type::String && d.string == n;
      });
      if (it == std::end(kDays))
        throw o.fail("INVALID_VALUE", "weekend days must be MON..SUN", "weekend");
      c.weekend[static_cast<size_t>(it - std::begin(kDays))] = true;
    }
    if (std::all_of(c.weekend.begin(), c.weekend.end(), [](bool b) { return b; }))
      throw o.fail("INVALID_VALUE", "a calendar needs at least one working weekday", "weekend");
    for (const Value& h : o.array("holidays")) {
      o.check(h, Type::String, "holidays");
      const Date d = Date::parse(h.string);
      if (d < c.coverage_start || d > c.coverage_end)
        throw o.fail("CONFLICTING_DATES", "holiday " + h.string + " is outside coverage",
                     "holidays");
      c.holidays.push_back(d);
    }
    std::sort(c.holidays.begin(), c.holidays.end());
    c.holidays.erase(std::unique(c.holidays.begin(), c.holidays.end()), c.holidays.end());
    o.done();
    if (!out.emplace(c.id, c).second)
      throw Diag("DUPLICATE_ID", "calendar id is defined twice", "id", c.id);
  }
  return out;
}

std::vector<LoadedBond> load_bonds(const std::string& path, const CalendarSet& calendars) {
  const Value doc = json::parse_file(path);
  Obj root(doc, "", path);
  const auto& list = root.array("bonds");
  root.done();
  std::vector<LoadedBond> out;
  out.reserve(list.size());
  std::unordered_map<std::string, size_t> seen;
  for (size_t i = 0; i < list.size(); ++i) {
    LoadedBond lb;
    lb.id = index("bonds", i);
    if (const Value* id = list[i].find("id"); id && id->type == Type::String && !id->string.empty())
      lb.id = id->string;
    try {
      Obj o(list[i], "", lb.id);
      const BondTerms t = parse_bond(o);
      const auto cal = calendars.find(t.calendar_id);
      if (cal == calendars.end())
        throw Diag("MISSING_CALENDAR", "calendar '" + t.calendar_id + "' was not supplied",
                   "calendar", t.id);
      lb.schedule = build_schedule(t, cal->second);
    } catch (const Diag& d) {
      // The diagnostic belongs to the bond; keep the calendar name in the message.
      if (d.code == "CALENDAR_COVERAGE")
        lb.error = Diag(d.code, std::string(d.what()) + " (calendar " + d.entity + ")", "calendar",
                        lb.id);
      else
        lb.error = Diag(d.code, d.what(), d.field, d.entity.empty() ? lb.id : d.entity);
    }
    const auto [it, inserted] = seen.emplace(lb.id, out.size());
    if (!inserted) {
      const Diag dup("AMBIGUOUS_BOND_ID", "bond id is defined more than once", "id", lb.id);
      out[it->second].schedule.reset();
      out[it->second].error = dup;
      lb.schedule.reset();
      lb.error = dup;
    }
    out.push_back(std::move(lb));
  }
  return out;
}

Market load_market(const std::string& path) {
  const Value doc = json::parse_file(path);
  Obj root(doc, "", path);
  Market m;
  m.snapshot_id = root.str("snapshot_id");
  const Date as_of = root.date("as_of");
  const auto& list = root.array("curves");
  root.done();
  std::set<std::string> ids, defaults;
  for (size_t i = 0; i < list.size(); ++i) {
    Obj o(list[i], index("curves", i), path);
    Curve c;
    c.id = o.str("id");
    o.set_entity(c.id);
    if (!ids.insert(c.id).second) throw o.fail("DUPLICATE_ID", "curve id is defined twice", "id");
    c.currency = currency_code(o);
    c.as_of = as_of;
    const std::string basis = o.str("time_basis");
    c.time_basis = parse_day_count(basis, o.where("time_basis"));
    if (c.time_basis != DayCount::Act365F && c.time_basis != DayCount::Act360 &&
        c.time_basis != DayCount::ActActIsda)
      throw o.fail("UNSUPPORTED_CONVENTION",
                   "curve time_basis must be ACT/365F, ACT/360 or ACT/ACT ISDA", "time_basis");
    if (o.optional("default")) c.is_default = o.boolean("default");
    if (c.is_default && !defaults.insert(c.currency).second)
      throw o.fail("DUPLICATE_ID", "two default curves for one currency", "default");
    c.quote_type = o.str("type");
    const bool spot = c.quote_type == "spot";
    if (!spot && c.quote_type != "discount")
      throw o.fail("INVALID_VALUE", "curve type must be 'spot' or 'discount'", "type");
    int periods = 0;  // 0 = continuous
    double unit = 1.0;
    if (spot) {
      const std::string comp = o.str("compounding");
      if (comp == "annual") periods = 1;
      else if (comp == "semiannual") periods = 2;
      else if (comp == "quarterly") periods = 4;
      else if (comp == "monthly") periods = 12;
      else if (comp != "continuous")
        throw o.fail("UNSUPPORTED_CONVENTION",
                     "compounding must be continuous, annual, semiannual, quarterly or monthly",
                     "compounding");
      const std::string u = o.str("rate_unit");
      if (u == "percent") unit = 0.01;
      else if (u != "decimal")
        throw o.fail("INVALID_VALUE", "rate_unit must be 'decimal' or 'percent'", "rate_unit");
    }
    const auto& pillars = o.array("pillars");
    o.done();
    if (pillars.empty()) throw o.fail("INVALID_CURVE", "a curve needs at least one pillar", "pillars");
    c.times = {0.0};
    c.log_df = {0.0};
    Date previous = as_of;
    for (size_t k = 0; k < pillars.size(); ++k) {
      Obj p(pillars[k], index(o.where("pillars"), k), c.id);
      const Date d = p.date("date");
      if (d <= previous)
        throw p.fail("INVALID_CURVE",
                     "pillar dates must be strictly increasing and after as_of (duplicate or "
                     "unsorted pillar " + d.str() + ")",
                     "date");
      previous = d;
      const double t = year_fraction(c.time_basis, as_of, d);
      if (!(t > c.times.back()))
        throw p.fail("INVALID_CURVE", "pillar times must increase under the time basis", "date");
      double log_df;
      if (spot) {
        const double r = p.number("rate") * unit;
        if (std::fabs(r) > 1.0)
          throw p.fail("INCONSISTENT_UNITS", "rate is above 100% in magnitude; check rate_unit",
                       "rate");
        if (periods > 0 && !(1.0 + r / periods > 0))
          throw p.fail("INVALID_CURVE", "rate is outside the compounding domain", "rate");
        log_df = periods == 0 ? -r * t : -static_cast<double>(periods) * t * std::log1p(r / periods);
      } else {
        const double df = p.number("df");
        if (!(df > 0)) throw p.fail("INVALID_CURVE", "discount factor must be positive", "df");
        log_df = std::log(df);
      }
      p.done();
      if (!std::isfinite(log_df))
        throw p.fail("INVALID_CURVE", "pillar gives a non-finite discount factor", "date");
      c.times.push_back(t);
      c.log_df.push_back(log_df);
    }
    c.last_date = previous;
    m.curves.push_back(std::move(c));
  }
  return m;
}

std::map<std::string, Quote> load_quotes(const std::string& path) {
  const Value doc = json::parse_file(path);
  Obj root(doc, "", path);
  const auto& list = root.array("quotes");
  root.done();
  std::map<std::string, Quote> out;
  for (size_t i = 0; i < list.size(); ++i) {
    Obj o(list[i], index("quotes", i), path);
    const std::string id = o.str("bond_id");
    o.set_entity(id);
    const Quote q = parse_quote(o);
    o.done();
    if (!out.emplace(id, q).second)
      throw o.fail("DUPLICATE_ID", "two quotes for one bond", "bond_id");
  }
  return out;
}

std::vector<Scenario> load_scenarios(const std::string& path) {
  const Value doc = json::parse_file(path);
  Obj root(doc, "", path);
  const auto& list = root.array("scenarios");
  root.done();
  std::vector<Scenario> out;
  std::set<std::string> ids;
  for (size_t i = 0; i < list.size(); ++i) {
    Obj o(list[i], index("scenarios", i), path);
    Scenario s;
    s.id = o.str("id");
    o.set_entity(s.id);
    if (!ids.insert(s.id).second)
      throw o.fail("DUPLICATE_ID", "scenario id is defined twice", "id");
    s.parallel_bp = o.opt_number("parallel_bp").value_or(0.0);
    s.spread_bp = o.opt_number("spread_bp").value_or(0.0);
    if (o.optional("currency")) s.currency = currency_code(o);
    if (o.optional("tenor_shifts_bp")) {
      const auto& a = o.array("tenor_shifts_bp");
      for (size_t k = 0; k < a.size(); ++k) {
        Obj p(a[k], index(o.where("tenor_shifts_bp"), k), s.id);
        const TenorShift shift{p.number("years"), p.number("bp")};
        p.done();
        if (shift.years < 0 || (!s.tenor_bp.empty() && shift.years <= s.tenor_bp.back().years))
          throw p.fail("INVALID_VALUE", "tenor years must be non-negative and strictly increasing",
                       "years");
        if (std::fabs(shift.bp) > 100000)
          throw p.fail("INVALID_VALUE", "shock is above 100000 bp", "bp");
        s.tenor_bp.push_back(shift);
      }
    }
    if (std::fabs(s.parallel_bp) > 100000 || std::fabs(s.spread_bp) > 100000)
      throw o.fail("INVALID_VALUE", "shock is above 100000 bp", "parallel_bp");
    o.done();
    out.push_back(std::move(s));
  }
  return out;
}

Portfolio load_portfolio(const std::string& path, const std::vector<LoadedBond>& bonds,
                         const std::optional<Date>& settlement) {
  const Value doc = json::parse_file(path);
  Obj root(doc, "", path);
  Portfolio out;
  out.id = root.str("portfolio_id");
  const std::optional<Date> file_date = root.opt_date("settlement");
  const std::optional<Date> default_date = settlement ? settlement : file_date;
  const auto& list = root.array("positions");
  root.done();
  std::unordered_map<std::string, const LoadedBond*> by_id;
  for (const LoadedBond& b : bonds) by_id.emplace(b.id, &b);
  std::set<std::string> ids;
  out.positions.reserve(list.size());
  for (size_t i = 0; i < list.size(); ++i) {
    Position p;
    p.position_id = index("positions", i);
    if (const Value* id = list[i].find("position_id");
        id && id->type == Type::String && !id->string.empty())
      p.position_id = id->string;
    if (const Value* id = list[i].find("bond_id"); id && id->type == Type::String)
      p.bond_id = id->string;
    try {
      Obj o(list[i], "", p.position_id);
      o.str("position_id");
      if (!ids.insert(p.position_id).second)
        throw o.fail("DUPLICATE_ID", "position id was already used", "position_id");
      p.bond_id = o.str("bond_id");
      const auto found = by_id.find(p.bond_id);
      if (found == by_id.end())
        throw o.fail("UNKNOWN_BOND", "no bond '" + p.bond_id + "' in the bond file", "bond_id");
      // Attach the schedule first so a later failure still knows its currency.
      if (found->second->schedule) p.schedule = &*found->second->schedule;
      if (found->second->error) throw *found->second->error;
      p.quantity_face = o.number("quantity_face");
      if (p.quantity_face == 0)
        throw o.fail("INVALID_VALUE", "quantity_face must not be zero", "quantity_face");
      const std::optional<Date> own = o.opt_date("settlement");
      if (!own && !default_date)
        throw o.fail("MISSING_FIELD", "no settlement date for this position", "settlement");
      p.settlement = own ? *own : *default_date;
      p.curve_id = o.opt_str("curve_id").value_or("");
      const std::optional<double> z = o.opt_number("z_spread");
      p.z_spread = z.value_or(0.0);
      if (const Value* q = o.optional("quote")) {
        if (z) throw o.fail("CONFLICTING_FIELDS", "give z_spread or quote, not both", "quote");
        Obj qo(*q, "quote", p.position_id);
        p.quote = parse_quote(qo);
        qo.done();
      }
      o.done();
    } catch (const Diag& d) {
      p.error = d;
    }
    out.positions.push_back(std::move(p));
  }
  return out;
}

Book load_book(const std::string& path) {
  const Value doc = json::parse_file(path);
  Obj o(doc, "", path);
  Book b;
  b.id = o.str("book_id");
  o.set_entity(b.id);
  b.security_id = o.str("security_id");
  b.currency = currency_code(o);
  b.quantity_unit = o.str("quantity_unit");
  b.price_basis = o.str("price_basis");
  const std::string coverage = o.str("coverage");
  if (coverage != "complete" && coverage != "partial")
    throw o.fail("INVALID_VALUE", "coverage must be 'complete' or 'partial'", "coverage");
  b.partial = coverage == "partial";
  const auto& bids = o.array("bids");
  for (size_t i = 0; i < bids.size(); ++i) {
    Obj r(bids[i], index("bids", i), b.id);
    Bid bid;
    bid.bidder = r.opt_str("bidder").value_or("");
    bid.price = r.number("price");
    bid.quantity = r.number("quantity");
    r.done();
    if (!(bid.price > 0)) throw r.fail("INVALID_BIDS", "price must be positive", "price");
    if (bid.quantity < 0)
      throw r.fail("INVALID_BIDS", "quantity must not be negative", "quantity");
    b.bids.push_back(std::move(bid));
  }
  if (o.optional("sizes")) {
    for (const Value& s : o.array("sizes")) {
      o.check(s, Type::Number, "sizes");
      if (s.number < 0) throw o.fail("INVALID_SIZE", "sizes must not be negative", "sizes");
      b.sizes.push_back(s.number);
    }
  }
  o.done();
  return b;
}

}  // namespace bond
