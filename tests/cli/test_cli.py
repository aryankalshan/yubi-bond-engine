"""End-to-end behaviour of the command line: failures, isolation, determinism, robustness.

Standard library only.  BONDENGINE=build/bondengine python3 -m unittest discover -s tests/cli -v
"""
import copy
import json
import os
import pathlib
import random
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
ENGINE = os.environ.get("BONDENGINE", str(ROOT / "build" / "bondengine"))
EXAMPLES = ROOT / "examples"
SEED = int(os.environ.get("FUZZ_SEED", "20261211"))
ITERATIONS = int(os.environ.get("FUZZ_ITERATIONS", "400"))


def run(*args, timeout=60):
    return subprocess.run([ENGINE, *map(str, args)], capture_output=True, text=True, timeout=timeout)


def load(name):
    return json.loads((EXAMPLES / name).read_text())


class Cli(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = pathlib.Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def write(self, name, doc):
        path = self.dir / name
        path.write_text(doc if isinstance(doc, str) else json.dumps(doc))
        return path

    def analyze(self, bonds=None, market=None, *extra):
        return run("analyze", "--bonds", bonds or EXAMPLES / "bonds.json", "--calendars",
                   EXAMPLES / "calendars.json", "--market", market or EXAMPLES / "market.json",
                   "--settlement", "2026-12-14", *extra)

    def portfolio(self, workers=1, **override):
        files = {"portfolio": EXAMPLES / "portfolio.json", "bonds": EXAMPLES / "bonds.json",
                 "calendars": EXAMPLES / "calendars.json", "market": EXAMPLES / "market.json",
                 "scenarios": EXAMPLES / "scenarios.json", **override}
        args = [x for k, v in files.items() for x in (f"--{k}", v)]
        return run("portfolio", *args, "--workers", workers)

    def assert_no_non_finite(self, text):
        def reject(token):
            raise AssertionError(f"non-finite number {token} in output")
        json.loads(text, parse_constant=reject)

    # -- determinism -----------------------------------------------------------------

    def test_repeated_runs_and_worker_counts_are_byte_identical(self):
        outputs = {self.portfolio(workers=w).stdout for w in (1, 1, 2, 3, 8)}
        self.assertEqual(len(outputs), 1)
        self.assertEqual(self.analyze().stdout, self.analyze().stdout)

    def test_spot_and_discount_factor_curves_agree(self):
        a = json.loads(self.analyze().stdout)["results"]
        b = json.loads(self.analyze(market=EXAMPLES / "market_discount_factors.json").stdout)["results"]
        for x, y in zip(a, b):
            self.assertAlmostEqual(x["curve_valuation"]["dirty_price"],
                                   y["curve_valuation"]["dirty_price"], delta=1e-10)

    def test_reported_present_values_reconcile(self):
        for r in json.loads(self.analyze().stdout)["results"]:
            v = r["curve_valuation"]
            total = sum(f.get("curve_pv_per_100", 0) for f in r["cashflows"])
            self.assertAlmostEqual(total, v["dirty_price"], delta=1e-10)
            self.assertAlmostEqual(v["dirty_price"] - v["accrued_interest"], v["clean_price"], delta=1e-10)

    # -- diagnostics ----------------------------------------------------------------

    def test_global_failures_exit_1_with_no_result(self):
        bad = {
            "malformed json": "{\"bonds\": [",
            "duplicate key": "{\"bonds\": [], \"bonds\": []}",
            "NaN": "{\"bonds\": [NaN]}",
            "wrong shape": "[1, 2]",
            "deep nesting": "[" * 100000,
        }
        for name, text in bad.items():
            p = self.analyze(bonds=self.write("b.json", text))
            self.assertEqual(p.returncode, 1, name)
            self.assertEqual(p.stdout, "", name)
            self.assertTrue(p.stderr.strip(), name)
        self.assertEqual(self.analyze(bonds=self.dir / "missing.json").returncode, 1)
        self.assertEqual(run("nonsense").returncode, 1)
        self.assertEqual(run("analyze", "--bonds").returncode, 1)
        self.assertEqual(self.analyze(None, None, "--yield", "abc").returncode, 1)
        self.assertEqual(self.analyze(None, None, "--yield", "0.1", "--clean", "99").returncode, 1)
        # Encodings written by Windows tools: a UTF-8 byte-order mark is accepted and
        # gives the same result; UTF-16 is refused with a message that names it.
        raw = (EXAMPLES / "bonds.json").read_bytes()
        bom = self.dir / "bom.json"
        bom.write_bytes(b"\xef\xbb\xbf" + raw)
        p = self.analyze(bonds=bom)
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertEqual(p.stdout, self.analyze().stdout)
        for encoding, prefix in (("utf-16-le", b"\xff\xfe"), ("utf-16-be", b"\xfe\xff"),
                                 ("utf-32-le", b"\xff\xfe\x00\x00"), ("utf-32-be", b"\x00\x00\xfe\xff")):
            for marker in (prefix, b""):
                wide = self.dir / "wide.json"
                wide.write_bytes(marker + raw.decode("utf-8").encode(encoding))
                p = self.analyze(bonds=wide)
                self.assertEqual((p.returncode, p.stdout), (1, ""), (encoding, bool(marker)))
                self.assertIn("INVALID_ENCODING", p.stderr)
                self.assertIn("UTF-8", p.stderr)

    def test_curve_rejections(self):
        base = load("market.json")

        def code(mutate):
            doc = copy.deepcopy(base)
            mutate(doc["curves"][0])
            p = self.analyze(market=self.write("m.json", doc))
            self.assertEqual(p.returncode, 1, p.stdout[:500])
            return p.stderr.split()[0].rstrip(":")

        def swap(c):
            c["pillars"][0], c["pillars"][1] = c["pillars"][1], c["pillars"][0]

        def duplicate(c):
            c["pillars"].insert(1, dict(c["pillars"][0]))

        self.assertEqual(code(swap), "INVALID_CURVE")
        self.assertEqual(code(duplicate), "INVALID_CURVE")
        self.assertEqual(code(lambda c: c.update(rate_unit="decimal")), "INCONSISTENT_UNITS")
        self.assertEqual(code(lambda c: c.pop("compounding")), "MISSING_FIELD")
        self.assertEqual(code(lambda c: c.update(type="par")), "INVALID_VALUE")
        df = load("market_discount_factors.json")
        df["curves"][0]["pillars"][2]["df"] = 0
        p = self.analyze(market=self.write("df.json", df))
        self.assertIn("INVALID_CURVE", p.stderr)

    def test_missing_horizon_is_named(self):
        doc = load("market.json")
        doc["curves"][0]["pillars"] = doc["curves"][0]["pillars"][:4]
        p = self.analyze(market=self.write("m.json", doc))
        self.assertEqual(p.returncode, 2)
        self.assertIn("missing horizon", p.stderr)
        self.assert_no_non_finite(p.stdout)

    def test_mixed_validity_keeps_good_results(self):
        p = run("analyze", "--bonds", EXAMPLES / "bonds_invalid.json", "--calendars",
                EXAMPLES / "calendars.json", "--settlement", "2026-12-14", "--yield", "0.07")
        self.assertEqual(p.returncode, 2)
        results = {r["bond_id"]: r for r in json.loads(p.stdout)["results"]}
        self.assertEqual(results["GOOD-ONE"]["status"], "OK")
        self.assertEqual(sum(r["status"] == "FAILED" for r in results.values()), len(results) - 1)
        p = self.portfolio(portfolio=EXAMPLES / "portfolio_mixed.json")
        self.assertEqual(p.returncode, 2)
        doc = json.loads(p.stdout)
        self.assertEqual(doc["status"], "partial")
        self.assertEqual(doc["failed_positions"], 3)
        self.assertTrue(any(not c["complete"] for c in doc["base_totals"]["by_currency"]))
        self.assertEqual(len(doc["positions"]), 5)

    def test_quote_for_unknown_bond_is_an_error(self):
        q = self.write("q.json", {"quotes": [{"bond_id": "TYPO", "type": "clean", "value": 99}]})
        p = self.analyze(None, None, "--quotes", q)
        self.assertEqual((p.returncode, p.stdout), (1, ""))
        self.assertIn("UNKNOWN_BOND", p.stderr)

    def test_bench_modes_agree_with_several_curves(self):
        p = run("bench", "--dir", EXAMPLES, "--repeat", "2", "--kernel-samples", "100")
        self.assertEqual(p.returncode, 0, p.stderr)
        doc = json.loads(p.stdout)
        self.assertLess(doc["reference_mode"]["max_abs_dirty_price_difference_per_100"], 1e-10)
        for key in ("single_worker", "multi_worker"):
            samples = doc[key]["compute_only"]["samples_ms"]
            self.assertEqual(len(samples), 2)
            self.assertTrue(all(isinstance(v, (int, float)) and v > 0 for v in samples))

    def test_duplicate_bond_id_is_never_guessed(self):
        doc = load("bonds.json")
        doc["bonds"].append(dict(doc["bonds"][0], coupon_rate=0.2))
        p = self.portfolio(bonds=self.write("b.json", doc))
        self.assertEqual(p.returncode, 2)
        self.assertIn("AMBIGUOUS_BOND_ID", p.stderr)

    def test_empty_portfolio(self):
        p = self.portfolio(portfolio=self.write("p.json", {"portfolio_id": "E", "positions": []}))
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertEqual(json.loads(p.stdout)["note"], "EMPTY_PORTFOLIO")

    def test_huge_quantities_and_shocks_never_serialise_infinity(self):
        port = load("portfolio.json")
        for position in port["positions"]:
            position["quantity_face"] = 1.7e308 if position["quantity_face"] > 0 else -1.7e308
        p = self.portfolio(portfolio=self.write("p.json", port))
        self.assertIn(p.returncode, (0, 2), p.stderr)
        self.assert_no_non_finite(p.stdout)
        for shock in (-100000, -99999, 100000):
            scen = {"scenarios": [{"id": "x", "parallel_bp": shock}]}
            p = self.portfolio(scenarios=self.write("s.json", scen))
            self.assertEqual(p.returncode, 2, p.stderr)
            doc = json.loads(p.stdout)
            self.assertEqual(doc["status"], "partial")
            self.assertTrue(any(e["code"] == "NON_FINITE_OR_OUT_OF_DOMAIN" for e in doc["errors"]))
            self.assert_no_non_finite(p.stdout)

    def test_partial_book_is_labelled(self):
        p = run("demand", "--book", EXAMPLES / "book_partial.json")
        self.assertEqual(p.returncode, 0, p.stderr)
        doc = json.loads(p.stdout)
        self.assertIn("PARTIAL BOOK", doc["coverage_note"])
        self.assertEqual([s["status"] for s in doc["sizes"]], ["ZERO_SIZE", "FILLED", "UNDERSUBSCRIBED"])
        self.assertIsNone(doc["sizes"][2]["uniform_price_clearing_price"])

    def test_invalid_bids_fail_the_whole_book(self):
        for change in ({"price": -1}, {"quantity": -5}, {"price": "100"}, {"extra": 1}):
            doc = load("book.json")
            doc["bids"][0].update(change)
            p = run("demand", "--book", self.write("book.json", doc))
            self.assertEqual((p.returncode, p.stdout), (1, ""), change)

    # -- robustness -----------------------------------------------------------------

    def test_random_mutations_never_crash(self):
        """Mutate valid inputs; the engine must answer with exit 0, 1 or 2 and finite JSON."""
        rng = random.Random(SEED)
        junk = [0, -1, 1, 2, 3, 12, 1e308, -1e308, 1e-320, 10 ** 12, "", "x", "2026-02-29", "2299-12-31",
                "1900-01-01", "2020-06-15", None, True, False, [], {}, [1], {"a": 1}]
        inputs = {"portfolio": "portfolio.json", "bonds": "bonds.json", "calendars": "calendars.json",
                  "market": "market.json", "scenarios": "scenarios.json"}
        docs = {k: load(v) for k, v in inputs.items()}
        docs["calendars"]["calendars"][1]["holidays"] = docs["calendars"]["calendars"][1]["holidays"][:60]

        def nodes(x, out):
            items = x.items() if isinstance(x, dict) else enumerate(x) if isinstance(x, list) else []
            for k, v in items:
                out.append((x, k))
                nodes(v, out)
            return out

        codes = {0: 0, 1: 0, 2: 0}
        for i in range(ITERATIONS):
            target = rng.choice(["portfolio", "bonds", "bonds", "bonds", "market", "scenarios", "calendars"])
            doc = copy.deepcopy(docs[target])
            for _ in range(rng.randint(1, 3)):
                parent, key = rng.choice(nodes(doc, []))
                action = rng.random()
                if action < 0.15:
                    del parent[key]
                    if not nodes(doc, []):
                        break
                elif action < 0.4 and isinstance(parent[key], (int, float)) and not isinstance(parent[key], bool):
                    parent[key] = parent[key] * rng.choice([-1, 0, 0.5, 2, 1000, 1e6])
                else:
                    parent[key] = copy.deepcopy(rng.choice(junk))
            files = {k: self.write(f"{k}.json", doc if k == target else docs[k]) for k in docs}
            p = self.portfolio(workers=2, **files)
            replay = f"seed {SEED} iteration {i} target {target}: {json.dumps(doc)[:2000]}"
            self.assertIn(p.returncode, (0, 1, 2), f"{replay}\n{p.stderr[-2000:]}")
            self.assertNotIn("INTERNAL_ERROR", p.stderr, replay)
            if p.returncode != 1:
                self.assert_no_non_finite(p.stdout)
            codes[p.returncode] += 1
        self.assertGreater(codes[1], 0)
        self.assertGreater(codes[2], 0)

    def test_demo_runs_end_to_end(self):
        p = run("demo", "--data", EXAMPLES, "--out", self.dir / "out", timeout=180)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assertNotIn("FAIL ", p.stdout)

    def test_malformed_utf8_is_rejected_before_output(self):
        base = json.dumps(load("book.json")).encode()
        for invalid in (b'\x80', b'\xc0\xaf', b'\xed\xa0\x80', b'\xf4\x90\x80\x80'):
            path = self.dir / "invalid-utf8.json"
            path.write_bytes(base.replace(b'"AUCTION-1"', b'"' + invalid + b'"'))
            p = run("demand", "--book", path)
            self.assertEqual((p.returncode, p.stdout), (1, ""))
            self.assertIn("INVALID_JSON", p.stderr)

    def test_verification_helpers_validate_every_case_before_output(self):
        valid = {"convention": "ACT/360", "start": "2026-01-01", "end": "2026-07-01"}
        invalid = [None, {**valid, "eom": "false"}, {**valid, "frequency": 1e300},
                   {**valid, "frequency": 1.5}, {**valid, "reference": "dates"},
                   {**valid, "reference": ["2026-07-01", "2026-01-01"]},
                   {**valid, "reference": ["2026-01-01", "2026-01-01"]},
                   {**valid, "surprise": 1}]
        for case in invalid:
            p = run("daycount", "--input", self.write("dc.json", {"cases": [valid, case]}))
            self.assertEqual((p.returncode, p.stdout), (1, ""), case)
        for cases in (None, {}, "wrong", 42):
            p = run("daycount", "--input", self.write("dc.json", {"cases": cases}))
            self.assertEqual((p.returncode, p.stdout), (1, ""), cases)
        for case in ({"date": "2026-01-01", "roll": "Following", "extra": 1},
                     {"date": "2026-01-01", "roll": False}, {}):
            p = run("adjust", "--calendars", EXAMPLES / "calendars.json", "--input",
                    self.write("adjust.json", {"calendar": "WEEKENDS", "cases": [
                        {"date": "2026-01-01", "roll": "Following"}, case]}))
            self.assertEqual((p.returncode, p.stdout), (1, ""), case)

    def test_on_off_options_reject_misspellings(self):
        p = run("portfolio", "--timings", "onn")
        self.assertEqual((p.returncode, p.stdout), (1, ""))
        self.assertIn("--timings", p.stderr)
        p = run("bench", "--dir", self.dir, "--reference", "offf")
        self.assertEqual((p.returncode, p.stdout), (1, ""))
        self.assertIn("--reference", p.stderr)

    def test_modified_calendar_roll_at_coverage_boundary(self):
        for start, end, date, roll, expected in (
            ("2026-01-01", "2026-01-31", "2026-01-31", "ModifiedFollowing", "2026-01-30"),
            ("2026-02-01", "2026-02-28", "2026-02-01", "ModifiedPreceding", "2026-02-02"),
        ):
            calendar = {"calendars": [{"id": "EDGE", "source": "regression fixture", "weekend": ["SAT", "SUN"],
                                      "coverage_start": start, "coverage_end": end, "holidays": []}]}
            p = run("adjust", "--calendars", self.write("calendar.json", calendar), "--input",
                    self.write("adjust.json", {"calendar": "EDGE", "cases": [{"date": date, "roll": roll}]}))
            self.assertEqual(p.returncode, 0, p.stderr)
            self.assertEqual(json.loads(p.stdout), {"dates": [expected]})


if __name__ == "__main__":
    unittest.main()
