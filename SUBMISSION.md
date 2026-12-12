# Problem 1 - High-Precision Bond Pricing Engine

- **Candidate Name:** Aryan | Problem 1 - High-Precision Bond Pricing Engine
- **Institution & Roll Identifier:** Indian Institute of Technology Delhi | 2023MT10693
- **GitHub Repository Link:** https://github.com/aryankalshan/yubi-bond-engine
- **Target Commit Hash:** `4137afc5345885374f6fb417b09bfef4b0b6c239` (tested implementation; submit the final documentation tag with identical code)

## 1. Problem Definition

Build a deterministic, high-throughput bond pricer handling market snapshots,
term-sheet conventions, day counts, cash-flow schedules, and demand elasticity.
Support fixed, zero-coupon, step-rate, and scheduled amortizing bonds. Bundled
calendars and market levels are illustrative.

## 2. Solution Approach with Use Case

1. An analyst supplies JSON term sheets, calendars, market data, and settlement.
2. The engine validates inputs, builds schedules, and determines buyer entitlement.
3. The analyst prices from yield or curve, solves implied yield/Z-spread, and examines
   accrued interest, duration, convexity, DV01, and each payment's present value.
4. Portfolio shocks reuse prepared flows; auction bids produce demand ladders,
   elasticity, allocations, clearing prices, and execution VWAP.

Strict validation rejects ambiguity. One accrual formula improves consistency;
explicit conventions take precedence where library definitions differ.

## 3. User Interface Design

The CLI returns JSON or readable pricing/demand tables. The optional browser offers
Bond Pricing, Portfolio Scenarios, and Auction Demand, with keyboard access, charts,
diagnostics, and downloads. Partial failures retain valid results.
`docker compose up --build` starts the dashboard; README gives the sample-evaluation command.

## 4. System Architecture & Technical Approach

Modular C++20 separates strict JSON utilities, input contracts, calculation, and
reporting. Python's standard-library HTTP adapter invokes the executable without a
shell; the browser formats engine results.

Pipeline: terms/calendar -> schedule -> settlement entitlement -> valuation.
Dirty price is eligible-payment PV; clean equals dirty minus accrued interest, per
100 original face. Curves interpolate log discount factors without extrapolation.
Bracketed Newton solvers use log-price for stability. Prepared portfolio flows store
amount, time, pillar index, and interpolation weight, avoiding repeated schedule work.
ARCHITECTURE.md contains the component diagram.

## 5. Invariants, Concurrency & Edge Conditions

Tests enforce dirty = clean + accrued, par fixtures, monotonicity/convexity,
inverse-price round trips, zero-shock identity, and fills bounded by bids/request.
Workers write separate slots; serial input-order reduction preserves deterministic
output across worker counts within one build/platform.

Coverage includes stubs, leap February, month ends, opposite rolls, pending coupons,
negative ex-coupon accrual, negative yields, closed bonds, tied cutoffs,
undersubscription, extreme faces/year limits, malformed UTF-8/JSON, and isolated
position failures. All 101 tests passed on Linux; an earlier Windows baseline passed
101. Sanitizers passed 51 unit and 20 CLI tests, including 1,000 seeded mutations.
All 17 desktop/mobile Chrome checks passed.

## 6. Empirical Benchmarks & Performance Metrics

Measured 13 December 2026: i5-1335U, 12 Docker CPUs, 3.67 GiB VM RAM, Ubuntu 24.04/GCC 13.3;
financial core O2, CLI O1, contraction off. Seeded portfolios average approximately 28 cash flows.
Median [95% bootstrap CI], 2,000 resamples, seed 20261212; standard/stress use 30/20 samples.

| Workload | 1 worker | 2 workers | 4 workers | 8 workers |
|---|---|---|---|---|
| 10k×100, ms | 280.67 [261.68–311.57] | 190.44 [173.96–208.72] | 170.29 [158.51–188.49] | 104.73 [99.30–108.74] |
| 10k×1000, s | 2.06 [1.97–2.22] | 1.52 [1.29–1.65] | 1.79 [1.63–2.07] | 1.11 [1.04–1.26] |

Worker results are bit-identical; reference differences are below 1e-8. Raw samples, throughput,
power conditions and end-to-end intervals are in docs/benchmark_results.json. Dependency versions and hashes remain frozen.

Six cold builds plus offline samples passed: 12-CPU min/median/max 90.7/106.8/108.8s;
4-CPU 98.5/100.3/110.5s. Downloads, compilation and image import included; Docker/builder
startup excluded. Effective RAM: 3.67 GiB; power conditions varied. Evaluation needs
no CMake/Ninja download. Full records: docs/startup-validation.json.

## 7. Trade-Off Analysis & Scalability Limits

Dense results cost 32 bytes per position/scenario: 100 million pairs need 2.98 GiB per matrix.
The 10× compute projection is 15.16 seconds on two workers; it was not measured
because 12 GiB free RAM was unavailable. Benchmark comparison retains multiple matrices.
Streaming totals would reduce memory; parsing, output and contention limit linear scaling.
Floating-rate and embedded-option instruments remain outside scope.

## 8. AI Assistance Audit Log

Tools: Claude Sonnet 5.5 and Opus 5.5 for implementation/documentation; earlier Gemini
planning (model unrecorded); OpenAI Codex (GPT-6) for verification, containers,
dependency locking, edge-case corrections, documentation, and GitHub preparation. QuantLib 1.44 is the
independent non-AI reference.

AI-generated workloads allowed issue dates after settlement. The demo exposed
`SETTLEMENT_BEFORE_ISSUE`; requiring at least one month's bond age fixed generation.
A benchmark reference reused one curve across currencies; selecting per-position
curves and adding a regression test fixed the discrepancy.

An external AI-assisted review found comma stripping turned `101,25` into 10125.
Grouping validation and browser regressions now reject ambiguous decimals; BOM
handling and build-script ordering were also corrected and tested.

I reviewed the implementation, test outputs, pricing traces, and limitations with
AI-assisted tooling.

The build driver initially assumed LF CMake input; a fresh Windows clone exposed empty source lists. Normalizing CRLF and checking lists fixed it.
