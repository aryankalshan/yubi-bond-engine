#!/usr/bin/env python3
"""Local dashboard for bondengine: a static front end plus a thin adapter to the CLI.

    python3 dashboard/server.py                         # http://127.0.0.1:8050
    python3 dashboard/server.py --engine build/bondengine --data examples --port 8050
    py dashboard\\server.py --engine build\\Release\\bondengine.exe     (Windows)

The C++ engine computes every number shown. This adapter only validates the request,
maps it to command-line arguments (never a shell), runs the executable and returns its
JSON result, exit code and stderr diagnostics unchanged. Standard library only.
"""
import argparse
import datetime as dt
import json
import math
import os
import pathlib
import re
import subprocess
import sys
import threading
import time
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT = pathlib.Path(__file__).resolve().parent.parent
STATIC = pathlib.Path(__file__).resolve().parent / "static"
ENGINE_TIMEOUT_S = 120
MAX_BODY = 16 * 1024
ID = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._\-]{0,63}$")
DATE = re.compile(r"^\d{4}-\d{2}-\d{2}$")

# Files the dashboard may read, by role. Only these names inside --data are ever passed on.
BOND_FILES = {"bonds.json": "Sample bonds", "bonds_edge.json": "Schedule edge cases",
              "bonds_invalid.json": "Invalid examples"}
PORTFOLIOS = {"portfolio.json": "Sample portfolio", "portfolio_mixed.json": "Mixed-validity portfolio"}
BOOKS = {"book.json": "Complete book", "book_partial.json": "Partial book (top of book only)"}
MARKETS = {"market.json": "Spot-rate curves", "market_discount_factors.json": "Same curves as discount factors",
           "market_negative_rates.json": "Negative-rate curve"}
CONTENT_TYPES = {".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8",
                 ".js": "text/javascript; charset=utf-8", ".woff2": "font/woff2",
                 ".svg": "image/svg+xml", ".txt": "text/plain; charset=utf-8"}


class BadRequest(Exception):
    def __init__(self, field, message):
        super().__init__(message)
        self.field = field


def default_engine():
    exe = "bondengine.exe" if os.name == "nt" else "bondengine"
    for candidate in (ROOT / "build" / exe, ROOT / "build" / "Release" / exe, ROOT / "build" / "Debug" / exe):
        if candidate.is_file():
            return candidate
    return ROOT / "build" / exe


class Engine:
    def __init__(self, executable, data):
        self.executable = pathlib.Path(executable).resolve()
        self.data = pathlib.Path(data).resolve()
        if not self.executable.is_file():
            sys.exit(f"engine not found: {self.executable}\n"
                     "Build it first (cmake -S . -B build && cmake --build build) or pass --engine PATH.")
        if not (self.data / "bonds.json").is_file():
            sys.exit(f"no bonds.json in data directory {self.data}")
        self.lock = threading.Lock()
        self.runs = 0
        try:
            out = subprocess.run([str(self.executable), "version"], capture_output=True, text=True, timeout=10)
            self.version = out.stdout.strip() or None
        except (OSError, subprocess.TimeoutExpired) as e:
            sys.exit(f"cannot run engine {self.executable}: {e}")

    def path(self, name, allowed):
        if not isinstance(name, str) or name not in allowed:
            raise BadRequest("file", f"unknown file '{name}'")
        p = self.data / name
        if not p.is_file():
            raise BadRequest("file", f"{name} is not present in the data directory")
        return str(p)

    def run(self, args):
        cmd = [str(self.executable), *args]
        start = time.perf_counter()
        try:
            p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", timeout=ENGINE_TIMEOUT_S,
                               cwd=str(self.data))
        except (subprocess.TimeoutExpired, OSError) as e:
            message = (f"engine timed out after {ENGINE_TIMEOUT_S} s" if isinstance(e, subprocess.TimeoutExpired)
                       else f"cannot run engine: {e}")
            return {"exit_code": None, "result": None, "diagnostics": [message],
                    "command": self.display(cmd), "elapsed_ms": (time.perf_counter() - start) * 1000}
        elapsed = (time.perf_counter() - start) * 1000
        with self.lock:
            self.runs += 1
        result = None
        if p.stdout.strip():
            try:
                result = json.loads(p.stdout)
            except json.JSONDecodeError:
                result = None
        diagnostics = [line for line in p.stderr.splitlines() if line.strip()]
        if p.stdout.strip() and result is None:
            diagnostics.append("adapter: the engine wrote output that is not JSON")
        return {"exit_code": p.returncode, "result": result, "diagnostics": diagnostics,
                "command": self.display(cmd), "elapsed_ms": elapsed}

    def display(self, cmd):
        """Command line for the run-details panel, with paths shown relative to the repository."""
        def short(a):
            try:
                return str(pathlib.Path(a).resolve().relative_to(ROOT))
            except (ValueError, OSError):
                return a
        return " ".join(short(a) if (os.sep in a or "/" in a) else a for a in cmd)


# ---------------------------------------------------------------------------------------
# Request validation. Everything the engine receives passes through one of these.

def text_id(body, key, required=True):
    v = body.get(key)
    if v is None and not required:
        return None
    if not isinstance(v, str) or not ID.match(v):
        raise BadRequest(key, "expected an identifier of letters, digits, '.', '_' or '-'")
    return v


def date(body, key):
    v = body.get(key)
    if not isinstance(v, str) or not DATE.match(v):
        raise BadRequest(key, "expected a date as YYYY-MM-DD")
    try:
        dt.date.fromisoformat(v)
    except ValueError:
        raise BadRequest(key, f"{v} is not a calendar date")
    return v


def number(body, key, lo, hi, required=True):
    v = body.get(key)
    if v is None and not required:
        return None
    if (isinstance(v, bool) or not isinstance(v, (int, float))
            or (isinstance(v, float) and not math.isfinite(v))):
        raise BadRequest(key, "expected a finite number")
    if not lo <= v <= hi:
        raise BadRequest(key, f"must be between {lo:g} and {hi:g}")
    return repr(float(v))


def choice(body, key, options, default=None):
    v = body.get(key, default)
    if v not in options:
        raise BadRequest(key, f"must be one of {', '.join(options)}")
    return v


def reject_unknown(body, allowed):
    extra = sorted(set(body) - set(allowed))
    if extra:
        raise BadRequest(extra[0], "unknown field")


def request_object(pairs):
    """Reject ambiguous duplicate fields at every JSON object depth."""
    obj = {}
    for key, value in pairs:
        if key in obj:
            raise BadRequest(key, "duplicate field")
        obj[key] = value
    return obj


def reject_constant(value):
    raise BadRequest("body", f"{value} is not a JSON number")


class App:
    def __init__(self, engine):
        self.engine = engine
        self.bond_index = self.index_bonds()

    def index_bonds(self):
        """bond id -> (file, summary) for the selector. The engine still validates each bond."""
        index = {}
        for name, label in BOND_FILES.items():
            p = self.engine.data / name
            if not p.is_file():
                continue
            doc = self.read_json(name)
            bonds = doc.get("bonds", []) if isinstance(doc, dict) else []
            if not isinstance(bonds, list):
                continue
            for b in bonds:
                if isinstance(b, dict) and isinstance(b.get("id"), str) and ID.match(b["id"]):
                    index.setdefault(b["id"], {"file": name, "group": label, "id": b["id"],
                                               "type": b.get("type"), "currency": b.get("currency"),
                                               "maturity_date": b.get("maturity_date"),
                                               "coupon_rate": b.get("coupon_rate"),
                                               "description": b.get("description")})
        return index

    def read_json(self, name):
        p = self.engine.data / name
        try:
            return json.loads(p.read_text(encoding="utf-8-sig")) if p.is_file() else None
        except (json.JSONDecodeError, UnicodeError):
            return None

    def meta(self):
        market = self.read_json("market.json") or {}
        quotes = {q.get("bond_id"): q for q in (self.read_json("quotes.json") or {}).get("quotes", [])
                  if isinstance(q, dict)}
        portfolio = self.read_json("portfolio.json") or {}
        book = self.read_json("book.json") or {}
        scenarios = (self.read_json("scenarios.json") or {}).get("scenarios", [])
        present = lambda files: [{"file": f, "label": l} for f, l in files.items() if (self.engine.data / f).is_file()]
        return {
            "engine": {"path": self.engine.display([str(self.engine.executable)]),
                       "version": self.engine.version},
            "data_directory": self.engine.display([str(self.engine.data)]),
            "sample_data": self.engine.data == (ROOT / "examples").resolve(),
            "snapshot": {"id": market.get("snapshot_id"), "as_of": market.get("as_of"),
                         "description": market.get("description"),
                         "curves": [{"id": c.get("id"), "currency": c.get("currency")}
                                    for c in market.get("curves", []) if isinstance(c, dict)]},
            "bonds": list(self.bond_index.values()),
            "quotes": quotes,
            "default_settlement": portfolio.get("settlement", market.get("as_of")),
            "portfolios": present(PORTFOLIOS),
            "books": present(BOOKS),
            "markets": present(MARKETS),
            "scenarios": scenarios,
            "default_sizes": book.get("sizes", []),
        }

    def analyze(self, body):
        reject_unknown(body, {"bond_id", "settlement", "quote_type", "quote_value", "market", "z_spread_bp"})
        bond_id = text_id(body, "bond_id")
        if bond_id not in self.bond_index:
            raise BadRequest("bond_id", f"no bond '{bond_id}' in the data directory")
        settlement = date(body, "settlement")
        quote_type = choice(body, "quote_type", ["clean", "dirty", "yield", "none"], "none")
        market = self.engine.path(body.get("market", "market.json"), MARKETS)
        args = ["analyze", "--bonds", self.engine.path(self.bond_index[bond_id]["file"], BOND_FILES),
                "--calendars", self.engine.path("calendars.json", {"calendars.json": ""}),
                "--bond-id", bond_id, "--settlement", settlement, "--market", market]
        if quote_type == "yield":
            args += ["--yield", number(body, "quote_value", -19.8, 10)]
        elif quote_type != "none":
            args += [f"--{quote_type}", number(body, "quote_value", -1e9, 1e9)]
        z = body.get("z_spread_bp")
        if z is not None:
            number(body, "z_spread_bp", -9900, 100000)
            args += ["--z-spread", repr(float(z) / 10000)]
        return self.engine.run(args)

    def schedule(self, body):
        reject_unknown(body, {"bond_id"})
        bond_id = text_id(body, "bond_id")
        if bond_id not in self.bond_index:
            raise BadRequest("bond_id", f"no bond '{bond_id}' in the data directory")
        return self.engine.run(["schedule", "--bonds", self.engine.path(self.bond_index[bond_id]["file"], BOND_FILES),
                                "--calendars", self.engine.path("calendars.json", {"calendars.json": ""}),
                                "--bond-id", bond_id])

    def portfolio(self, body):
        reject_unknown(body, {"portfolio", "market", "workers"})
        workers = body.get("workers", 2)
        if isinstance(workers, bool) or not isinstance(workers, int) or not 1 <= workers <= 64:
            raise BadRequest("workers", "must be a whole number from 1 to 64")
        bonds = self.engine.path("bonds.json", BOND_FILES)
        return self.engine.run([
            "portfolio", "--portfolio", self.engine.path(body.get("portfolio", "portfolio.json"), PORTFOLIOS),
            "--bonds", bonds, "--calendars", self.engine.path("calendars.json", {"calendars.json": ""}),
            "--market", self.engine.path(body.get("market", "market.json"), MARKETS),
            "--scenarios", self.engine.path("scenarios.json", {"scenarios.json": ""}),
            "--workers", str(workers), "--detail", "full"])

    def demand(self, body):
        reject_unknown(body, {"book", "size"})
        args = ["demand", "--book", self.engine.path(body.get("book", "book.json"), BOOKS)]
        if body.get("size") is not None:
            # Negative sizes are passed through on purpose: the engine owns that rule.
            args += ["--sizes", number(body, "size", -1e15, 1e15)]
        return self.engine.run(args)


def make_handler(app, allowed_hosts):
    routes = {"/api/analyze": app.analyze, "/api/schedule": app.schedule,
              "/api/portfolio": app.portfolio, "/api/demand": app.demand}

    class Handler(BaseHTTPRequestHandler):
        server_version = "bondengine-dashboard"

        def log_message(self, fmt, *args):
            sys.stderr.write("%s %s\n" % (self.log_date_time_string(), fmt % args))

        def send(self, status, payload, content_type="application/json; charset=utf-8"):
            data = payload if isinstance(payload, bytes) else json.dumps(payload).encode()
            self.send_response(status)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Content-Security-Policy",
                             "default-src 'self'; img-src 'self' data:; style-src 'self'; object-src 'none'; "
                             "base-uri 'none'; frame-ancestors 'none'")
            self.end_headers()
            self.wfile.write(data)

        def host_ok(self):
            # Blocks DNS-rebinding: only requests addressed to this machine are served.
            host = (self.headers.get("Host") or "").rsplit(":", 1)[0].strip("[]").lower()
            if host in allowed_hosts:
                return True
            self.send(HTTPStatus.FORBIDDEN, {"error": {"field": "Host", "message": "unexpected Host header"}})
            return False

        def do_GET(self):
            if not self.host_ok():
                return
            path = self.path.split("?", 1)[0]
            if path == "/api/meta":
                return self.send(HTTPStatus.OK, app.meta())
            if path == "/api/health":
                return self.send(HTTPStatus.OK, {"ok": True, "engine_runs": app.engine.runs})
            if path == "/":
                path = "/index.html"
            target = (STATIC / path.lstrip("/")).resolve()
            if STATIC not in target.parents or not target.is_file() or target.suffix not in CONTENT_TYPES:
                return self.send(HTTPStatus.NOT_FOUND, {"error": {"message": "not found"}})
            self.send(HTTPStatus.OK, target.read_bytes(), CONTENT_TYPES[target.suffix])

        def do_POST(self):
            if not self.host_ok():
                return
            handler = routes.get(self.path)
            if handler is None:
                return self.send(HTTPStatus.NOT_FOUND, {"error": {"message": "not found"}})
            media_type = (self.headers.get("Content-Type") or "").split(";", 1)[0].strip().lower()
            if media_type != "application/json":
                return self.send(HTTPStatus.UNSUPPORTED_MEDIA_TYPE,
                                 {"error": {"message": "send application/json"}})
            try:
                length = int(self.headers.get("Content-Length") or 0)
            except ValueError:
                length = -1
            if not 0 < length <= MAX_BODY:
                return self.send(HTTPStatus.BAD_REQUEST, {"error": {"message": "missing or oversized body"}})
            try:
                body = json.loads(self.rfile.read(length).decode("utf-8"),
                                  object_pairs_hook=request_object, parse_constant=reject_constant)
                if not isinstance(body, dict):
                    raise BadRequest("body", "expected a JSON object")
                return self.send(HTTPStatus.OK, handler(body))
            except (ValueError, UnicodeError, RecursionError):
                return self.send(HTTPStatus.BAD_REQUEST, {"error": {"field": "body", "message": "body is not JSON"}})
            except BadRequest as e:
                return self.send(HTTPStatus.BAD_REQUEST, {"error": {"field": e.field, "message": str(e)}})

    return Handler


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--engine", default=os.environ.get("BONDENGINE") or str(default_engine()),
                        help="path to the bondengine executable (default: build/bondengine[.exe])")
    parser.add_argument("--data", default=str(ROOT / "examples"),
                        help="directory with bonds.json, calendars.json, market.json, ... (default: examples)")
    parser.add_argument("--host", default="127.0.0.1", help="bind address (default 127.0.0.1)")
    parser.add_argument("--port", type=int, default=8050)
    args = parser.parse_args()
    app = App(Engine(args.engine, args.data))
    hosts = {"127.0.0.1", "localhost", "::1", args.host.lower()}
    server = ThreadingHTTPServer((args.host, args.port), make_handler(app, hosts))
    shown = "localhost" if args.host in ("127.0.0.1", "::1") else args.host
    print(f"bondengine dashboard on http://{shown}:{server.server_address[1]}/  (engine: {app.engine.executable})",
          flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == "__main__":
    main()
