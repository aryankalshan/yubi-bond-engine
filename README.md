# Problem 1 – High-Precision Bond Pricing Engine

**Candidate Name:** Aryan

**Institution & Roll Identifier:** Indian Institute of Technology Delhi | 2023MT10693

A deterministic C++20 command-line pricer with an optional browser dashboard.
It shows where a price comes from
(dated cash flows and their present values), how it moves under rate and spread shocks,
and what buyers have bid at each price level.

Architecture, financial conventions, build pins and measurements are documented below.
The required technical report is [SUBMISSION.md](SUBMISSION.md).

## Run it

### Assignment evaluation: one command

From the repository root, with Docker running:

```sh
docker compose --profile evaluation run --build --rm evaluation
```

Six fresh-builder runs completed this command in **90.7–110.5 seconds**
(median **103.6 s**): three at 12 CPUs and three at 4 CPUs. Image/package
downloads, compilation, image import and all samples are included; Docker/BuildKit
setup is excluded. See
[the measurements below](#empirical-benchmarks) for conditions; download speed and
host load still affect timings. Containers target Linux/amd64; Compose selects the
platform automatically. The financial core retains `-O2` and strict floating-point
settings; the smaller CLI/reporting optimization pass uses `-O1`.

This builds the CLI image, runs every sample workflow end to end with runtime
networking disabled, and exits successfully only when all sample checks pass.
It works in Bash, PowerShell 7, and Windows PowerShell 5.1. The dashboard below is
an additional interface. See [Dependency pinning](#dependency-pinning) for immutable
base-image, package-snapshot, exact-version, and Python hash locks, and
[SUBMISSION.md](SUBMISSION.md) for the technical report.

On Apple Silicon this pinned amd64 build uses emulation; enable Rosetta with Docker
Desktop's Apple Virtualization framework where available ([Docker settings](https://docs.docker.com/desktop/settings-and-maintenance/settings/)),
or use `./scripts/evaluate.sh` as the native fallback with a C++20 compiler and CMake installed.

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

The bundled price quotes are sample inputs for settlement **14 December 2026**.
Changing settlement keeps the entered price and shows a date warning until you
enter a price for the selected date, use a yield assumption, or choose **Curve only**.
Curve-only valuation uses the loaded market snapshot, not predicted future rates.
Dashboard yields are entered as percentages: `7.5` means 7.5%. Small nonzero entries
such as `0.075` show a unit hint and remain unchanged when sent to the engine.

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

These conventions make units, entitlement and unsupported cases explicit. Additional boundaries:

- Dates are restricted to 1900–2299. Coupon rates are nonnegative; yields and spreads may be negative.
- Inputs require explicit coupon roll, day count, end-of-month rule, calendar, currency and frequency.
- Settlement can be a weekend or holiday; no T+n settlement cycle is inferred. Before issue is an error.
- With no remaining eligible cash, a bond is `CLOSED` and has no yield or risk. Pending principal remains in price.
- Ex-coupon days are 0–60 and shorter than every coupon period; only coupons lose entitlement.
- Shocked continuously compounded pillar rates outside `[-0.99, 10]` produce
  `NON_FINITE_OR_OUT_OF_DOMAIN`; affected totals are incomplete while other curves/scenarios remain usable.
- Bid quantities can be zero, never negative. Tied prices use exact parsed equality and fractional pro-rata fills.
- Negative position face quantities represent shorts. Duplicate position IDs fail later occurrences;
  duplicate bond IDs fail all dependent positions, and duplicate scenario IDs fail the run.

## Architecture

```mermaid
flowchart TD
    Browser[Browser: HTML, CSS, JavaScript] -->|HTTP on localhost:8050| Server[Python dashboard/server.py]
    Server -->|Validated argument list via subprocess| CLI[C++ bondengine CLI]
    Terminal[Terminal or Docker CLI] --> CLI
    Files[JSON files in examples or a supplied data folder] --> IO[Input loading and validation]
    CLI --> IO
    IO --> Core[Calculation engine: bondcore]
    Core --> Reports[JSON results and diagnostics]
    Reports --> CLI
    CLI -->|stdout, stderr, exit code| Server
    Server -->|JSON response| Browser
```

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

| Suite | What it shows |
|---|---|
| `tests/unit/test_schedule.cpp` | dates, rolls, day counts, stubs, principal, ex-coupon dates |
| `tests/unit/test_boundaries.cpp` | supported year limits, extreme face values, strict UTF-8 |
| `tests/unit/test_valuation.cpp` | hand fixtures, par, entitlement, monotonicity/convexity, round trips, risk by bumping |
| `tests/unit/test_demand_portfolio.cpp` | ladder invariants, ties, zero-shock identity, worker counts, isolation |
| `tests/cli/test_cli.py` | diagnostics, partial batches, byte-identical reruns, input mutation fuzzing, the demo |
| `tests/dashboard/` | adapter validation and pass-through; browser walkthrough of all three views |
| `tests/oracle/test_oracle.py` | QuantLib 1.44: day counts, rolls, cash flows, curve/spread/yield prices, accrued, duration, convexity, shocks |
| `tests/scripts/test_benchmark.py` | portable CPU selection, subprocess failures, memory units and unavailable measurements |

Measurements and the conditions under which they were collected are recorded below.

### Verified results

The optimized Linux container passed **101 tests**: 51 C++ unit, 20 CLI,
12 QuantLib comparisons, 14 dashboard/adapter and 4 benchmark-runner tests.
Production and CMake demo outputs match byte for byte, excluding timing files.
All 17 desktop/mobile Chrome checks passed, including quote-date and yield-unit hints; the fast build also passed address
and undefined-behavior sanitizers with 1,000 input mutations.

All six fresh-builder evaluation runs passed the 180-second limit. Setup is
excluded. Environment, power conditions and measurement details are in
[Empirical benchmarks](#empirical-benchmarks).

To reproduce the container test suite:

```sh
docker build --target verify -t bondengine-verify .
```

## Dependency pinning

The Docker build pins the Ubuntu 24.04 base manifest by SHA-256 and reads packages
only from Canonical's immutable `20261210T000000Z` archive snapshot. Direct package
versions are exact; transitive packages resolve from that same frozen, signed
archive. There is no live-mirror fallback. APT index failures fail the build.

Production builds read only the `main` indexes and install GCC plus libc headers;
they do not download CMake or Ninja. The verification toolchain fetches Ninja 1.11.1
directly from the same snapshot with its explicit SHA-256 checksum and installs
pinned CMake. The optional `verify` target enables Universe from
`ubuntu-test.sources` for pip and its test-only dependencies.

`install-packages.sh` resolves dependencies through APT's signed indexes, then
uses the recorded SHA-256 values to fetch six archives concurrently, largest
first. Unknown hashes or download failures stop the build. Installation uses
`--no-download`, so a missing archive cannot silently fall back to serial network
access. TLS and signature validation remain enabled.

The minimal base has no public CA bundle. Docker downloads the official
`ca-certificates_20261130ubuntu0.24.04.1_all.deb` with a fixed SHA-256 checksum and
extracts its public roots. TLS certificate validation and APT signature/package-hash
verification remain enabled. The historical snapshot's Release-file expiry is
ignored because it is intentionally frozen; its signature remains mandatory.

| Dependency | Exact version |
|---|---|
| Ubuntu base manifest | `sha256:168a88cc61bdd95c8f871e3903d4e0a525e340c2b28a70dadd6d1503ecc7c391` |
| GCC C++ compiler | `13.3.0-6ubuntu2~24.04.1` |
| libc development headers | `2.39-0ubuntu8.13` |
| CMake | `3.28.3-1build7` |
| Ninja | `1.11.1-2` |
| Python | `3.12.3-0ubuntu2.1` |
| pip | `24.0+dfsg-1ubuntu1.3` |
| CA certificates | `20261130ubuntu0.24.04.1` |
| QuantLib test oracle | `1.44`, wheel hashes in `tests/requirements.txt` |
| Playwright test client | `1.66.0`, wheel hashes in `tests/browser-requirements.txt` |
| Greenlet test dependency | `3.5.6`, same hash lock |

The C++ engine has no third-party C++ libraries. The dashboard has no pip/npm runtime
dependencies. Oracle installation uses `--require-hashes --only-binary=:all:`.
The optional browser suite accepts Chrome using `--chrome`; the browser version is
recorded with the validation evidence.

The packaged container toolchain targets **Linux/amd64**; Compose selects that
platform explicitly. For standalone builds on another host architecture, pass
`--platform linux/amd64` (Docker emulation may be slower). Native C++ builds keep
their existing host compiler path.

The production `build-engine.sh` driver reads the source lists and fast-build
exclusions from CMakeLists.txt, groups sources in batches of four, and invokes the
pinned compiler with at most six concurrent jobs. It needs no CMake/Ninja executable.
Pricing, risk, solvers and portfolio calculations remain at `-O2`; command/reporting
uses `-O1`. Floating-point contraction stays disabled and fast-math remains off.
The verification target uses CMake with `BOND_FAST_BUILD` and four workers. Native
builds retain the original separate translation units and `-O2`; enable the fast
option explicitly if desired. Production/CMake demo output equality is checked.

Install the optional browser client with:

```sh
python -m pip install --require-hashes --only-binary=:all: -r tests/browser-requirements.txt
```

Updating a digest, snapshot, version, or hash requires rebuilding runtime targets
and rerunning verification. Host hardware and registry/network latency still affect
wall-clock startup. This is dependency reproducibility, not a claim of identical
image metadata or floating-point output across architectures.

Pins and checksums are implemented in `Dockerfile`, `docker/`, and `tests/*requirements.txt`.

## Empirical benchmarks

Measured 13 December 2026. These are recorded measurements; rerunning the procedure produces a new report under `out/`.

### Machine, build and method

Intel Core i5-1335U (10 physical cores, 12 logical processors), Docker Linux/amd64 on Windows 11;
12 Docker CPUs and 3.67 GiB effective VM RAM. The host has about 8 GB installed RAM.
Ubuntu 24.04, GCC 13.3.0; financial core `-O2`, CLI/reporting `-O1`, `-ffp-contract=off`, no fast-math.
Windows power scheme: Balanced; AC was online and the battery charging at the recorded observation.

Seeded workloads use 10,000 positions, approximately 28 eligible cash flows per position,
and 100 or 1,000 scenarios. Each worker count is measured sequentially. Compute samples include
setup, valuation, allocation and deterministic aggregation; inputs are already loaded.
Standard uses 30 repeats, stress 20. The benchmark runner records raw `samples_ms` arrays in its generated JSON report.
Intervals are 95% percentile bootstrap intervals for the median: 2,000 resamples, seed 20261212.
For exact resampling reproduction, compute uses recorded sample order; end-to-end uses ascending order.
They describe this sample window; they do not cover hardware changes, thermal drift or future load.

### Compute and worker scaling

| Workload | Workers | Median ms | 95% CI ms | Samples | M valuations/s | Speedup vs 1 |
|---|---:|---:|---|---:|---:|---:|
| standard | 1 | 280.67 | 261.68–311.57 | 30 | 3.56 | 1.00x |
| standard | 2 | 190.44 | 173.96–208.72 | 30 | 5.25 | 1.47x |
| standard | 4 | 170.29 | 158.51–188.49 | 30 | 5.87 | 1.65x |
| standard | 8 | 104.73 | 99.30–108.74 | 30 | 9.55 | 2.68x |
| stress | 1 | 2060.77 | 1971.06–2216.75 | 20 | 4.85 | 1.00x |
| stress | 2 | 1515.91 | 1286.00–1646.05 | 20 | 6.60 | 1.36x |
| stress | 4 | 1786.14 | 1626.27–2071.80 | 20 | 5.60 | 1.15x |
| stress | 8 | 1108.92 | 1042.20–1257.69 | 20 | 9.02 | 1.86x |

Each run produced bit-identical financial results between its single/multiple-worker paths. Maximum dirty-price difference from the general reference pricer: 0 per 100 face.

### End to end: process start through JSON written

| Workload/detail | Workers | Median s [95% CI] | Runs | Peak RSS MiB | Output MiB | M valuations/s |
|---|---:|---|---:|---:|---:|---:|
| standard/totals | 1 | 0.512 [0.484–0.645] | 7 | 103 | 0.02 | 1.95 |
| standard/totals | 2 | 0.434 [0.402–0.496] | 7 | 121 | 0.02 | 2.30 |
| standard/totals | 4 | 0.321 [0.313–0.339] | 7 | 121 | 0.02 | 3.11 |
| standard/totals | 8 | 0.307 [0.299–0.318] | 7 | 120 | 0.02 | 3.25 |
| standard/full | 8 | 1.073 [1.016–1.180] | 7 | 121 | 114.77 | 0.93 |
| stress/totals | 1 | 2.205 [2.175–2.530] | 5 | 378 | 0.18 | 4.53 |
| stress/totals | 2 | 1.708 [1.551–2.086] | 5 | 395 | 0.18 | 5.85 |
| stress/totals | 4 | 1.293 [1.234–1.484] | 5 | 395 | 0.18 | 7.73 |
| stress/totals | 8 | 1.269 [1.162–1.425] | 5 | 395 | 0.18 | 7.88 |

End-to-end output goes to a temporary file on the Linux filesystem. These smaller 5/7-run samples
include process startup, parsing and serialization. Full-detail stress output is intentionally omitted.

### Single-bond latency

Standard workload, last worker-sweep run. One timed call per sample; timer overhead is included.

| Kernel | p50 ns | p95 ns | p99 ns | Samples |
|---|---:|---:|---:|---:|
| price_and_risk_kernel | 574 | 1801 | 2292 | 100000 |
| settle_then_price | 1016 | 6346 | 10057 | 10000 |
| implied_yield_solve | 535 | 5194 | 7236 | 10000 |

### 10× projection: not measured

100,000 positions × 1,000 scenarios: linear projection from the measured two-worker stress median is **15.16 seconds of compute**. This is a projection, not a measured result.
One dense result matrix requires 3,200,000,000 bytes (about 2.98 GiB), before schedules, inputs and scratch storage.
The benchmark retains single/multiple-worker results for comparison, so its memory exceeds one matrix.
The host did not have the required 12 GiB free. Parsing, output and memory contention can break linear scaling.

### Reproduce

```sh
python3 scripts/benchmark.py --workers-sweep 1 2 4 8 --workloads standard stress
```

Use `--environment-file` to include host CPU/RAM/power observations. Linux/macOS child RSS is measured;
Windows reports RSS as null when unavailable. No third-party statistics package is required.

### Cold build and sample evaluation

Six empty-builder runs of the complete implementation passed the 180-second limit.
Docker Desktop/builder startup is excluded; base/package downloads, compilation,
image import and all offline sample workflows are included.

| CPU cap | Runs | Min s | Median s | Max s |
|---|---:|---:|---:|---:|
| 12 | 3 | 90.66 | 106.85 | 108.85 |
| 4 | 3 | 98.46 | 100.25 | 110.49 |

The 4-CPU/4-GiB limits are applied to isolated builders/runtime containers; Docker
Desktop settings are unchanged. Effective VM memory is only 3.67 GiB. Initial
baseline runs were on battery; AC was observed later, so before/after is not a
controlled power comparison. The initial baseline exceeded 180 seconds; the six final measurements are summarized above. The largest unnecessary
evaluation dependencies, CMake and Ninja, were removed from that build stage;
verification retains their exact pins. Financial O2, CLI O1 and strict FP remain.

A separate `--no-cache --progress=plain` run records index resolution, archive
download, installation, compilation/link and image export intervals. Stage durations
can overlap and do not sum directly to wall time. Downloads/emulation/host load can
still change startup time; these observations are not universal guarantees.

## Limits

- No floating-rate, callable/putable, inflation-linked or defaultable instruments; no curve
  bootstrapping, key-rate risk, continuous demand model or CSV.
- Bundled calendars and market levels are **illustrative**, not official or live data.
- QuantLib is not an oracle for adjusted-date yields, pending-payment accrued interest or
  30/360 February month-end yields, where conventions differ; those rest on hand fixtures
  and invariants.
- Portfolio results are held in memory (32 bytes per position × scenario).
- Determinism is claimed for one build on one platform, not across compilers or CPUs.

## Repository files

The required submission documents are `README.md` and `SUBMISSION.md`, with `Dockerfile`,
`src/` and `tests/` as specified in the assignment. `CMakeLists.txt`, `compose.yaml`,
`docker/`, `scripts/`, `examples/` and `dashboard/` supply the build, one-command run,
sample evaluation and browser interface. Git/Docker ignore rules and line-ending settings
keep those paths reproducible. The bundled font retains its required license.
