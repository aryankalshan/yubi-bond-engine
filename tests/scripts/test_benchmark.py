"""Platform behavior of the benchmark runner; no financial timing assertions."""
import importlib.util
import pathlib
import sys
import types
import unittest
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("benchmark", ROOT / "scripts" / "benchmark.py")
benchmark = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(benchmark)


class Benchmark(unittest.TestCase):
    def test_cpu_selection_with_and_without_affinity(self):
        with mock.patch.object(benchmark.os, "sched_getaffinity", return_value={2, 4}, create=True):
            self.assertEqual(benchmark.usable_cpus(), 2)
        for count, expected in ((8, 8), (None, 1), (0, 1)):
            with mock.patch.object(benchmark.os, "sched_getaffinity", None, create=True), \
                 mock.patch.object(benchmark.os, "cpu_count", return_value=count):
                self.assertEqual(benchmark.usable_cpus(), expected)
        with mock.patch.object(benchmark.os, "sched_getaffinity", side_effect=OSError(), create=True), \
             mock.patch.object(benchmark.os, "cpu_count", return_value=3):
            self.assertEqual(benchmark.usable_cpus(), 3)

    def test_fallback_reaps_process_and_preserves_output_and_diagnostics(self):
        code = "import sys; print('ok'); print('timings_ms load=1.5 total=2', file=sys.stderr)"
        with mock.patch.object(benchmark.os, "wait4", None, create=True):
            wall, rss, size, phases = benchmark.measured([sys.executable, "-c", code])
            self.assertGreater(wall, 0)
            self.assertIsNone(rss)
            self.assertGreater(size, 0)
            self.assertEqual(phases, {"load": 1.5, "total": 2})
            with self.assertRaisesRegex(SystemExit, "deliberate failure"):
                benchmark.measured([sys.executable, "-c",
                                    "import sys; print('deliberate failure',file=sys.stderr); sys.exit(2)"])

    def test_wait4_memory_units_on_linux_and_macos(self):
        for platform, raw in (("linux", 2048), ("darwin", 2 * 2**20)):
            process = mock.Mock(pid=123, returncode=None)
            with mock.patch.object(benchmark.subprocess, "Popen", return_value=process), \
                 mock.patch.object(benchmark.os, "wait4", return_value=(123, 0, types.SimpleNamespace(ru_maxrss=raw)), create=True), \
                 mock.patch.object(benchmark.os, "waitstatus_to_exitcode", return_value=0, create=True), \
                 mock.patch.object(benchmark.sys, "platform", platform):
                self.assertEqual(benchmark.measured(["engine"])[1], 2)
                self.assertEqual(process.returncode, 0)

    def test_end_to_end_marks_unavailable_rss_as_null(self):
        samples = [(0.2, None, 64, {}), (0.1, None, 32, {})]
        with mock.patch.object(benchmark, "measured", side_effect=samples):
            result = benchmark.end_to_end("engine", "data", "totals", 1, 2)
        self.assertIsNone(result["peak_rss_mib"])
        self.assertAlmostEqual(result["wall_seconds_median"], 0.15)
        self.assertEqual(result["output_mib"], 64 / 2**20)
        self.assertEqual(result["samples_seconds"], [0.2, 0.1])
        self.assertEqual(result["wall_seconds_median_interval"]["ci95"], [0.1, 0.2])
        self.assertEqual(benchmark.median_interval([3, 3, 3])["ci95"], [3, 3])
        varied = benchmark.median_interval([1, 2, 4, 8, 16])
        self.assertEqual(varied, benchmark.median_interval([1, 2, 4, 8, 16]))
        self.assertLessEqual(varied["ci95"][0], varied["median"])
        self.assertGreaterEqual(varied["ci95"][1], varied["median"])
        for values in ([], [float("nan")], [float("inf")], [0]):
            with self.assertRaises(ValueError):
                benchmark.median_interval(values)
        self.assertGreaterEqual(benchmark.WORKLOADS["stress"][2], 20)


if __name__ == "__main__":
    unittest.main()
