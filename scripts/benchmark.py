#!/usr/bin/env python3
"""Run the three benchmark workloads and record kernel, compute-only and end-to-end figures.

    python3 scripts/benchmark.py [--engine build/bondengine] [--out docs/benchmark_results.json]
                                 [--workloads demo standard stress]
"""
import argparse
import json
import os
import pathlib
import platform
import statistics
import subprocess
import sys
import tempfile
import time

WORKLOADS = {  # bonds, scenarios, compute repeats, end-to-end runs
    "demo": (1000, 10, 100, 11),
    "standard": (10000, 100, 30, 7),
    "stress": (10000, 1000, 9, 5),
}


def usable_cpus():
    """Respect CPU affinity when supported; Windows uses the available CPU count."""
    affinity = getattr(os, "sched_getaffinity", None)
    if affinity is not None:
        try:
            return max(1, len(affinity(0)))
        except OSError:
            pass
    return max(1, os.cpu_count() or 1)


def measured(cmd):
    """Wall seconds, peak RSS (or None), output bytes and engine phase timings.

    Linux/macOS wait4 reports child resource usage. Windows still measures wall
    time/output/phases, and explicitly reports unavailable peak RSS as JSON null.
    """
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
            "output_mib": median[2] / 2**20, "median_run_phases_ms": median[3]}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--engine", default="build/bondengine")
    parser.add_argument("--out", default="docs/benchmark_results.json")
    parser.add_argument("--workloads", nargs="+", default=list(WORKLOADS), choices=list(WORKLOADS))
    args = parser.parse_args()
    cpus = usable_cpus()
    threads = min(cpus, 256)  # The engine's documented worker limit.
    report = {"python": platform.python_version(), "platform": platform.platform(),
              "usable_cpus": cpus, "workers": threads, "workloads": {}}
    with tempfile.TemporaryDirectory() as scratch:
        for name in args.workloads:
            bonds, scenarios, repeats, runs = WORKLOADS[name]
            directory = str(pathlib.Path(scratch) / name)
            print(f"== {name}: {bonds} bonds x {scenarios} scenarios", flush=True)
            subprocess.run([args.engine, "generate", "--bonds", str(bonds), "--scenarios",
                            str(scenarios), "--out", directory], check=True)
            bench = subprocess.run([args.engine, "bench", "--dir", directory, "--workers", str(threads),
                                    "--repeat", str(repeats)], check=True, capture_output=True, text=True)
            result = {"bench": json.loads(bench.stdout)}
            runs_list = [end_to_end(args.engine, directory, "totals", 1, runs),
                         end_to_end(args.engine, directory, "totals", threads, runs)]
            if name != "stress":  # 10 million detail rows is a file-size test, not a pricing one
                runs_list.append(end_to_end(args.engine, directory, "full", threads, runs))
            result["end_to_end"] = runs_list
            report["workloads"][name] = result
            for r in runs_list:
                rss = f"{r['peak_rss_mib']:.0f} MiB" if r["peak_rss_mib"] is not None else "peak RSS unavailable"
                print(f"   end-to-end {r['detail']:6} workers={r['workers']}: "
                      f"{r['wall_seconds_median']:.3f} s median, {rss}, "
                      f"{r['output_mib']:.1f} MiB out", flush=True)
    pathlib.Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    pathlib.Path(args.out).write_text(json.dumps(report, indent=2) + "\n")
    print(f"written {args.out}")


if __name__ == "__main__":
    main()
