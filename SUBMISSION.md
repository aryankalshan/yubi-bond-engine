# Yubi Campus Challenge — Submission

- **Candidate:** `ARYAN`
- **College roll number:** `2023MT10693`
- **Problem:** Problem 1 – High-Precision Bond Pricing Engine
- **Repository:** https://github.com/aryankalshan/yubi-bond-engine (private; reviewer access must be granted separately)
- **Verified engine revision:** `57aaf52878c42ab084c2c0383425167092a7849a` (the final checkout SHA is sent to the coordinator)

## Problem Definition

A fixed-income analyst needs to price a bond from its terms and a market snapshot, see which cash flows a buyer actually receives, understand rate sensitivity, shock a portfolio, and see what buyers bid at each price.

## Solution Approach, Use Case and Trade-offs

A C++20 CLI: terms + calendar → dated schedule → entitlement at settlement → price, yield, Z-spread and risk; scenarios reuse the same cash flows; bids drive a separate demand report.

- One accrual rule (rate × principal × day-count fraction) over per-market special cases.
- Street-convention yield time: exact par on coupon dates, but it differs from QuantLib for 30/360 February month-ends.
- Strict inputs (unknown keys, ambiguous day counts and implicit stubs rejected) over leniency.
- No third-party C++ libraries; QuantLib is used only to check results.

Not supported: floating, callable, inflation-linked or defaultable bonds, bootstrapping, key-rate risk, continuous demand models.

## User Interface Design

`bondengine analyze | schedule | portfolio | demand | demo`. JSON for machines, text tables for people on `analyze` and `demand`. Results on stdout, diagnostics on stderr; exit 0 complete, 2 partial, 1 failed. Optional dashboard (`./scripts/dashboard.sh`, localhost:8050): a localhost adapter passes validated arguments to the same executable for pricing, scenario and auction views, each with charts, matching tables and JSON download.

## System Architecture & Technical Approach

Component diagrams, request flow, and container packaging are documented in
[ARCHITECTURE.md](ARCHITECTURE.md). The full browser application builds and starts with
`docker compose up --build`; open http://localhost:8050/. The CLI evaluation command
and image build details are in [README.md](README.md).

`core` (no I/O) holds dates, schedules, curves, valuation, demand and portfolio; `io` validates JSON; `cli` composes them. Curves interpolate discount factors log-linearly. Inversion uses bracketed Newton on log-price, which avoids overflow on long bonds. The portfolio engine precomputes each cash flow's pillar index and weight once; a scenario only shifts curve nodes.

## Invariants, Concurrency & Edge Conditions

Dirty = clean + accrued; price = par when yield = coupon on a coupon date (30/360, ICMA); price falls and is convex in yield; zero shock equals base exactly; fills never exceed demand or request. Workers write only their own slots and totals are summed serially, so output is byte-identical across worker counts. Handled: stubs, leap February, opposite coupon/redemption rolls, pending payments, ex-coupon negative accrual, negative rates, closed bonds, tied cutoffs, undersubscription, partial books, failed positions.

Checks: 43 C++ tests, 16 CLI tests (including input fuzzing), 12 QuantLib comparison tests,
and 8 dashboard API tests passed on the native Windows build and inside the Linux Docker
verification target. Desktop/mobile browser checks passed against the dashboard container.
Curve and yield prices agree within 1e-11 per 100 in the matching QuantLib cases.

## Empirical Benchmarks & Performance Metrics

2 vCPU Xeon 2.1 GHz VM, GCC 13.3, synthetic seeded portfolios (about 28 cash flows per bond; details in `docs/BENCHMARKS.md`).

| Measure | Result |
|---|---|
| Single bond price + risk, p50 / p95 / p99 | 0.63 / 2.1 / 2.9 µs (100k samples) |
| 10k × 100 compute p50, 1 / 2 workers | 235 / 141 ms (p99 274 / 224, 30 runs) |
| 10k × 1,000 compute p50, 1 / 2 workers | 2.38 / 1.18 s (9 runs), 8.5 M valuations/s |
| 10k × 1,000 end to end, 2 workers | 1.39 s, 395 MiB peak |
| Fresh clone → build + samples | 13–14 s |

The CLI and dashboard images were built from the official Ubuntu 24.04 base and tested
on Docker Desktop Linux/amd64 on 11 December 2026. The CLI demo passed with networking
disabled. Images build locally using the repository's Dockerfile and Compose configuration;
no prebuilt image has been published to a container registry.

## Trade-Off Analysis & Scalability Limits

At 10k × 100 input parsing leads (full-detail output when requested); at 10k × 1,000 valuation leads. **Projected, not measured:** at 10× the stress size, compute is about 11 s but the in-memory result matrix needs about 3 GiB. Next step: aggregate while valuing, then more cores and vectorised `exp`. Dense storage was chosen for simple, reproducible per-position output.

## AI Assistance Audit Log

**Tools:** Claude (Sonnet 5.5, agentic session) wrote the code, tests, sample data and documents from the project plan and implementation prompt. The plan records an earlier Gemini discussion. Further AI assistance was used for local verification, container packaging, documentation, and repository publication. QuantLib 1.44 is the non-AI oracle.

**Real AI-generated flaws:**

1. *Workload generator issued bonds after settlement.* Diagnosis: bond age could be zero months while the issue day was random. Evidence: demo step 14 failed with `SETTLEMENT_BEFORE_ISSUE [B172]`. Fix: minimum age one month; the step passes.
2. *Dockerfile `# syntax=` line* forced an extra Docker Hub download. Evidence: build failed resolving `docker/dockerfile:1`. Fix: line removed; the build completed.
3. *Benchmark reference mode used the first curve for every bond.* Evidence: on the two-currency sample it disagreed by 8.57 per 100. Fix: per-position curve, plus a test.
4. *Dashboard skip link changed the view*: its `#main` hash was routed as Bond Pricing. Evidence: browser check. Fix: non-route hashes ignored.

**Candidate review:**

I used AI-assisted tooling to build and validate the application on Windows and in
Linux containers. All 79 automated tests passed: 43 C++ unit tests, 16 CLI tests,
12 independent QuantLib comparison tests, and 8 dashboard API tests. These checks
covered financial conventions, price and yield round trips, scenario consistency,
invalid inputs, partial failures, deterministic output across worker counts, and
400 seeded input mutations.

I checked the complete sample workflow and the dashboard's Bond Pricing, Portfolio
Scenarios, and Auction Demand views through automated Chrome tests. The browser
checks covered repricing, keyboard navigation, JSON downloads, error diagnostics,
and layouts at desktop and mobile widths. I also verified that the CLI demo runs
inside its Docker container with external networking disabled.

For reproducible startup, I added a dashboard Docker target and Compose configuration
so the full browser application builds and starts with `docker compose up --build`.
I checked the container health check and ran the browser walkthrough against the
actual container. I documented the component architecture, request flow, build
targets, and run commands, and corrected outdated documentation about dashboard
availability and container verification.

I kept the implementation's limits explicit: the bundled calendars and market data
are illustrative, some financial conventions intentionally differ from QuantLib,
and deterministic output is claimed within one build and platform. The performance
figures above are the recorded benchmark results; this verification pass did not
repeat the full stress benchmark. The images were built and tested locally, and
the repository contains everything needed to rebuild them; no prebuilt registry
image is claimed.
