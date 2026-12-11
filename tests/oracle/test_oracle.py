"""Independent comparisons against QuantLib, driven entirely through the native CLI.

Only conventions that QuantLib implements the same way are compared here; the others
have hand-calculated fixtures in tests/unit. Every random case is seeded, and a failing
case is written to tests/oracle/failures/ with the inputs needed to replay it.

Run:  BONDENGINE=build/bondengine python3 -m unittest discover -s tests/oracle -v
"""
import datetime as dt
import json
import math
import os
import pathlib
import random
import subprocess
import tempfile
import unittest

import QuantLib as ql

ROOT = pathlib.Path(__file__).resolve().parents[2]
ENGINE = os.environ.get("BONDENGINE", str(ROOT / "build" / "bondengine"))
FAILURES = pathlib.Path(__file__).resolve().parent / "failures"
SEED = int(os.environ.get("ORACLE_SEED", "20261211"))
PRICE_TOL = 1e-8  # per 100 original face

WEEKDAYS = ["MON", "TUE", "WED", "THU", "FRI", "SAT", "SUN"]
ROLLS = {"Unadjusted": ql.Unadjusted, "Following": ql.Following,
         "ModifiedFollowing": ql.ModifiedFollowing, "Preceding": ql.Preceding,
         "ModifiedPreceding": ql.ModifiedPreceding}


def qd(d):
    return ql.Date(d.day, d.month, d.year)


def pd(q):
    return dt.date(q.year(), q.month(), q.dayOfMonth())


def holidays(rng):
    out = set()
    for year in range(2018, 2066):
        for month, day in ((1, 26), (8, 15), (10, 2), (12, 25), (12, 31), (1, 1)):
            out.add(dt.date(year, month, day))
        for _ in range(8):
            out.add(dt.date(year, rng.randint(1, 12), rng.randint(1, 28)))
    return sorted(out)


HOLIDAYS = holidays(random.Random(SEED))


def ql_calendar():
    cal = ql.BespokeCalendar("ORACLE")
    cal.addWeekend(ql.Saturday)
    cal.addWeekend(ql.Sunday)
    for h in HOLIDAYS:
        cal.addHoliday(qd(h))
    return cal


CAL = ql_calendar()
CAL_DOC = {"calendars": [{"id": "ORACLE", "source": "seeded test calendar", "weekend": ["SAT", "SUN"],
                          "coverage_start": "2018-01-01", "coverage_end": "2065-12-31",
                          "holidays": [h.isoformat() for h in HOLIDAYS]}]}


class Engine:
    def __init__(self):
        self.dir = pathlib.Path(tempfile.mkdtemp(prefix="oracle-"))
        self.calendars = self.write("calendars.json", CAL_DOC)

    def write(self, name, doc):
        path = self.dir / name
        path.write_text(json.dumps(doc))
        return str(path)

    def run(self, *args, ok=(0,)):
        p = subprocess.run([ENGINE, *args], capture_output=True, text=True)
        if p.returncode not in ok:
            raise AssertionError(f"exit {p.returncode}: {' '.join(args)}\n{p.stderr}")
        return json.loads(p.stdout)

    def analyze(self, bond, settlement, *extra):
        bonds = self.write("bonds.json", {"bonds": [bond]})
        r = self.run("analyze", "--bonds", bonds, "--calendars", self.calendars,
                     "--settlement", settlement.isoformat(), *extra, ok=(0, 2))
        return r["results"][0]


def random_date(rng, lo=2019, hi=2040):
    year = rng.randint(lo, hi)
    month = rng.randint(1, 12)
    last = ql.Date.endOfMonth(ql.Date(1, month, year)).dayOfMonth()
    # Month ends and late days are where conventions differ, so over-sample them.
    day = last if rng.random() < 0.3 else rng.randint(1, last)
    return dt.date(year, month, day)


# --------------------------------------------------------------------------------------
# Bond generation and the QuantLib twin of a bond.

def random_bond(rng, i, day_count=None, kind=None, roll=None, ex=False, stubs=True, eom=None):
    frequency = rng.choice([1, 2, 2, 4, 12])
    months = 12 // frequency
    day_count = day_count or rng.choice(
        ["ACT/360", "ACT/365F", "ACT/ACT ISDA", "ACT/ACT ICMA", "30E/360", "30U/360"])
    kind = kind or rng.choice(["fixed", "fixed", "zero", "step", "amortizing"])
    if eom is None:
        eom = rng.random() < 0.3
    year = rng.randint(2020, 2025)
    month = rng.randint(1, 12)
    last = ql.Date.endOfMonth(ql.Date(1, month, year)).dayOfMonth()
    issue = ql.Date(last if eom else rng.randint(1, 28), month, year)
    periods = rng.randint(2, max(2, rng.randint(2, 25) * frequency))
    periods = min(periods, 30 * frequency)

    def shift(d, k):
        out = d + ql.Period(k * months, ql.Months)
        return ql.Date.endOfMonth(out) if eom else out

    maturity = shift(issue, periods)
    bond = {"id": f"ORC-{i}", "type": kind, "currency": "INR", "face": 100,
            "issue_date": pd(issue).isoformat(), "maturity_date": pd(maturity).isoformat(),
            "frequency": frequency, "day_count": day_count, "calendar": "ORACLE",
            "end_of_month": eom}
    if day_count == "30U/360":
        bond["day_count_eom"] = True
    roll = roll or rng.choice(list(ROLLS))
    if kind == "zero":
        bond["redemption_roll"] = roll
        return bond
    bond["coupon_rate"] = rng.randint(0, 1500) / 10000
    bond["coupon_roll"] = roll
    first = None
    if stubs and periods >= 4 and rng.random() < 0.35:
        # Move the issue date to make a short or long first period, anchored on maturity.
        first = maturity - ql.Period((periods - 2) * months, ql.Months)
        if eom:
            first = ql.Date.endOfMonth(first)
        issue = first - rng.randint(10, int(months * 30.4 * 1.8))
        bond["issue_date"] = pd(issue).isoformat()
        bond["first_coupon_date"] = pd(first).isoformat()
    # Unadjusted coupon dates, built the way the engine documents them.
    dates = []
    k = 0
    while True:
        d = maturity - ql.Period(k * months, ql.Months)
        if eom:
            d = ql.Date.endOfMonth(d)
        if d <= (first - 1 if first else issue):
            break
        dates.append(d)
        k += 1
    coupon_dates = sorted(dates)
    if kind == "step" and len(coupon_dates) >= 2:
        at = coupon_dates[rng.randrange(len(coupon_dates) - 1)]
        bond["step_schedule"] = [{"from": pd(at).isoformat(), "rate": rng.randint(0, 1500) / 10000}]
    elif kind == "step":
        bond["type"] = "fixed"
    if kind == "amortizing":
        count = min(len(coupon_dates), rng.randint(2, 5))
        chosen = sorted(rng.sample(coupon_dates[:-1], count - 1)) + [coupon_dates[-1]]
        bond["amortization"] = [{"date": pd(d).isoformat(), "amount": 100 / count} for d in chosen]
    if ex:
        bond["ex_coupon"] = {"days": rng.randint(1, 15), "day_type": "calendar"}
    return bond


def ql_day_counter(bond, schedule):
    name = bond["day_count"]
    if name == "ACT/360":
        return ql.Actual360()
    if name == "ACT/365F":
        return ql.Actual365Fixed()
    if name == "ACT/ACT ISDA":
        return ql.ActualActual(ql.ActualActual.ISDA)
    if name == "ACT/ACT ICMA":
        return ql.ActualActual(ql.ActualActual.ISMA, schedule)
    if name == "30E/360":
        return ql.Thirty360(ql.Thirty360.European)
    return ql.Thirty360(ql.Thirty360.USA)


def ql_schedule(bond):
    d = lambda s: qd(dt.date.fromisoformat(s))
    first = d(bond["first_coupon_date"]) if "first_coupon_date" in bond else ql.Date()
    return ql.Schedule(d(bond["issue_date"]), d(bond["maturity_date"]),
                       ql.Period(12 // bond["frequency"], ql.Months), ql.NullCalendar(),
                       ql.Unadjusted, ql.Unadjusted, ql.DateGeneration.Backward,
                       bond["end_of_month"], first)


def ql_leg(bond):
    """Coupons from QuantLib's FixedRateLeg plus principal as simple cash flows."""
    maturity = qd(dt.date.fromisoformat(bond["maturity_date"]))
    redemption_roll = ROLLS[bond.get("redemption_roll", bond.get("coupon_roll", "Following"))]
    paydowns = [(qd(dt.date.fromisoformat(p["date"])), p["amount"]) for p in bond.get("amortization", [])]
    if not paydowns:
        paydowns = [(maturity, 100.0)]
    principal = [ql.SimpleCashFlow(a, CAL.adjust(d, redemption_roll)) for d, a in paydowns]
    if bond["type"] == "zero":
        return principal, [], None
    schedule = ql_schedule(bond)
    dc = ql_day_counter(bond, schedule)
    dates = list(schedule)
    nominals, rates = [], []
    for start in dates[:-1]:
        nominals.append(100.0 - sum(a for d, a in paydowns if d <= start))
        rate = bond["coupon_rate"]
        for step in bond.get("step_schedule", []):
            if qd(dt.date.fromisoformat(step["from"])) <= start:
                rate = step["rate"]
        rates.append(rate)
    kwargs = {}
    if "ex_coupon" in bond:
        kwargs = {"exCouponPeriod": ql.Period(bond["ex_coupon"]["days"], ql.Days),
                  "exCouponCalendar": ql.NullCalendar()}
    coupons = list(ql.FixedRateLeg(schedule, dc, nominals, rates, ROLLS[bond["coupon_roll"]],
                                   paymentCalendar=CAL, **kwargs))
    return principal, coupons, schedule


def random_curve(rng, as_of, negative=False):
    tenors = [3, 6, 12, 24, 36, 60, 84, 120, 180, 240, 360, 480, 600]
    base = rng.uniform(-0.01, 0.0) if negative else rng.uniform(0.0, 0.10)
    dates, dfs = [as_of], [1.0]
    rate = base
    for m in tenors:
        d = pd(qd(as_of) + ql.Period(m, ql.Months))
        rate += rng.uniform(-0.002, 0.003)
        t = (d - as_of).days / 365.0
        dates.append(d)
        dfs.append(math.exp(-rate * t))
    ql_curve = ql.DiscountCurve([qd(d) for d in dates], dfs, ql.Actual365Fixed())  # log-linear
    doc = {"snapshot_id": "ORACLE", "as_of": as_of.isoformat(),
           "curves": [{"id": "C", "currency": "INR", "time_basis": "ACT/365F", "type": "discount",
                       "pillars": [{"date": d.isoformat(), "df": f}
                                   for d, f in zip(dates[1:], dfs[1:])]}]}
    return doc, ql_curve


def random_settlement(rng, bond):
    issue = dt.date.fromisoformat(bond["issue_date"])
    maturity = dt.date.fromisoformat(bond["maturity_date"])
    return issue + dt.timedelta(days=rng.randint(0, max(1, (maturity - issue).days - 5)))


class OracleCase(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.engine = Engine()

    def check(self, condition, message, **replay):
        if not condition:
            FAILURES.mkdir(exist_ok=True)
            path = FAILURES / f"{self.id().split('.')[-1]}-seed{SEED}.json"
            path.write_text(json.dumps({"message": message, "seed": SEED, **replay}, indent=2, default=str))
            self.fail(f"{message} (replay data: {path})")

    # -- dates ---------------------------------------------------------------------

    def test_day_counts(self):
        rng = random.Random(SEED + 1)
        counters = {("ACT/360", False): ql.Actual360(), ("ACT/365F", False): ql.Actual365Fixed(),
                    ("ACT/ACT ISDA", False): ql.ActualActual(ql.ActualActual.ISDA),
                    ("30E/360", False): ql.Thirty360(ql.Thirty360.European),
                    ("30U/360", False): ql.Thirty360(ql.Thirty360.BondBasis),
                    ("30U/360", True): ql.Thirty360(ql.Thirty360.USA)}
        cases, expected = [], []
        for _ in range(4000):
            a, b = sorted((random_date(rng), random_date(rng)))
            if rng.random() < 0.5:
                b = a + dt.timedelta(days=rng.randint(0, 400))
            for (name, eom), counter in counters.items():
                cases.append({"convention": name, "start": a.isoformat(), "end": b.isoformat(), "eom": eom})
                expected.append(counter.yearFraction(qd(a), qd(b)))
        got = self.engine.run("daycount", "--input", self.engine.write("dc.json", {"cases": cases}))["fractions"]
        bad = [(c, g, e) for c, g, e in zip(cases, got, expected) if abs(g - e) > 1e-12]
        self.check(not bad, f"{len(bad)} of {len(cases)} day-count cases differ", examples=bad[:10])

    def test_icma_reference_periods(self):
        rng = random.Random(SEED + 2)
        counter = ql.ActualActual(ql.ActualActual.ISMA)
        cases, expected = [], []
        for _ in range(2000):
            frequency = rng.choice([1, 2, 4, 12])
            r1 = qd(random_date(rng))
            r1 = ql.Date(min(r1.dayOfMonth(), 28), r1.month(), r1.year())
            r2 = r1 + ql.Period(12 // frequency, ql.Months)
            a = r1 + rng.randint(0, r2 - r1)
            b = a + rng.randint(0, r2 - a)
            cases.append({"convention": "ACT/ACT ICMA", "start": pd(a).isoformat(), "end": pd(b).isoformat(),
                          "reference": [pd(r1).isoformat(), pd(r2).isoformat()], "frequency": frequency})
            expected.append(counter.yearFraction(a, b, r1, r2))
        got = self.engine.run("daycount", "--input", self.engine.write("icma.json", {"cases": cases}))["fractions"]
        bad = [(c, g, e) for c, g, e in zip(cases, got, expected) if abs(g - e) > 1e-12]
        self.check(not bad, f"{len(bad)} ICMA cases differ", examples=bad[:10])

    def test_business_day_rolls(self):
        rng = random.Random(SEED + 3)
        cases, expected = [], []
        for _ in range(3000):
            d = random_date(rng)
            if rng.random() < 0.3:
                d = rng.choice(HOLIDAYS)
                d = max(min(d, dt.date(2064, 12, 1)), dt.date(2019, 1, 15))
            roll = rng.choice(list(ROLLS))
            cases.append({"date": d.isoformat(), "roll": roll})
            expected.append(pd(CAL.adjust(qd(d), ROLLS[roll])).isoformat())
        doc = self.engine.write("adj.json", {"calendar": "ORACLE", "cases": cases})
        got = self.engine.run("adjust", "--calendars", self.engine.calendars, "--input", doc)["dates"]
        bad = [(c, g, e) for c, g, e in zip(cases, got, expected) if g != e]
        self.check(not bad, f"{len(bad)} roll cases differ", examples=bad[:10])

    # -- cash flows and curve prices -------------------------------------------------

    def test_cashflows_and_curve_prices(self):
        """Dates, amounts, curve PVs for every instrument type, roll, day count and stubs."""
        rng = random.Random(SEED + 4)
        compared = 0
        worst = 0.0
        for i in range(600):
            bond = random_bond(rng, i)
            settlement = random_settlement(rng, bond)
            as_of = settlement - dt.timedelta(days=rng.randint(0, 5))
            doc, curve = random_curve(rng, as_of, negative=rng.random() < 0.15)
            market = self.engine.write("market.json", doc)
            result = self.engine.analyze(bond, settlement, "--market", market)
            if result["status"] == "CLOSED":
                continue
            replay = {"bond": bond, "settlement": settlement, "market": doc}
            self.check(result["status"] == "OK", f"engine status {result['status']}: {result}", **replay)
            principal, coupons, _ = ql_leg(bond)
            expected = sorted((pd(c.date()).isoformat(), c.amount()) for c in principal + coupons)
            got = sorted((f["payment_date"], f["amount_per_100"]) for f in result["cashflows"])
            self.check([d for d, _ in got] == [d for d, _ in expected],
                       "payment dates differ", got=got, expected=expected, **replay)
            self.check(all(abs(a - b) <= 1e-9 for (_, a), (_, b) in zip(got, expected)),
                       "cash-flow amounts differ", got=got, expected=expected, **replay)
            npv = ql.CashFlows.npv(principal + coupons, ql.YieldTermStructureHandle(curve), False,
                                   qd(settlement), qd(settlement))
            dirty = result["curve_valuation"]["dirty_price"]
            worst = max(worst, abs(dirty - npv))
            self.check(abs(dirty - npv) <= PRICE_TOL, f"curve dirty price {dirty} vs {npv}", **replay)
            compared += 1
        self.assertGreater(compared, 500)
        print(f"\n    curve prices: {compared} bonds, worst difference {worst:.2e}")

    def test_z_spread(self):
        rng = random.Random(SEED + 5)
        worst, compared = 0.0, 0
        for i in range(150):
            bond = random_bond(rng, i)
            settlement = random_settlement(rng, bond)
            doc, curve = random_curve(rng, settlement)
            market = self.engine.write("market.json", doc)
            z = rng.uniform(-0.03, 0.08)
            result = self.engine.analyze(bond, settlement, "--market", market, "--z-spread", repr(z))
            if result["status"] == "CLOSED":
                continue
            principal, coupons, _ = ql_leg(bond)
            handle = ql.YieldTermStructureHandle(curve)
            spreaded = ql.ZeroSpreadedTermStructure(handle, ql.QuoteHandle(ql.SimpleQuote(z)), ql.Continuous)
            npv = ql.CashFlows.npv(principal + coupons, ql.YieldTermStructureHandle(spreaded), False,
                                   qd(settlement), qd(settlement))
            dirty = result["curve_valuation"]["dirty_price"]
            worst = max(worst, abs(dirty - npv))
            self.check(abs(dirty - npv) <= PRICE_TOL, f"spread price {dirty} vs {npv}",
                       bond=bond, settlement=settlement, z=z, market=doc)
            # Round trip through the engine's own solver.
            back = self.engine.analyze(bond, settlement, "--market", market, "--dirty", repr(dirty))
            solved = back["implied"]["z_spread"]
            if solved["status"] == "OK":
                self.check(solved["price_residual_per_100"] <= 1e-9, "z round-trip residual",
                           bond=bond, settlement=settlement, solved=solved)
                compared += 1
        self.assertGreater(compared, 120)
        print(f"\n    z-spread: {compared} round trips, worst price difference {worst:.2e}")

    # -- yields, accrued, risk ------------------------------------------------------

    def yield_cases(self, seed, day_count, count, stubs):
        rng = random.Random(seed)
        for i in range(count):
            # Unadjusted payments: QuantLib and the engine then use the same yield times.
            bond = random_bond(rng, i, day_count=day_count, roll="Unadjusted",
                               kind=rng.choice(["fixed", "step", "amortizing"]), stubs=stubs, eom=False)
            # Month-end coupon dates are excluded: under 30/360 QuantLib chains day-count
            # fractions there, while the engine counts one period per coupon period
            # (see test_month_end_30e360_street_convention).
            if any(int(bond[k][-2:]) > 28 for k in ("issue_date", "maturity_date")):
                continue
            yield bond, random_settlement(rng, bond), rng.uniform(-0.02, 0.18)

    def compare_yield(self, day_count, seed, stubs=False):
        worst, compared = 0.0, 0
        for bond, settlement, y in self.yield_cases(seed, day_count, 250, stubs):
            result = self.engine.analyze(bond, settlement, "--yield", repr(y))
            if result["status"] == "CLOSED":
                continue
            replay = {"bond": bond, "settlement": settlement, "yield": y}
            self.check(result["status"] == "OK", f"engine status {result}", **replay)
            principal, coupons, schedule = ql_leg(bond)
            leg = sorted(principal + coupons, key=lambda c: c.date().serialNumber())
            dc = ql_day_counter(bond, schedule)
            freq = {1: ql.Annual, 2: ql.Semiannual, 4: ql.Quarterly, 12: ql.Monthly}[bond["frequency"]]
            rate = ql.InterestRate(y, dc, ql.Compounded, freq)
            q = qd(settlement)
            npv = ql.CashFlows.npv(leg, rate, False, q, q)
            got = result["yield_valuation"]
            worst = max(worst, abs(got["dirty_price"] - npv))
            self.check(abs(got["dirty_price"] - npv) <= PRICE_TOL,
                       f"yield dirty price {got['dirty_price']} vs {npv}", **replay)
            accrued = ql.CashFlows.accruedAmount(coupons, False, q)
            self.check(abs(result["accrued_interest"] - accrued) <= 1e-9,
                       f"accrued {result['accrued_interest']} vs {accrued}", **replay)
            duration = ql.CashFlows.duration(leg, rate, ql.Duration.Modified, False, q)
            convexity = ql.CashFlows.convexity(leg, rate, False, q, q)
            self.check(math.isclose(got["risk"]["modified_duration_years"], duration, rel_tol=1e-7, abs_tol=1e-9),
                       f"duration {got['risk']['modified_duration_years']} vs {duration}", **replay)
            self.check(math.isclose(got["risk"]["convexity_years_squared"], convexity, rel_tol=1e-7, abs_tol=1e-9),
                       f"convexity {got['risk']['convexity_years_squared']} vs {convexity}", **replay)
            # Clean quote -> yield -> price.
            back = self.engine.analyze(bond, settlement, "--clean", repr(got["clean_price"]))
            solved = back["implied"]["yield_to_maturity"]
            if solved["status"] == "OK":
                self.check(solved["price_residual_per_100"] <= 1e-9, "yield round-trip residual", **replay)
            compared += 1
        self.assertGreater(compared, 150)
        print(f"\n    {day_count} yields: {compared} bonds, worst price difference {worst:.2e}")

    def test_yield_icma(self):
        self.compare_yield("ACT/ACT ICMA", SEED + 6)

    def test_yield_icma_with_first_stubs(self):
        self.compare_yield("ACT/ACT ICMA", SEED + 11, stubs=True)

    def test_yield_30e360(self):
        self.compare_yield("30E/360", SEED + 7)

    def test_month_end_30e360_street_convention(self):
        """Known, intentional difference from QuantLib on month-end February coupon dates."""
        bond = {"id": "ME", "type": "fixed", "currency": "INR", "face": 100, "frequency": 2,
                "issue_date": "2025-02-28", "maturity_date": "2027-08-31", "coupon_rate": 0.08,
                "day_count": "30E/360", "calendar": "ORACLE", "end_of_month": True,
                "coupon_roll": "Unadjusted"}
        settlement, y = dt.date(2025, 4, 11), 0.06
        got = self.engine.analyze(bond, settlement, "--yield", repr(y))["yield_valuation"]["dirty_price"]
        # Street formula: first part-period w = (E - A) / E, then one period per coupon.
        a = 30 * (4 - 2) + (11 - 28)  # 30E/360 days from 28 Feb to 11 Apr
        w = (180 - a) / 180
        flows = []
        for k, days in enumerate((182, 178, 182, 178, 182)):  # 30E/360 days of each period
            flows.append((k + w, 100 * 0.08 * days / 360 + (100 if k == 4 else 0)))
        expected = sum(cf * (1 + y / 2) ** -n for n, cf in flows)
        self.assertAlmostEqual(got, expected, delta=1e-10)
        _, coupons, schedule = ql_leg(bond)
        leg = coupons + [ql.SimpleCashFlow(100, qd(dt.date(2027, 8, 31)))]
        rate = ql.InterestRate(y, ql.Thirty360(ql.Thirty360.European), ql.Compounded, ql.Semiannual)
        quantlib = ql.CashFlows.npv(leg, rate, False, qd(settlement), qd(settlement))
        self.assertGreater(abs(quantlib - got), 1e-4)

    def test_accrued_all_day_counts_and_stubs(self):
        """Unadjusted payments, so no pending cash: both libraries mean the same accrual."""
        rng = random.Random(SEED + 10)
        compared, stubs = 0, 0
        for i in range(700):
            bond = random_bond(rng, i, kind=rng.choice(["fixed", "step", "amortizing"]), roll="Unadjusted")
            settlement = random_settlement(rng, bond)
            if "first_coupon_date" in bond and rng.random() < 0.7:
                issue = dt.date.fromisoformat(bond["issue_date"])
                first = dt.date.fromisoformat(bond["first_coupon_date"])
                settlement = issue + dt.timedelta(days=rng.randrange((first - issue).days))
                stubs += 1
            result = self.engine.analyze(bond, settlement, "--yield", "0.07")
            if result["status"] == "CLOSED":
                continue
            _, coupons, _ = ql_leg(bond)
            accrued = ql.CashFlows.accruedAmount(coupons, False, qd(settlement))
            self.check(abs(result["accrued_interest"] - accrued) <= 1e-9,
                       f"accrued {result['accrued_interest']} vs {accrued}",
                       bond=bond, settlement=settlement)
            compared += 1
        self.assertGreater(stubs, 100)
        print(f"\n    accrued: {compared} bonds, {stubs} settled inside a first stub")

    def test_ex_coupon(self):
        rng = random.Random(SEED + 8)
        inside, compared = 0, 0
        for i in range(250):
            bond = random_bond(rng, i, day_count=rng.choice(["ACT/365F", "30E/360", "ACT/ACT ICMA"]),
                               kind="fixed", roll="Unadjusted", ex=True, stubs=False)
            _, coupons, _ = ql_leg(bond)
            # Half of the settlements fall inside an ex window.
            settlement = random_settlement(rng, bond)
            if i % 2 == 0:
                coupon = rng.choice(coupons)
                candidate = pd(coupon.date()) - dt.timedelta(days=rng.randint(1, bond["ex_coupon"]["days"]))
                if candidate > dt.date.fromisoformat(bond["issue_date"]):
                    settlement = candidate
            result = self.engine.analyze(bond, settlement, "--yield", "0.07")
            if result["status"] == "CLOSED":
                continue
            accrued = ql.CashFlows.accruedAmount(coupons, False, qd(settlement))
            self.check(abs(result["accrued_interest"] - accrued) <= 1e-9,
                       f"ex-coupon accrued {result['accrued_interest']} vs {accrued}",
                       bond=bond, settlement=settlement)
            inside += result["accrued_interest"] < 0
            compared += 1
        self.assertGreater(inside, 60)
        print(f"\n    ex-coupon: {compared} accrued amounts, {inside} negative")

    def test_scenario_shocks(self):
        """Parallel zero-rate and spread shocks against a QuantLib spreaded curve."""
        rng = random.Random(SEED + 9)
        settlement = dt.date(2026, 12, 14)
        doc, curve = random_curve(rng, dt.date(2026, 12, 11))
        bonds, i = [], 0
        while len(bonds) < 60:
            bond = random_bond(rng, i)
            i += 1
            if dt.date.fromisoformat(bond["issue_date"]) <= settlement < dt.date.fromisoformat(bond["maturity_date"]) - dt.timedelta(days=10):
                bonds.append(bond)
        positions = [{"position_id": f"P{k}", "bond_id": b["id"], "quantity_face": 1000000,
                      "z_spread": 0.01} for k, b in enumerate(bonds)]
        scenarios = [{"id": "up", "parallel_bp": 150}, {"id": "down", "parallel_bp": -200},
                     {"id": "wide", "spread_bp": 80}]
        e = self.engine
        r = e.run("portfolio", "--portfolio",
                  e.write("p.json", {"portfolio_id": "O", "settlement": settlement.isoformat(), "positions": positions}),
                  "--bonds", e.write("b.json", {"bonds": bonds}), "--calendars", e.calendars,
                  "--market", e.write("m.json", doc), "--scenarios", e.write("s.json", {"scenarios": scenarios}))
        shifts = {"up": 0.015, "down": -0.02, "wide": 0.008}
        handle = ql.YieldTermStructureHandle(curve)
        for bond, position in zip(bonds, r["positions"]):
            principal, coupons, _ = ql_leg(bond)
            for scenario in position["scenarios"]:
                total = 0.01 + shifts[scenario["scenario_id"]]
                spreaded = ql.ZeroSpreadedTermStructure(handle, ql.QuoteHandle(ql.SimpleQuote(total)), ql.Continuous)
                npv = ql.CashFlows.npv(principal + coupons, ql.YieldTermStructureHandle(spreaded), False,
                                       qd(settlement), qd(settlement))
                self.check(abs(scenario["dirty_price"] - npv) <= PRICE_TOL,
                           f"{scenario['scenario_id']} {scenario['dirty_price']} vs {npv}", bond=bond, market=doc)


if __name__ == "__main__":
    unittest.main()
