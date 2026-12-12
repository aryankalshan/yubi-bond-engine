# Problem 1 - High-Precision Bond Pricing Engine

- **Candidate Name:** Aryan
- **Institution & Roll Identifier:** Indian Institute of Technology Delhi | 2023MT10693
- **GitHub Repository Link:** https://github.com/aryankalshan/yubi-bond-engine
- **Target Commit Hash:** `b5d891e05b99ef5f5b7d79d66fc8523c4a3a2098` (tested implementation; submit the final documentation tag with identical code)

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
position failures. All 101 unit/CLI/oracle/API/benchmark-runner tests passed on
Windows and Linux. Sanitizers passed 51 unit and 20 CLI tests, including 1,000 seeded
mutations. All 17 desktop/mobile Chrome checks passed.

## 6. Empirical Benchmarks & Performance Metrics

Recorded baseline: Ubuntu 24.04, GCC 13.3, two Xeon 2.1 GHz vCPUs, 7.8 GiB RAM;
seeded portfolios average approximately 28 cash flows. These are original measurements,
not a fresh stress-benchmark run.

| Measure | Result |
|---|---|
| Curve price/risk p50/p95/p99, 100k samples | 0.63/2.1/2.9 microseconds |
| 10k positions x 100 scenarios, 1/2 workers, 30 runs | 235/141 ms median |
| 10k x 1,000, 1/2 workers, 9 runs | 2.38/1.18 s median |
| Stress end-to-end, 2 workers | 1.39 s; 395 MiB peak |

Matching QuantLib cases agree within 1e-8 price tolerance. Dependencies are frozen
by base digest, archive snapshot, exact versions, and wheel hashes. Container timing
and baseline assumptions are in docs/BENCHMARKS.md.
The earlier pinned snapshot's clean-export build plus offline demo took 129.0 seconds
with an empty builder cache, including the base download, on an i5-1335U host with
12 Docker CPUs and 3.67 GiB RAM. The previous review's cached-dependency build and demo
took 23.5 seconds; no new cold-download guarantee is claimed.

## 7. Trade-Off Analysis & Scalability Limits

Dense results simplify per-position reports but use 32 bytes per position/scenario.
At 10x stress scale, the matrix approaches 3 GiB; projected compute is approximately
11 seconds on two workers. Aggregate during valuation, retain detailed rows on demand,
then add cores and vectorized exponentials. Parsing dominates smaller jobs;
valuation dominates stress jobs. Floating, callable, inflation-linked, and defaultable
instruments are outside scope.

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

I used AI-assisted tooling to review test results, verify offline execution, exercise
the dashboard, and document limitations rather than claim unsupported products or
unmeasured scalability.
