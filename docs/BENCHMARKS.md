# Benchmarks

Measured 13 December 2026. All values below trace to [benchmark_results.json](benchmark_results.json).

## Machine, build and method

Intel Core i5-1335U (10 physical cores, 12 logical processors), Docker Linux/amd64 on Windows 11;
12 Docker CPUs and 3.67 GiB effective VM RAM. The host has about 8 GB installed RAM.
Ubuntu 24.04, GCC 13.3.0; financial core `-O2`, CLI/reporting `-O1`, `-ffp-contract=off`, no fast-math.
Windows power scheme: Balanced; AC was online and the battery charging at the recorded observation.
Exact power, battery and free-memory readings are in `recorded_host_conditions` in the JSON.

Seeded workloads use 10,000 positions, approximately 28 eligible cash flows per position,
and 100 or 1,000 scenarios. Each worker count is measured sequentially. Compute samples include
setup, valuation, allocation and deterministic aggregation; inputs are already loaded.
Standard uses 30 repeats, stress 20. Raw `samples_ms` arrays are retained.
Intervals are 95% percentile bootstrap intervals for the median: 2,000 resamples, seed 20261212.
For exact resampling reproduction, compute uses recorded sample order; end-to-end uses ascending order.
They describe this sample window; they do not cover hardware changes, thermal drift or future load.

## Compute and worker scaling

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

## End to end: process start through JSON written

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

## Single-bond latency

Standard workload, last worker-sweep run. One timed call per sample; timer overhead is included.

| Kernel | p50 ns | p95 ns | p99 ns | Samples |
|---|---:|---:|---:|---:|
| price_and_risk_kernel | 574 | 1801 | 2292 | 100000 |
| settle_then_price | 1016 | 6346 | 10057 | 10000 |
| implied_yield_solve | 535 | 5194 | 7236 | 10000 |

## 10× projection: not measured

100,000 positions × 1,000 scenarios: linear projection from the measured two-worker stress median is **15.16 seconds of compute**. This is a projection, not a measured result.
One dense result matrix requires 3,200,000,000 bytes (about 2.98 GiB), before schedules, inputs and scratch storage.
The benchmark retains single/multiple-worker results for comparison, so its memory exceeds one matrix.
The host did not have the required 12 GiB free. Parsing, output and memory contention can break linear scaling.

## Reproduce

```sh
python3 scripts/benchmark.py --workers-sweep 1 2 4 8 --workloads standard stress
```

Use `--environment-file` to include host CPU/RAM/power observations. Linux/macOS child RSS is measured;
Windows reports RSS as null when unavailable. No third-party statistics package is required.

## Cold build and sample evaluation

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
controlled power comparison. The rejected baseline and every final timing are retained
in [startup-validation.json](startup-validation.json). The largest unnecessary
evaluation dependencies, CMake and Ninja, were removed from that build stage;
verification retains their exact pins. Financial O2, CLI O1 and strict FP remain.

A separate `--no-cache --progress=plain` run records index resolution, archive
download, installation, compilation/link and image export intervals. Stage durations
can overlap and do not sum directly to wall time. Downloads/emulation/host load can
still change startup time; these observations are not universal guarantees.
