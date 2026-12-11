"""Dashboard adapter: validation, pass-through of engine results and exit codes.

Standard library only:
    BONDENGINE=build/bondengine python3 -m unittest discover -s tests/dashboard -p "test_*.py"
"""
import http.client
import json
import os
import pathlib
import socket
import subprocess
import sys
import time
import unittest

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
        cls.proc = subprocess.Popen([sys.executable, str(ROOT / "dashboard" / "server.py"), "--engine", ENGINE,
                                     "--port", str(cls.port)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        for _ in range(100):
            try:
                if cls.get("/api/health")[0] == 200:
                    return
            except OSError:
                time.sleep(0.05)
        raise RuntimeError(cls.proc.stderr.read())

    @classmethod
    def tearDownClass(cls):
        cls.proc.terminate()
        cls.proc.wait(timeout=5)
        cls.proc.stdout.close()
        cls.proc.stderr.close()

    @classmethod
    def request(cls, method, path, body=None, headers=None):
        conn = http.client.HTTPConnection("127.0.0.1", cls.port, timeout=30)
        data = body if isinstance(body, (bytes, type(None))) else json.dumps(body).encode()
        h = {"Content-Type": "application/json"} if data is not None else {}
        h.update(headers or {})
        conn.request(method, path, body=data, headers=h)
        r = conn.getresponse()
        raw = r.read()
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


if __name__ == "__main__":
    unittest.main()
