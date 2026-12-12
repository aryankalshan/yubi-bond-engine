# bondengine — Yubi Problem 1, High-Precision Bond Pricing Engine

A deterministic C++20 command-line pricer with an optional browser dashboard.
It shows where a price comes from
(dated cash flows and their present values), how it moves under rate and spread shocks,
and what buyers have bid at each price level.

The tag `submission-2023MT10693` selects the final prepared commit on `main`,
including the refreshed report. Its code and build inputs are identical to tested
implementation `ee25dd2978f091e03858d726e41325bc52e895d6`, which the report cites.
The [startup review](docs/STARTUP_REVIEW.md) records the optimized cold-build timing;
the [patch review](docs/PATCH_REVIEW.md) records the preceding input corrections;
the [edge-case review](docs/EDGE_CASE_REVIEW.md) and
[full project review](docs/PROJECT_REVIEW.md) preserve earlier evidence.
All 101 tests passed on Windows and Linux. The final report is [SUBMISSION.md](SUBMISSION.md).
No assignment submission has been sent.

## Run it

### Assignment evaluation: one command

From the repository root, with Docker running:

```sh
docker compose --profile evaluation run --build --rm evaluation
```

The committed optimized version completed this command in **134.6 seconds** with
a fresh empty builder, including image/package downloads, compilation, image import
and all sample workflows. Docker/BuildKit setup is excluded. See
[the timing record](docs/startup-validation.json) for conditions; download speed and
host load still affect timings. Containers target Linux/amd64; Compose selects the
platform automatically. The financial core retains `-O2` and strict floating-point
settings; the smaller CLI/reporting optimization pass uses `-O1`.

This builds the CLI image, runs every sample workflow end to end with runtime
networking disabled, and exits successfully only when all sample checks pass.
It works in Bash, PowerShell 7, and Windows PowerShell 5.1. The dashboard below is
an additional interface. See [docker/README.md](docker/README.md) for immutable
base-image, package-snapshot, exact-version, and Python hash locks, and
[docs/SUBMISSION_CHECKLIST.md](docs/SUBMISSION_CHECKLIST.md) for final submission steps.

### Full application: one command

Install Docker Desktop with Linux containers (or Docker Engine with the Compose plugin),
start Docker, and run this from the repository folder containing `compose.yaml`:

```sh
docker compose up --build
```

Open **http://localhost:8050/** for Bond Pricing, Portfolio Scenarios, and Auction Demand.
This command builds the `bondengine-dashboard:local` image, compiles the C++ engine,
packages the Python server and all browser assets, and starts the application. You do
not need to install C++, CMake, Python, or npm on the host. The first build needs network
access for Ubuntu and its packages; the application uses the bundled sample data and
does not need external services at runtime.

Press **Ctrl+C** to stop the foreground application. Use `docker compose up --build -d`
to run it in the background, `docker compose logs -f` to view logs, and
`docker compose down` to stop and remove its container and network.

If port 8050 is occupied, set `BONDENGINE_PORT` before running Compose. For example in
PowerShell: `$env:BONDENGINE_PORT = "8051"`, then run the same command and open
http://localhost:8051/. The published port binds only to the host's loopback interface.

**Image availability:** this GitHub repository contains the Dockerfile and Compose
configuration. The commands build images locally; a prebuilt image has not been
published to Docker Hub or GitHub Container Registry.

### CLI evaluation: build and run

**Equivalent direct Docker command** (Docker with BuildKit; the build needs network
access for the pinned base and package snapshot, the run needs none):

```sh
docker build -t bondengine . && docker run --rm bondengine
```

This runs every sample workflow and then exits. After the first build, the single
command `docker run --rm bondengine` reruns the evaluation using the local image.
The `&&` form works in Bash and PowerShell 7; in Windows PowerShell 5.1, run the build
and run commands on separate lines, running the second only if the build succeeds.

Without Docker (CMake ≥ 3.22 and a C++20 compiler, verified with GCC 13.3):

```sh
./scripts/evaluate.sh          # builds, runs every sample workflow, writes out/
```

To keep the result files from the container: `docker run --rm -v "$PWD/out:/tmp/out" bondengine`.

## Dashboard (optional)

A browser workspace over the same engine: Bond Pricing, Portfolio Scenarios and Auction
Demand. It is not needed for the evaluation command above.

The container option is `docker compose up --build` as described above. To run directly
on the host instead:

```sh
./scripts/dashboard.sh          # builds the engine if needed, then serves the dashboard
```

Open **http://localhost:8050/**. It opens on Bond Pricing with the bundled `FIX-2031`
example. Python 3.9+ standard library only; no network access, no npm, no CDN.

Other ways to start it:

```sh
python3 dashboard/server.py --engine build/bondengine --port 8050 [--data examples]
py dashboard\server.py --engine build\bondengine.exe                # Windows executable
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
Inside the dashboard container it listens on `0.0.0.0`; Compose publishes it only on
`127.0.0.1` on the host. Localhost Host validation remains enabled.

Display units: prices and accrued interest per 100 original face (4 dp), yields in percent,
spreads in basis points, portfolio values in each position's currency. Yields are typed as
percent and sent to the engine as decimals.

Checks: `python3 -m unittest discover -s tests/dashboard -p "test_*.py"` (adapter, stdlib
only, part of `scripts/verify.sh`) and `python3 tests/dashboard/browser_check.py --chrome
/path/to/chrome` (Playwright: every view at 1440 px and 390 px, keyboard paths, partial and
invalid inputs, downloads). Add `--base-url http://localhost:8050` to the browser check
to test an already running dashboard container instead of starting a native server.
Install its pinned client dependencies using
`python -m pip install --require-hashes --only-binary=:all: -r tests/browser-requirements.txt`.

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

All are strict UTF-8 JSON (a byte-order mark is ignored): unknown or duplicate keys are errors. Rates are decimals, shocks are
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

See [ARCHITECTURE.md](ARCHITECTURE.md) for the component diagram, request flow,
container targets, numerical pipeline, and test boundaries.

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

The benchmark runner supports Linux, macOS, and Windows. On Windows, pass the
native executable with `--engine build/bondengine.exe`. Peak process RSS is
reported as `null` when the operating system's `wait4` measurement is unavailable;
wall time, output size, and engine phase timings are still recorded. CPU affinity
is used where available, with a CPU-count fallback and a maximum of 256 workers.

| Suite | What it shows | Features |
|---|---|---|
| `tests/unit/test_schedule.cpp` | dates, rolls, day counts, stubs, principal, ex-coupon dates | F1–F3 |
| `tests/unit/test_boundaries.cpp` | supported year limits, extreme face values, strict UTF-8 | F1–F3, N4 |
| `tests/unit/test_valuation.cpp` | hand fixtures, par, entitlement, monotonicity/convexity, round trips, risk by bumping | F3–F6, N2 |
| `tests/unit/test_demand_portfolio.cpp` | ladder invariants, ties, zero-shock identity, worker counts, isolation | F7, F8, N1, N4 |
| `tests/cli/test_cli.py` | diagnostics, partial batches, byte-identical reruns, input mutation fuzzing, the demo | F9, N1, N4 |
| `tests/dashboard/` | adapter validation and pass-through; browser walkthrough of all three views | F9 |
| `tests/oracle/test_oracle.py` | QuantLib 1.44: day counts, rolls, cash flows, curve/spread/yield prices, accrued, duration, convexity, shocks | N2 |
| `tests/scripts/test_benchmark.py` | portable CPU selection, subprocess failures, memory units and unavailable measurements | N3 |

Results are in [docs/BENCHMARKS.md](docs/BENCHMARKS.md). Feature-by-feature evidence is
in [docs/TRACEABILITY.md](docs/TRACEABILITY.md).

### Container verification

The following measurements describe the prepared submission revision, verified on
11 December 2026 using Docker Desktop with Linux/amd64 containers. Current branch
results are listed in [docs/STARTUP_REVIEW.md](docs/STARTUP_REVIEW.md).

- With the final dependency pins, a clean Git export built in a fresh isolated
  builder and completed the offline demo in **129.018 seconds**, including the
  base-image download and image import. Docker/builder installation was excluded.
  An uncached build with the base already present took 71.074 seconds including
  the demo; the exact cached Compose evaluation command took 4.395 seconds.
  See [docs/BENCHMARKS.md](docs/BENCHMARKS.md) and
  [docs/container-validation.json](docs/container-validation.json) for environment
  details and the limits of these single-run measurements.
- The default CLI image built from the official Ubuntu 24.04 base. The full sample
  demo passed with container networking disabled (`docker run --rm --network none bondengine`).
- The Compose dashboard image built, started, and passed its HTTP health check.
- All **79 tests** passed inside the `verify` build target: 43 C++ unit, 16 CLI,
  12 QuantLib comparison, and 8 dashboard API tests.
- The full Chrome browser walkthrough passed against the running dashboard container,
  including all three views, keyboard navigation, JSON downloads, error states, and
  layouts at 1440 px and 390 px. The native-server browser test also passed.

To reproduce the container test suite:

```sh
docker build --target verify -t bondengine-verify .
```

## Limits

- No floating-rate, callable/putable, inflation-linked or defaultable instruments; no curve
  bootstrapping, key-rate risk, continuous demand model or CSV.
- Bundled calendars and market levels are **illustrative**, not official or live data.
- QuantLib is not an oracle for adjusted-date yields, pending-payment accrued interest or
  30/360 February month-end yields, where conventions differ; those rest on hand fixtures
  and invariants.
- Portfolio results are held in memory (32 bytes per position × scenario).
- Determinism is claimed for one build on one platform, not across compilers or CPUs.
