#!/usr/bin/env python3
"""Seeded compute/end-to-end benchmarks with raw samples and median bootstrap CIs."""
import argparse
import json
import math
import os
import pathlib
import platform
import random
import statistics
import subprocess
import sys
import tempfile
import time

WORKLOADS = {
    "demo": (1000, 10, 100, 11),
    "standard": (10000, 100, 30, 7),
    "stress": (10000, 1000, 20, 5),
}
BOOTSTRAP_SEED = 20261212


def usable_cpus():
    """Respect CPU affinity when supported; Windows uses the available CPU count."""
    affinity = getattr(os, "sched_getaffinity", None)
    if affinity is not None:
        try:
            return max(1, len(affinity(0)))
        except OSError:
            pass
    return max(1, os.cpu_count() or 1)


def median_interval(samples, resamples=2000, seed=BOOTSTRAP_SEED):
    """Percentile bootstrap CI of the median; does not assume Gaussian timings."""
    if not samples or not all(math.isfinite(v) and v > 0 for v in samples):
        raise ValueError("timing samples must be finite and positive")
    if resamples < 2:
        raise ValueError("at least two bootstrap resamples are required")
    rng = random.Random(seed)
    size = len(samples)
    medians = sorted(statistics.median([samples[rng.randrange(size)] for _ in range(size)])
                     for _ in range(resamples))

    def quantile(q):
        index = (len(medians) - 1) * q
        lower = math.floor(index)
        upper = math.ceil(index)
        return medians[lower] + (medians[upper] - medians[lower]) * (index - lower)

    return {"median": statistics.median(samples), "ci95": [quantile(0.025), quantile(0.975)],
            "method": "percentile bootstrap of the median", "resamples": resamples, "seed": seed}


def measured(cmd):
    """Wall seconds, peak RSS (or None), bytes and engine phase timings."""
    with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err:
        start = time.perf_counter()
        process = subprocess.Popen(cmd, stdout=out, stderr=err)
        peak_rss = None
        wait4 = getattr(os, "wait4", None)
        if wait4 is not None:
            _, status, usage = wait4(process.pid, 0)
            process.returncode = os.waitstatus_to_exitcode(status)
            peak_rss = usage.ru_maxrss / (2**20 if sys.platform == "darwin" else 1024.0)
        else:
            process.wait()
        wall = time.perf_counter() - start
        err.seek(0)
        text = err.read().decode()
        if process.returncode != 0:
            sys.exit(f"failed: {' '.join(cmd)}\n{text}")
        phases = {}
        for line in text.splitlines():
            if line.startswith("timings_ms"):
                phases = {k: float(v) for k, v in (p.split("=") for p in line.split()[1:])}
        return wall, peak_rss, os.fstat(out.fileno()).st_size, phases


def end_to_end(engine, directory, detail, workers, runs):
    files = {k: f"{directory}/{k}.json" for k in ("portfolio", "bonds", "calendars", "market", "scenarios")}
    cmd = [engine, "portfolio", "--workers", str(workers), "--detail", detail, "--timings", "on"]
    cmd += [x for k, v in files.items() for x in (f"--{k}", v)]
    samples = [measured(cmd) for _ in range(runs)]
    walls = sorted(s[0] for s in samples)
    median = sorted(samples, key=lambda s: s[0])[len(samples) // 2]
    peaks = [s[1] for s in samples if s[1] is not None]
    return {"detail": detail, "workers": workers, "runs": runs,
            "wall_seconds_median": statistics.median(walls), "wall_seconds_min": walls[0],
            "wall_seconds_max": walls[-1], "peak_rss_mib": max(peaks) if peaks else None,
            "output_mib": median[2] / 2**20, "median_run_phases_ms": median[3],
            "samples_seconds": [s[0] for s in samples], "wall_seconds_median_interval": median_interval(walls)}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--engine", default="build/bondengine")
    parser.add_argument("--out", default="docs/benchmark_results.json")
    parser.add_argument("--workloads", nargs="+", default=list(WORKLOADS), choices=list(WORKLOADS))
    parser.add_argument("--workers-sweep", nargs="+", type=int, help="worker counts, for example 1 2 4 8")
    parser.add_argument("--environment-file", help="JSON with host RAM/CPU/power/battery conditions")
    args = parser.parse_args()
    cpus = usable_cpus()
    workers = list(dict.fromkeys(args.workers_sweep or [min(cpus, 256)]))
    if any(w < 1 or w > 256 for w in workers):
        parser.error("worker counts must be in [1, 256]")
    report = {"python": platform.python_version(), "platform": platform.platform(),
              "usable_cpus": cpus, "workers": workers[-1], "workers_sweep": workers,
              "bootstrap": {"method": "percentile", "confidence": 0.95, "resamples": 2000, "seed": BOOTSTRAP_SEED},
              "workloads": {}}
    if args.environment_file:
        report["recorded_host_conditions"] = json.loads(pathlib.Path(args.environment_file).read_text())
    with tempfile.TemporaryDirectory() as scratch:
        for name in args.workloads:
            bonds, scenarios, repeats, runs = WORKLOADS[name]
            directory = str(pathlib.Path(scratch) / name)
            print(f"== {name}: {bonds} bonds x {scenarios} scenarios", flush=True)
            subprocess.run([args.engine, "generate", "--bonds", str(bonds), "--scenarios",
                            str(scenarios), "--out", directory], check=True)
            sweep = []
            for count in workers:
                bench = subprocess.run([args.engine, "bench", "--dir", directory, "--workers", str(count),
                                        "--repeat", str(repeats)], check=True, capture_output=True, text=True)
                raw = json.loads(bench.stdout)
                for key in ("single_worker", "multi_worker"):
                    block = raw[key]["compute_only"]
                    block["median_interval_ms"] = median_interval(block["samples_ms"])
                measured_compute = raw["multi_worker"]["compute_only"]["median_interval_ms"]["median"]
                sweep.append({"workers": count, "bench": raw,
                              "bond_scenarios_per_second_at_median": bonds * scenarios / (measured_compute / 1000)})
                print(f"   compute workers={count}: {measured_compute:.3f} ms median", flush=True)
            totals_workers = workers if args.workers_sweep else list(dict.fromkeys([1, workers[-1]]))
            runs_list = [end_to_end(args.engine, directory, "totals", count, runs) for count in totals_workers]
            if name != "stress":
                runs_list.append(end_to_end(args.engine, directory, "full", workers[-1], runs))
            for row in runs_list:
                row["bond_scenarios_per_second_at_median"] = bonds * scenarios / row["wall_seconds_median"]
            report["workloads"][name] = {"bench": sweep[-1]["bench"], "worker_sweep": sweep, "end_to_end": runs_list}
            for row in runs_list:
                print(f"   end-to-end {row['detail']} workers={row['workers']}: {row['wall_seconds_median']:.3f} s median", flush=True)
    target = pathlib.Path(args.out)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"written {target}")


if __name__ == "__main__":
    main()
