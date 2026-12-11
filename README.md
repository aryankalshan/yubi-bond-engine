# bondengine — Yubi Problem 1, High-Precision Bond Pricing Engine

A headless, deterministic C++20 command-line pricer. It shows where a price comes from
(dated cash flows and their present values), how it moves under rate and spread shocks,
and what buyers have bid at each price level.

## Run it

**One evaluation command** (Docker with BuildKit; the build needs network access to pull
the base image and Ubuntu packages, the run needs none):

```sh
docker build -t bondengine . && docker run --rm bondengine
```

Without Docker (CMake ≥ 3.22 and a C++20 compiler, verified with GCC 13.3):

```sh
./scripts/evaluate.sh          # builds, runs every sample workflow, writes out/
```

To keep the result files from the container: `docker run --rm -v "$PWD/out:/tmp/out" bondengine`.

## Dashboard (optional)

A browser workspace over the same engine: Bond Pricing, Portfolio Scenarios and Auction
Demand. It is not needed for the evaluation command above.

```sh
./scripts/dashboard.sh          # builds the engine if needed, then serves the dashboard
```

Open **http://localhost:8050/**. It opens on Bond Pricing with the bundled `FIX-2031`
example. Python 3.9+ standard library only; no network access, no npm, no CDN.

Other ways to start it:

```sh
python3 dashboard/server.py --engine build/bondengine --port 8050 [--data examples]
py dashboard\server.py --engine build\Release\bondengine.exe        # Windows (MSVC build)
BONDENGINE=/path/to/bondengine python3 dashboard/server.py
```

How it works: `dashboard/server.py` serves `dashboard/static/` and answers
`POST /api/analyze | /api/schedule | /api/portfolio | /api/demand`. Each request is validated
(identifiers, ISO dates, finite numbers, and only the known file names inside `--data`),
turned into an argument list for the executable (never a shell), and the engine's JSON,
exit code and stderr come back unchanged. The browser only formats numbers. Exit code 2
results are shown with their diagnostics; exit code 1 shows the diagnostics and keeps the
last result dimmed; your inputs are never reset. Every view has **Download JSON** for the
raw engine result. The server binds to `127.0.0.1` and rejects other `Host` headers.

Display units: prices and accrued interest per 100 original face (4 dp), yields in percent,
spreads in basis points, portfolio values in each position's currency. Yields are typed as
percent and sent to the engine as decimals.

Checks: `python3 -m unittest discover -s tests/dashboard -p "test_*.py"` (adapter, stdlib
only, part of `scripts/verify.sh`) and `python3 tests/dashboard/browser_check.py --chrome
/path/to/chrome` (Playwright: every view at 1440 px and 390 px, keyboard paths, partial and
invalid inputs, downloads).

## Use your own data

Every sample goes through the same commands you would use. Mount a folder and point at it:

```sh
alias be='docker run --rm -v "$PWD/mydata:/data" bondengine'      # or: ./build/bondengine
be analyze   --bonds /data/bonds.json --calendars /data/calendars.json \
             --market /data/market.json --quotes /data/quotes.json --settlement 2026-12-14
be analyze   --bonds /data/bonds.json --calendars /data/calendars.json \
             --bond-id FIX-2031 --clean 101.25 --settlement 2026-12-14 --format text
be schedule  --bonds /data/bonds.json --calendars /data/calendars.json
be portfolio --portfolio /data/portfolio.json --bonds /data/bonds.json \
             --calendars /data/calendars.json --market /data/market.json \
             --scenarios /data/scenarios.json --workers 4
be demand    --book /data/book.json --sizes 60,150,400
```

Results go to stdout as JSON (`--format text` for a readable table on `analyze` and
`demand`). Diagnostics and timings go to stderr. Exit code `0` = complete, `2` = some
items failed and the rest are reported, `1` = input or usage error, no result.

A text trace of one price:

```
  coupon    2026-06-15 2026-12-15 2026-12-15     3.625000     3.624326  ELIGIBLE
  ...
  principal            2031-06-15 2031-06-16   100.000000    73.608906  ELIGIBLE
  accrued interest 3.605191
  yield price (PV column): dirty 104.855191 - accrued 3.605191 = clean 101.250000
```

## Input files

All are strict JSON: unknown or duplicate keys are errors. Rates are decimals, shocks are
basis points, dates are `YYYY-MM-DD`. Complete examples are in [`examples/`](examples).

| File | Shape |
|---|---|
| calendars | `{"calendars":[{id, source, weekend:["SAT","SUN"], coverage_start, coverage_end, holidays:[date]}]}` |
| bonds | `{"bonds":[{id, type, currency, face, issue_date, maturity_date, coupon_rate, frequency, day_count, calendar, coupon_roll, end_of_month, …}]}` |
| market | `{snapshot_id, as_of, curves:[{id, currency, time_basis, type:"spot"\|"discount", compounding, rate_unit, default, pillars:[{date, rate\|df}]}]}` |
| quotes | `{"quotes":[{bond_id, type:"clean"\|"dirty"\|"yield", value}]}` |
| portfolio | `{portfolio_id, settlement, positions:[{position_id, bond_id, quantity_face, settlement?, curve_id?, z_spread? \| quote?}]}` |
| scenarios | `{"scenarios":[{id, parallel_bp?, tenor_shifts_bp?:[{years, bp}], spread_bp?, currency?}]}` |
| book | `{book_id, security_id, currency, quantity_unit, price_basis, coverage:"complete"\|"partial", sizes:[n], bids:[{bidder?, price, quantity}]}` |

Optional bond fields: `redemption_roll` (defaults to `coupon_roll`), `day_count_eom`
(required for 30U/360), `first_coupon_date`, `penultimate_coupon_date`,
`step_schedule:[{from, rate}]`, `amortization:[{date, amount}]` (units of `face`),
`ex_coupon:{days, day_type:"calendar"|"business"}`, `description`. Zero-coupon bonds need
`redemption_roll`, and `frequency` sets their yield compounding.

## Conventions

| Topic | Rule |
|---|---|
| Quote basis | per 100 **original** face, also for amortizers |
| Instruments | fixed bullet, zero coupon, step-up/down, scheduled amortizing |
| Day counts | `ACT/360`, `ACT/365F`, `ACT/ACT ISDA`, `ACT/ACT ICMA`, `30U/360`, `30E/360`. Aliases: `ACT/365 FIXED`, `ACT/ACT ISMA`, `30/360 US`, `EUROBOND`. Bare `30/360`, `ACT/ACT`, `ACT/365` are rejected |
| Rolls | Unadjusted, Following, ModifiedFollowing, Preceding, ModifiedPreceding; coupon and redemption separately |
| Grid and stubs | anchored on `penultimate_coupon_date`, else maturity; irregular periods need explicit boundary dates; stubs shorter than two regular periods |
| Coupon | rate × outstanding × day-count fraction of the **unadjusted** period |
| Entitlement | payment date strictly after settlement; ex-coupon starts N days before the payment date, inclusive; principal is never ex |
| Accrued | pending coupons of finished periods + running accrual; negative inside an ex window. `dirty = clean + accrued` |
| Yield | compounded at coupon frequency; time in quasi-coupon periods (`E − A` for 30/360); domain −0.99×f … 10 |
| Curve | log-linear discount factors, DF=1 at `as_of`, no extrapolation; values stated at settlement |
| Z-spread | constant, continuously compounded; domain −0.99 … 10 |
| Risk | yield risk: shock the quoted yield. Curve risk: parallel shift of continuous zero rates. DV01 = price fall for +1bp |
| Shocks | parallel and piecewise-linear tenor shifts on zero rates at curve pillars; spread shock added to each position's Z-spread |
| Demand | midpoint arc elasticity between price levels; uniform clearing price only when fully subscribed; execution VWAP is labelled separately |

Reasoning behind each choice is in [ASSUMPTIONS.md](ASSUMPTIONS.md).

## Architecture

```
src/util   strict JSON reader, streaming writer, diagnostics
src/core   dates, calendars, day counts, schedule → entitlement → valuation/solvers/risk,
           curve, demand ladder, portfolio engine            (no I/O)
src/io     input contracts and validation
src/cli    analyze, schedule, portfolio, demand, bench, demo
dashboard  optional localhost adapter (server.py) and static browser front end
```

`terms + calendar → schedule` (built once) `→ settle(date)` (entitlement, accrued, yield
times) `→ value` (yield or curve). The portfolio engine reduces each position to
`(amount, time, pillar index, weight)` once, then each scenario only shifts the curve
nodes and sums exponentials. Workers write to their own slots and totals are summed
serially in input order, so output bytes do not depend on the worker count.

## Verify and benchmark

```sh
pip install -r tests/requirements.txt && ./scripts/verify.sh   # or: docker build --target verify .
python3 scripts/benchmark.py                                  # demo, standard and stress workloads
```

| Suite | What it shows | Features |
|---|---|---|
| `tests/unit/test_schedule.cpp` | dates, rolls, day counts, stubs, principal, ex-coupon dates | F1–F3 |
| `tests/unit/test_valuation.cpp` | hand fixtures, par, entitlement, monotonicity/convexity, round trips, risk by bumping | F3–F6, N2 |
| `tests/unit/test_demand_portfolio.cpp` | ladder invariants, ties, zero-shock identity, worker counts, isolation | F7, F8, N1, N4 |
| `tests/cli/test_cli.py` | diagnostics, partial batches, byte-identical reruns, input mutation fuzzing, the demo | F9, N1, N4 |
| `tests/dashboard/` | adapter validation and pass-through; browser walkthrough of all three views | F9 |
| `tests/oracle/test_oracle.py` | QuantLib 1.44: day counts, rolls, cash flows, curve/spread/yield prices, accrued, duration, convexity, shocks | N2 |

Results are in [docs/BENCHMARKS.md](docs/BENCHMARKS.md). Feature-by-feature evidence is
in [docs/TRACEABILITY.md](docs/TRACEABILITY.md).

## Limits

- No floating-rate, callable/putable, inflation-linked or defaultable instruments; no curve
  bootstrapping, key-rate risk, continuous demand model, dashboard or CSV.
- Bundled calendars and market levels are **illustrative**, not official or live data.
- QuantLib is not an oracle for adjusted-date yields, pending-payment accrued interest or
  30/360 February month-end yields, where conventions differ; those rest on hand fixtures
  and invariants.
- Portfolio results are held in memory (32 bytes per position × scenario).
- Determinism is claimed for one build on one platform, not across compilers or CPUs.
