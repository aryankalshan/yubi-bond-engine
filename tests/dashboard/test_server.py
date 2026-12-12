"""Dashboard adapter: validation, pass-through of engine results and exit codes.

Standard library only:
    BONDENGINE=build/bondengine python3 -m unittest discover -s tests/dashboard -p "test_*.py"
"""
import http.client
import importlib.util
import json
import os
import pathlib
import socket
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[2]
ENGINE = os.environ.get("BONDENGINE", str(ROOT / "build" / "bondengine"))


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class Adapter(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.port = free_port()
        # Windows pipes can fill after only a few KiB of access logs. Capture to
        # a seekable file so the server never waits for this test to drain logs.
        cls.log = tempfile.TemporaryFile(mode="w+t", encoding="utf-8")
        cls.proc = subprocess.Popen([sys.executable, str(ROOT / "dashboard" / "server.py"), "--engine", ENGINE,
                                     "--port", str(cls.port)], stdout=cls.log, stderr=cls.log, text=True)
        for _ in range(100):
            try:
                if cls.get("/api/health")[0] == 200:
                    return
            except OSError:
                if cls.proc.poll() is not None:
                    break
                time.sleep(0.05)
        if cls.proc.poll() is None:
            cls.proc.terminate()
        cls.proc.wait(timeout=5)
        cls.log.seek(0)
        details = cls.log.read()
        cls.log.close()
        raise RuntimeError(f"dashboard did not start: {details}")

    @classmethod
    def tearDownClass(cls):
        cls.proc.terminate()
        cls.proc.wait(timeout=5)
        cls.log.close()

    @classmethod
    def request(cls, method, path, body=None, headers=None):
        conn = http.client.HTTPConnection("127.0.0.1", cls.port, timeout=30)
        data = body if isinstance(body, (bytes, type(None))) else json.dumps(body).encode()
        h = {"Content-Type": "application/json"} if data is not None else {}
        h.update(headers or {})
        try:
            conn.request(method, path, body=data, headers=h)
            r = conn.getresponse()
            raw = r.read()
        finally:
            conn.close()
        try:
            return r.status, json.loads(raw)
        except json.JSONDecodeError:
            return r.status, raw

    @classmethod
    def get(cls, path, **kw):
        return cls.request("GET", path, **kw)

    def post(self, path, body):
        return self.request("POST", path, body)

    def engine(self, *args):
        p = subprocess.run([ENGINE, *args], capture_output=True, text=True, cwd=ROOT / "examples")
        return p.returncode, json.loads(p.stdout)

    # -----------------------------------------------------------------------------

    def test_meta_describes_sample_data(self):
        status, meta = self.get("/api/meta")
        self.assertEqual(status, 200)
        self.assertTrue(meta["sample_data"])
        self.assertEqual(meta["snapshot"]["as_of"], "2026-12-11")
        self.assertIn("FIX-2031", [b["id"] for b in meta["bonds"]])
        self.assertEqual(meta["quotes"]["FIX-2031"], {"bond_id": "FIX-2031", "type": "clean", "value": 101.25})

    def test_analyze_is_the_engine_result_unchanged(self):
        status, r = self.post("/api/analyze", {"bond_id": "FIX-2031", "settlement": "2026-12-14",
                                               "quote_type": "clean", "quote_value": 101.25})
        self.assertEqual((status, r["exit_code"]), (200, 0))
        code, direct = self.engine("analyze", "--bonds", "bonds.json", "--calendars", "calendars.json",
                                   "--bond-id", "FIX-2031", "--settlement", "2026-12-14",
                                   "--market", "market.json", "--clean", "101.25")
        self.assertEqual(r["result"], direct)
        self.assertAlmostEqual(r["result"]["results"][0]["yield_valuation"]["clean_price"], 101.25, places=9)

    def test_yield_quote_is_passed_as_decimal(self):
        _, r = self.post("/api/analyze", {"bond_id": "STEP-2032", "settlement": "2026-12-14",
                                          "quote_type": "yield", "quote_value": 0.0715})
        self.assertIn("--yield 0.0715", r["command"])
        self.assertEqual(r["result"]["results"][0]["yield_valuation"]["yield"], 0.0715)

    def test_partial_result_keeps_exit_code_2_and_data(self):
        _, r = self.post("/api/analyze", {"bond_id": "FIX-2031", "settlement": "2026-12-14",
                                          "quote_type": "clean", "quote_value": -5})
        self.assertEqual(r["exit_code"], 2)
        res = r["result"]["results"][0]
        self.assertEqual(res["status"], "PARTIAL")
        self.assertEqual(res["implied"]["yield_to_maturity"]["status"], "NON_POSITIVE_PRICE")
        self.assertIn("curve_valuation", res)
        self.assertTrue(r["diagnostics"])
        _, p = self.post("/api/portfolio", {"portfolio": "portfolio_mixed.json", "workers": 2})
        self.assertEqual(p["exit_code"], 2)
        self.assertEqual(p["result"]["failed_positions"], 3)
        self.assertEqual(len(p["diagnostics"]), 3)

    def test_engine_failure_returns_diagnostics(self):
        _, r = self.post("/api/demand", {"book": "book.json", "size": -5})
        self.assertEqual(r["exit_code"], 1)
        self.assertIsNone(r["result"])
        self.assertTrue(any("INVALID_SIZE" in d for d in r["diagnostics"]))

    def test_demand_size_400(self):
        _, r = self.post("/api/demand", {"book": "book.json", "size": 400})
        size = r["result"]["sizes"][0]
        self.assertEqual((size["filled"], size["unfilled"], size["status"]), (290, 110, "UNDERSUBSCRIBED"))
        self.assertIsNone(size["uniform_price_clearing_price"])

    def test_validation_rejects_before_running_the_engine(self):
        _, before = self.get("/api/health")
        cases = [
            ("/api/analyze", {"bond_id": "FIX-2031; rm -rf /", "settlement": "2026-12-14"}, "bond_id"),
            ("/api/analyze", {"bond_id": "NOPE", "settlement": "2026-12-14"}, "bond_id"),
            ("/api/analyze", {"bond_id": "FIX-2031", "settlement": "2026-02-30"}, "settlement"),
            ("/api/analyze", {"bond_id": "FIX-2031", "settlement": "2026-12-14", "quote_type": "clean", "quote_value": "101"}, "quote_value"),
            ("/api/analyze", {"bond_id": "FIX-2031", "settlement": "2026-12-14", "quote_type": "clean"}, "quote_value"),
            ("/api/analyze", {"bond_id": "FIX-2031", "settlement": "2026-12-14", "extra": 1}, "extra"),
            ("/api/analyze", {"bond_id": "FIX-2031", "settlement": "2026-12-14", "market": "../../etc/passwd"}, "file"),
            ("/api/portfolio", {"portfolio": "portfolio.json", "workers": 0}, "workers"),
            ("/api/portfolio", {"portfolio": "/etc/passwd"}, "file"),
            ("/api/demand", {"book": "book.json", "size": True}, "size"),
        ]
        for path, body, field in cases:
            status, r = self.post(path, body)
            self.assertEqual(status, 400, body)
            self.assertEqual(r["error"]["field"], field, body)
        _, after = self.get("/api/health")
        self.assertEqual(before["engine_runs"], after["engine_runs"])

    def test_http_hardening(self):
        self.assertEqual(self.get("/api/meta", headers={"Host": "attacker.example"})[0], 403)
        self.assertEqual(self.request("POST", "/api/analyze", b"{}", {"Content-Type": "text/plain"})[0], 415)
        self.assertEqual(self.request("POST", "/api/analyze", b"x" * 20000)[0], 400)
        self.assertEqual(self.request("POST", "/api/analyze", b"[1]")[0], 400)
        self.assertEqual(self.get("/../server.py")[0], 404)
        self.assertEqual(self.get("/%2e%2e/server.py")[0], 404)
        status, page = self.get("/")
        self.assertEqual(status, 200)
        self.assertIn(b"Bond Pricing", page)

    def test_json_media_type_uses_exact_case_insensitive_match(self):
        _, before = self.get("/api/health")
        for content_type in ("application/json-extra", "application/jsonp", "text/json"):
            status, _ = self.request("POST", "/api/demand", {"size": 150},
                                     {"Content-Type": content_type})
            self.assertEqual(status, 415, content_type)
        _, after = self.get("/api/health")
        self.assertEqual(before["engine_runs"], after["engine_runs"])
        status, result = self.request("POST", "/api/demand", {"book": "book.json", "size": 150},
                                      {"Content-Type": "Application/JSON; charset=utf-8"})
        self.assertEqual((status, result.get("exit_code")), (200, 0))

    def test_malformed_json_requests_are_rejected_and_server_recovers(self):
        bodies = [b'\xff', b'{"size":-5,"size":150}',
                  b'{"x":{"same":1,"same":2}}',
                  b'{"size":' + b'9' * 5000 + b'}',
                  b'{"x":' + b'[' * 6000 + b'0' + b']' * 6000 + b'}']
        for body in bodies:
            with self.subTest(body_prefix=body[:60]):
                status, result = self.request("POST", "/api/demand", body)
                self.assertEqual(status, 400)
                self.assertIn("error", result)
                self.assertEqual(self.get("/api/health")[0], 200)
        status, result = self.post("/api/demand", {"book": "book.json", "size": 150})
        self.assertEqual((status, result["exit_code"]), (200, 0))

    def test_filename_types_are_checked_before_engine_execution(self):
        _, before = self.get("/api/health")
        for value in ([], {}, None, 123, True):
            for route, body in [
                ("/api/analyze", {"bond_id": "FIX-2031", "settlement": "2026-12-14", "market": value}),
                ("/api/portfolio", {"portfolio": value}),
                ("/api/demand", {"book": value}),
            ]:
                with self.subTest(route=route, value=value):
                    status, result = self.post(route, body)
                    self.assertEqual(status, 400)
                    self.assertEqual(result["error"]["field"], "file")
        _, after = self.get("/api/health")
        self.assertEqual(before["engine_runs"], after["engine_runs"])

    def test_unrepresentable_integers_and_nonfinite_numbers_are_rejected(self):
        for value in (10 ** 400, -(10 ** 400), float("nan"), float("inf"), -float("inf")):
            for route, body in [
                ("/api/analyze", {"bond_id": "FIX-2031", "settlement": "2026-12-14",
                                  "quote_type": "clean", "quote_value": value}),
                ("/api/demand", {"size": value}),
            ]:
                with self.subTest(route=route, value_type=type(value).__name__):
                    status, result = self.post(route, body)
                    self.assertEqual(status, 400)
                    self.assertIn("error", result)
                    self.assertEqual(self.get("/api/health")[0], 200)


class EngineFailures(unittest.TestCase):
    def test_engine_json_uses_utf8_independent_of_windows_code_page(self):
        spec = importlib.util.spec_from_file_location("bondengine_utf8_adapter", ROOT / "dashboard" / "server.py")
        adapter = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(adapter)
        engine = adapter.Engine(ENGINE, ROOT / "examples")
        book = json.loads((ROOT / "examples" / "book.json").read_text(encoding="utf-8"))
        book["book_id"] = "债券-é-😀"
        with tempfile.TemporaryDirectory() as directory:
            path = pathlib.Path(directory) / "book.json"
            path.write_text(json.dumps(book, ensure_ascii=False), encoding="utf-8")
            result = engine.run(["demand", "--book", str(path), "--sizes", "150"])
        self.assertEqual(result["exit_code"], 0, result["diagnostics"])
        self.assertEqual(result["result"]["book_id"], book["book_id"])
        # The adapter must see BOM-prefixed metadata as well as the C++ engine.
        with tempfile.TemporaryDirectory() as directory:
            data = pathlib.Path(directory)
            for source in (ROOT / "examples").glob("*.json"):
                (data / source.name).write_bytes(b"\xef\xbb\xbf" + source.read_bytes())
            app = adapter.App(adapter.Engine(ENGINE, data))
            meta = app.meta()
            self.assertIn("FIX-2031", [b["id"] for b in meta["bonds"]])
            self.assertEqual(meta["snapshot"]["as_of"], "2026-12-11")
            self.assertEqual(meta["quotes"]["FIX-2031"]["value"], 101.25)
            result = app.analyze({"bond_id": "FIX-2031", "settlement": "2026-12-14",
                                  "quote_type": "clean", "quote_value": 101.25})
            self.assertEqual(result["exit_code"], 0, result["diagnostics"])
            self.assertAlmostEqual(result["result"]["results"][0]["yield_valuation"]["clean_price"], 101.25)
            (data / "market.json").write_text("{}", encoding="utf-16")
            self.assertIsNone(app.read_json("market.json"))

    def test_unavailable_or_timed_out_engine_returns_diagnostics(self):
        spec = importlib.util.spec_from_file_location("bondengine_adapter", ROOT / "dashboard" / "server.py")
        adapter = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(adapter)
        engine = adapter.Engine(ENGINE, ROOT / "examples")
        for error, expected in [(OSError("executable unavailable"), "cannot run engine"),
                                (subprocess.TimeoutExpired([ENGINE], 1), "timed out")]:
            with self.subTest(error=type(error).__name__):
                with mock.patch.object(adapter.subprocess, "run", side_effect=error):
                    result = engine.run(["version"])
                self.assertIsNone(result["exit_code"])
                self.assertIsNone(result["result"])
                self.assertTrue(any(expected in d for d in result["diagnostics"]))
                self.assertGreaterEqual(result["elapsed_ms"], 0)


if __name__ == "__main__":
    unittest.main()
