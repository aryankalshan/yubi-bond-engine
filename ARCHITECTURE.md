# Architecture

The application has one C++20 calculation engine and two interfaces: the command line
and an optional browser dashboard. Both interfaces use the same pricing code. Inputs
are JSON files; no database, external pricing API, Node.js server, or cloud service is
required.

## Components and request flow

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

| Component | Location | Responsibility |
|---|---|---|
| Browser interface | `dashboard/static/` | Bond Pricing, Portfolio Scenarios, Auction Demand, charts, tables, and JSON downloads. Fonts and assets are bundled locally. |
| HTTP adapter | `dashboard/server.py` | Serves assets, validates requests, starts the engine, and returns the engine result, diagnostics, and exit code. Uses only the Python standard library. |
| Command interface | `src/cli/` | Parses commands and options, loads inputs, calls core operations, and writes reports. Entry point: `src/cli/main.cpp`. |
| Input contracts | `src/io/` | Converts JSON documents into typed bond, calendar, market, portfolio, scenario, and auction inputs. |
| Calculation engine | `src/core/` | Dates, calendars, day counts, schedules, entitlement, accrued interest, pricing, solvers, risk, portfolio scenarios, and auction demand. No file or network I/O. |
| Shared utilities | `src/util/` | Strict JSON parsing, JSON output, and structured diagnostics. |
| Sample inputs | `examples/` | Illustrative bonds, calendars, curves, quotes, portfolios, scenarios, and auction books. |

For example, pricing `FIX-2031` follows this path:

1. The browser sends `POST /api/analyze` with the bond identifier, settlement date,
   quote type, and quote value. Yield percentages are converted to decimals before
   transmission.
2. The Python adapter validates identifiers, real ISO dates, finite numbers, and
   permitted input filenames. It invokes the executable with a list of arguments,
   without a shell.
3. The CLI loads the relevant JSON files, builds the schedule, applies settlement
   entitlement, and calculates accrued interest, valuation, implied yield or spread,
   and risk as applicable.
4. The engine writes JSON to stdout and diagnostics to stderr. The adapter returns
   those results with the exit code and elapsed time.
5. The browser formats the result. Exit code `2` retains valid partial results; exit
   code `1` displays diagnostics and leaves the previous result marked stale.

The other calculation endpoints are `POST /api/schedule`, `POST /api/portfolio`, and
`POST /api/demand`. `GET /api/meta` supplies the available sample inputs and
`GET /api/health` reports adapter availability and the number of calculation runs.

## Numerical pipeline

```text
Bond terms + calendar
    -> dated coupon and principal schedule
    -> settle(date): eligible cash flows, accrued interest, yield times
    -> yield valuation or curve valuation
    -> implied yield / Z-spread and duration / convexity / DV01
```

Schedules are built from unadjusted accrual dates; business-day conventions determine
payment dates. Settlement determines which payments the buyer receives, including
ex-coupon behavior. Prices are per 100 original face, and dirty price equals clean
price plus accrued interest.

Curve valuation interpolates log discount factors without extrapolation. Yield and
Z-spread solvers work within documented bounded domains. See
[ASSUMPTIONS.md](ASSUMPTIONS.md) for the exact financial conventions and known
differences from QuantLib.

For portfolios, the engine prepares each cash flow's amount, settlement-relative time,
curve pillar index, and interpolation weight once. Scenarios shift curve nodes and
spreads, then reuse that preparation. Worker threads write to separate result slots;
totals are summed serially in input order. Deterministic output is expected within one
build and platform, including across worker counts.

Auction demand groups bids by price, builds a cumulative demand ladder, calculates
midpoint arc elasticity, and reports fills for requested sizes. A uniform clearing
price is reported only when the requested size is fully subscribed; execution VWAP
is reported separately.

## Container packaging

The [Dockerfile](Dockerfile) uses multiple build stages:

| Target | Contents and behavior |
|---|---|
| `base` | Digest-pinned Ubuntu, checksum-verified public CA roots, and a fixed signed package snapshot. |
| `compiler` | Ubuntu 24.04 with pinned GCC 13 and libc headers. |
| `toolchain` | Extends `compiler` with pinned CMake and Ninja for verification. |
| `build` | Compiles the production executable with the small shell driver and CMake's source lists. |
| `verify` | Builds and runs the C++ unit, CLI, QuantLib, dashboard API, and benchmark-runner regression suites. QuantLib is a test dependency. Browser automation runs separately. |
| `cli` | Ubuntu runtime, the compiled executable, and sample JSON files. Runs the full demo by default. |
| `dashboard` | Extends `cli` with Python and the dashboard assets. Starts the HTTP server on container port 8050 and includes an HTTP health check. |
| `runtime` | The final default target; inherits the CLI image so the original evaluation command retains its behavior. |

[compose.yaml](compose.yaml) selects the `dashboard` target and publishes container
port 8050 on `127.0.0.1:8050` on the host. Run the full browser application with:

```sh
docker compose up --build
```

The server binds to all interfaces inside its container so Docker can forward traffic;
the host port remains local and the adapter still validates Host headers. The health
check tests HTTP availability; it does not perform a bond valuation. The server checks
the engine during startup, and integration tests exercise actual calculations.

Run the CLI sample evaluation with one cross-platform command:

```sh
docker compose --profile evaluation run --build --rm evaluation
```

The evaluation service selects `runtime`, disables runtime networking, runs all
sample workflows, and exits. The dashboard remains outside that evaluation service.
An equivalent direct Docker command is:

```sh
docker build -t bondengine . && docker run --rm bondengine
```

Images are built locally from this repository. No prebuilt registry image is currently
published. Build tools are left out of the runtime targets; the dashboard has no npm
or pip runtime dependencies. There are no required volumes or external services.
The exact base, package snapshot, package versions, and test-wheel hashes are
documented in [docker/README.md](docker/README.md).

## Validation boundaries

Container startup uses a frozen Main-only package index and largest-first parallel
SHA-256-verified dependency downloads. Evaluation builds need no CMake/Ninja download;
verification retains pinned CMake/Ninja and adds the frozen Universe index. Both
production and CMake's `BOND_FAST_BUILD` group sources, keep financial calculations
at `-O2`, and compile CLI/reporting at `-O1`. No pricing algorithm or tolerance is
relaxed. The packaged image targets
Linux/amd64; Compose selects that architecture. See [docker/README.md](docker/README.md).

- C++ unit tests cover schedules, conventions, valuation, risk, demand, and portfolio
  invariants.
- CLI tests cover invalid inputs, partial failures, deterministic output, sample
  workflows, and 400 seeded input mutations.
- QuantLib comparisons independently check matching financial conventions. Hand
  fixtures cover conventions where the implementations intentionally differ.
- Dashboard API tests cover validation, HTTP handling, diagnostics, and unchanged
  engine results.
- Playwright browser checks cover all three views, pricing interactions, downloads,
  keyboard access, error states, and desktop/mobile layouts.

The optimized Linux container passed 101 unit/CLI/oracle/API/benchmark-runner
tests and sanitizer checks with 1,000 input mutations. The latest browser run passed
17 desktop/mobile checks, including price-date and yield-unit hints. An earlier Windows
baseline passed 101 tests; final-polish engine changes are verified on Linux.
The current environment, timing and result summary is in
[docs/startup-validation.json](docs/startup-validation.json). Run commands are in
[README.md](README.md).
