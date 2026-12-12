# Benchmarks

Measured 11 December 2026 at revision `de1b48c`. Raw numbers: [`benchmark_results.json`](benchmark_results.json).
Reproduce with `python3 scripts/benchmark.py`.

## Machine and build

2 vCPU Intel Xeon @ 2.10 GHz (KVM virtual machine), 7.8 GiB RAM, Ubuntu 24.04, GCC 13.3,
`-O2 -ffp-contract=off`, no `-march=native`. Shared cloud hardware: expect run-to-run noise
of tens of percent, visible in the p95/p99 columns.

## Workloads

Synthetic, seeded (`bondengine generate`): 50% fixed, 15% zero, 15% step, 20% amortizing;
six day counts; annual, semiannual and quarterly coupons; 2–30 year original tenor.
One curve, one currency. Every third scenario each: parallel, tenor twist, spread shock.

| Name | Positions × scenarios | Valuations | Eligible cash flows, average / max |
|---|---|---|---|
| demo | 1,000 × 10 | 10 thousand | 28.8 / 119 |
| standard | 10,000 × 100 | 1 million | 28.1 / 124 |
| stress | 10,000 × 1,000 | 10 million | 28.1 / 124 |

## Single-bond latency (nanoseconds, standard workload)

| Kernel | p50 | p95 | p99 | Samples |
|---|---|---|---|---|
| price and risk from curve (entitlement already built) | 633 | 2,116 | 2,870 | 100,000 |
| entitlement + price | 1,001 | 6,261 | 10,098 | 10,000 |
| implied yield solve | 543 | 5,205 | 7,210 | 10,000 |

Each sample is one call timed with `steady_clock`, so it includes timer overhead.

## Portfolio, compute only (inputs already loaded)

| Workload | Workers | p50 ms | p95 ms | p99 ms | Samples | Bond-scenarios/s at p50 |
|---|---|---|---|---|---|---|
| demo | 1 | 5.3 | 7.0 | 8.1 | 100 | 1.9 M |
| demo | 2 | 3.6 | 4.6 | 7.2 | 100 | 2.7 M |
| standard | 1 | 234.7 | 272.5 | 274.2 | 30 | 4.3 M |
| standard | 2 | 140.7 | 198.6 | 223.5 | 30 | 7.1 M |
| stress | 1 | 2,381 | 2,562 | 2,562 | 9 | 4.2 M |
| stress | 2 | 1,177 | 1,671 | 1,671 | 9 | 8.5 M |

With 9 or 30 samples, p99 is simply the slowest run. Results were bit-identical for 1 and
2 workers.

**Reference mode** (shock the curve, call the general pricer for every pair, one thread)
computes the same dirty prices: maximum difference 0 on all three workloads. It took
8 ms, 769 ms and 9,297 ms.

## End to end (process start → JSON written)

| Workload | Detail | Workers | Median s (min–max) | Runs | Peak RSS | Output |
|---|---|---|---|---|---|---|
| demo | totals | 1 | 0.033 (0.028–0.039) | 11 | 16 MiB | < 0.1 MiB |
| demo | full | 2 | 0.045 (0.043–0.049) | 11 | 16 MiB | 2.2 MiB |
| standard | totals | 1 | 0.466 (0.448–0.506) | 7 | 103 MiB | < 0.1 MiB |
| standard | totals | 2 | 0.363 (0.345–0.391) | 7 | 121 MiB | < 0.1 MiB |
| standard | full | 2 | 1.320 (1.171–1.381) | 7 | 121 MiB | 115 MiB |
| stress | totals | 1 | 2.213 (2.136–2.270) | 5 | 377 MiB | 0.2 MiB |
| stress | totals | 2 | 1.388 (1.341–1.482) | 5 | 395 MiB | 0.2 MiB |

Stress was not run with full detail (10 million rows would mostly measure the disk).

## Where the time goes (median run, 2 workers, ms)

| Workload | Load + schedules | Setup | Valuation | Aggregation | Output | Leads |
|---|---|---|---|---|---|---|
| demo, totals | 20 | 4 | 3 | <1 | <1 | input |
| standard, totals | 201 | 43 | 88 | 12 | 4 | input |
| standard, full | 223 | 49 | 103 | 21 | 894 | output |
| stress, totals | 235 | 168 | 835 | 84 | 41 | valuation |

## 10× projection (not measured)

100,000 × 1,000 = 100 million valuations. Scaling the measured rates linearly gives about
11 s of compute on 2 workers and 2 s of input loading. The dense result matrix (32 bytes
per position × scenario) becomes about 3 GiB, so **memory is the next bottleneck**: peak
use would approach 4 GiB. The remedy is to aggregate per scenario while valuing and keep
per-position rows only when asked, followed by more cores and a vectorised `exp`.

## Cold build and sample evaluation

The optimized implementation completed the exact README command from a clean Git
export and a fresh empty BuildKit builder in **134.616 seconds**. This includes the
Ubuntu base and package downloads, compilation, image import and every offline sample
workflow. Docker Desktop and builder startup were excluded.

```sh
docker compose --profile evaluation run --build --rm evaluation
```

Host: Intel Core i5-1335U, 12 Docker CPUs, 3,941,216,256 bytes of Docker memory,
Linux/amd64, Ubuntu 24.04, GCC 13.3, CMake 3.28.3, Ninja 1.11.1.
The financial core retains `-O2`; CLI/reporting uses `-O1`. Ninja compiles with six
workers. Package archives download concurrently with verified SHA-256 hashes,
largest first, from the fixed signed Ubuntu snapshot. See
[the dependency pins](../docker/README.md).

The production executable matched the one that passed all 101 Linux tests. All 17
browser checks and sanitizer checks with 1,000 mutations also passed. The compact
record is [startup-validation.json](startup-validation.json).

This is an observed wall-clock timing, not a universal network/hardware guarantee.
The financial performance figures above are historical baseline measurements and
were not remeasured as part of the build-time optimization.
