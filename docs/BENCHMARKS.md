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

## Cold build

| Path | Time |
|---|---|
| Fresh `git clone` → `scripts/evaluate.sh` (configure, compile, all samples), 3 runs | 12.9–14.2 s |
| `docker build --no-cache` against a **stand-in** Ubuntu 24.04 base, incl. package install | 32 s |

The historical stand-in timing above does not include a Docker Hub image pull.
The official Ubuntu base and pinned dependency build were subsequently verified;
the new measurement below is separate from the original financial benchmarks.

### Pinned build validation, 11 December 2026

Windows host: Intel Core i5-1335U (10 cores, 12 logical processors), Docker Desktop
4.86.0, Engine 29.7.2, Linux/amd64 containers, GCC 13.3, four parallel build jobs.
The Ubuntu manifest and signed package snapshot are frozen in `docker/README.md`.

| Path | Build | Build + offline sample demo | Result |
|---|---|---|---|
| `docker build --no-cache` with base image already present | 70.172 s | 71.074 s | All sample workflows passed; below 180 s |
| Clean Git export, fresh isolated builder, no base/layer/package caches | 127.342 s | 129.018 s | Includes base download and image import; all samples passed |
| Exact Compose evaluation command with cached layers | - | 4.395 s | All sample workflows passed |

This is one wall-clock run, not a latency distribution. Network and host load affect
startup; the first row excludes the initial base-image download and Docker setup.
The fresh-builder row includes the base-image pull but excludes installation/startup
of Docker and the builder itself. Docker had 12 CPUs and 3,941,216,256 bytes of
memory available. These are measured results on this host, not a universal network
or hardware guarantee. Raw records and test summaries are in
[container-validation.json](container-validation.json).

### Optimized cold-start validation, 12 December 2026

The prior final snapshot took 234.966 seconds in a later empty-cache readiness run.
Dependency scheduling and compilation were then optimized without changing pricing
algorithms or tolerances. The committed optimized source completed the exact Compose
evaluation in **134.616 seconds** from a clean Git export and a fresh isolated builder,
including base/package downloads, compilation, image import and all sample workflows.
Docker and builder startup were excluded. A preceding prototype measured 136.864 seconds.

The packaged financial core retains `-O2`; CLI/reporting uses `-O1`. Ninja uses six
compile workers; SHA-256-verified package archives download concurrently, largest
first. The machine still exposed 12 Docker CPUs and 3,941,216,256 bytes of memory.
These single observations are not a universal network/hardware guarantee and do not
replace the historical financial throughput baseline above. See
[STARTUP_REVIEW.md](STARTUP_REVIEW.md) and [startup-validation.json](startup-validation.json).
