#!/usr/bin/env python3
"""End-to-end check of the dashboard in a real browser (Playwright + Chrome or Chromium).

    pip install playwright        # plus a browser: `playwright install chromium`, or pass --chrome
    python3 tests/dashboard/browser_check.py [--chrome /usr/bin/google-chrome] [--screenshots out/dashboard]

Starts its own adapter on a free port (or uses --base-url for a running dashboard),
drives every view at desktop and mobile widths, and prints one PASS line per behaviour.
Exits non-zero on the first failure.
"""
import argparse
import json
import os
import pathlib
import socket
import subprocess
import sys
import time
import urllib.request

from playwright.sync_api import expect, sync_playwright

ROOT = pathlib.Path(__file__).resolve().parents[2]
ENGINE = os.environ.get("BONDENGINE", str(ROOT / "build" / "bondengine"))

# Delays every adapter call by `window.__delayMs` so in-flight behaviour can be exercised.
SLOW_FETCH = """
(() => {
  const real = window.fetch.bind(window);
  window.__delayMs = 0;
  window.fetch = async (...args) => {
    if (window.__delayMs) await new Promise((r) => setTimeout(r, window.__delayMs));
    return real(...args);
  };
})();
"""


def ok(message):
    print(f"PASS {message}", flush=True)


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--chrome", help="browser executable (default: Playwright's Chromium)")
    ap.add_argument("--screenshots", help="directory for desktop and mobile screenshots")
    ap.add_argument("--base-url", help="test an already running dashboard, such as a Compose container")
    args = ap.parse_args()
    shots = pathlib.Path(args.screenshots) if args.screenshots else None
    if shots:
        shots.mkdir(parents=True, exist_ok=True)

    server = None
    if args.base_url:
        base = args.base_url.rstrip("/") + "/"
    else:
        port = free_port()
        server = subprocess.Popen([sys.executable, str(ROOT / "dashboard" / "server.py"), "--engine", ENGINE,
                                   "--port", str(port)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        base = f"http://127.0.0.1:{port}/"
    runs = lambda: json.load(urllib.request.urlopen(base + "api/health"))["engine_runs"]
    for _ in range(100):
        try:
            runs()
            break
        except OSError:
            time.sleep(0.05)

    try:
        with sync_playwright() as p:
            launch = {"args": ["--no-sandbox"]}
            if args.chrome:
                launch["executable_path"] = args.chrome
            browser = p.chromium.launch(**launch)
            ctx = browser.new_context(viewport={"width": 1440, "height": 1000}, accept_downloads=True)
            ctx.add_init_script(SLOW_FETCH)
            page = ctx.new_page()
            errors = []
            page.on("pageerror", lambda e: errors.append(str(e)))
            page.on("console", lambda m: errors.append(m.text) if m.type == "error" else None)

            def ran(view):
                expect(page.locator(f"#{view}-status")).to_contain_text("Engine exit", timeout=15000)

            # ---- opens on Bond Pricing with FIX-2031 ---------------------------------------
            page.goto(base)
            ran("pricing")
            expect(page.locator("h1")).to_have_text("Bond Pricing")
            expect(page.locator("#bond-input")).to_have_value("FIX-2031")
            expect(page.locator("#sample-chip")).to_have_text("Sample data")
            expect(page.locator("#snapshot-label")).to_contain_text("11 Dec 2026")
            kpis = page.locator("#pricing-kpis .kpi-value")
            expect(kpis.nth(0)).to_have_text("101.2500")
            expect(kpis.nth(3)).to_have_text("6.9177%")
            ok("opens on Bond Pricing with FIX-2031, sample label, snapshot date; clean price 101.2500")
            expect(page.locator("#cf-table tbody tr")).to_have_count(15)
            expect(page.locator("#cf-chart svg")).to_have_attribute("role", "img")
            expect(page.locator("#cf-chart svg")).to_contain_text("per 100 original face")
            ok("cash-flow chart carries units and an accessible summary; table has all 15 flows")
            if shots:
                page.screenshot(path=str(shots / "desktop-pricing.png"), full_page=True)

            # ---- a price belongs to its settlement date -----------------------------------
            warning = page.locator("#quote-date-warning")
            expect(page.locator("#quote-source")).to_contain_text("14 Dec 2026")
            expect(warning).to_be_hidden()
            page.locator("#settlement").fill("2031-06-13")
            expect(warning).to_contain_text("Price quote is for another settlement date")
            expect(warning).to_contain_text("14 Dec 2026")
            expect(warning).to_contain_text("13 Jun 2031")
            page.locator("#reprice").click()
            ran("pricing")
            expect(warning).to_be_visible()
            expect(page.locator("#quote-value")).to_have_value("101.25")
            page.locator("label[for=qt-yield]").click()
            page.locator("#quote-value").fill("7.5")
            expect(warning).to_be_hidden()
            page.locator("#reprice").click()
            expect(kpis.nth(3)).to_have_text("7.5000%")
            page.locator("label[for=qt-clean]").click()
            page.locator("#quote-value").fill("100")
            expect(warning).to_be_hidden()
            page.locator("#settlement").fill("2031-06-12")
            expect(warning).to_contain_text("entered for 13 Jun 2031")
            page.locator("label[for=qt-none]").click()
            expect(warning).to_be_hidden()
            page.locator("#settlement").fill("2026-12-14")
            page.locator("#bond-input").fill("FIX-2031")
            page.keyboard.press("Enter")
            ran("pricing")
            expect(warning).to_be_hidden()
            expect(page.locator("#quote-value")).to_have_value("101.25")
            page.locator("#reprice").focus()

            # ---- changing the bond runs the engine -----------------------------------------
            before = runs()
            page.locator("#bond-input").click()
            page.keyboard.type("ZERO")
            expect(page.locator("#bond-listbox li[role=option]")).to_have_count(1)
            page.keyboard.press("Enter")
            ran("pricing")
            expect(page.locator("#instrument-strip")).to_contain_text("ZERO-2029")
            expect(page.locator("#quote-value")).to_have_value("86.4")
            expect(kpis.nth(0)).to_have_text("86.4000")
            assert runs() == before + 1, "bond change did not run the engine exactly once"
            ok("choosing ZERO-2029 by keyboard reprices through the engine (clean 86.4000)")

            # ---- changing the quote runs the engine ----------------------------------------
            page.locator("#bond-input").fill("FIX")
            page.keyboard.press("Enter")
            ran("pricing")
            expect(page.locator("#quote-value")).to_have_value("101.25")
            page.locator("#quote-value").fill("100")
            expect(page.locator("#pricing-status")).to_contain_text("Inputs changed")
            before = runs()
            page.locator("#quote-value").press("Enter")
            expect(kpis.nth(0)).to_have_text("100.0000")
            assert runs() == before + 1
            y100 = kpis.nth(3).inner_text()
            page.locator("label[for=qt-yield]").click()
            hint = page.locator("#yield-unit-hint")
            page.locator("#quote-value").fill("0.075")
            expect(hint).to_have_text("You entered 0.075%. Did you mean 7.5%?")
            page.locator("#reprice").click()
            expect(kpis.nth(3)).to_have_text("0.0750%")
            page.locator("#quote-value").fill("-0.075")
            expect(hint).to_have_text("You entered -0.075%. Did you mean -7.5%?")
            for value in ("0", "0.5", "abc"):
                page.locator("#quote-value").fill(value)
                expect(hint).to_be_hidden()
            page.locator("#quote-value").fill("7.5")
            expect(hint).to_be_hidden()
            page.locator("#reprice").click()
            expect(kpis.nth(3)).to_have_text("7.5000%")
            assert y100 != "7.5000%"
            ok("stored/entered price dates warn; percent-yield nudges do not change input; Reprice/Enter reprices clean 100 and yield 7.5%")

            # ---- download ------------------------------------------------------------------
            with page.expect_download() as d:
                page.locator("#download-json").click()
            payload = json.loads(pathlib.Path(d.value.path()).read_text())
            assert payload["request"]["quote_value"] == 0.075 and payload["engine"]["exit_code"] == 0
            assert payload["result"]["results"][0]["yield_valuation"]["yield"] == 0.075
            ok(f"Download JSON saves the request, engine metadata and raw result ({d.value.suggested_filename})")

            # ---- input kept while a request runs, and after it ---------------------------------
            page.locator("label[for=qt-clean]").click()
            page.locator("#quote-value").fill("101.25")
            page.evaluate("window.__delayMs = 900")
            page.locator("#reprice").click()
            expect(page.locator("#reprice")).to_have_attribute("aria-busy", "true")
            page.locator("#quote-value").fill("99.5")
            ran("pricing")
            page.evaluate("window.__delayMs = 0")
            expect(page.locator("#quote-value")).to_have_value("99.5")
            expect(kpis.nth(0)).to_have_text("101.2500")
            expect(page.locator("#pricing-status")).to_contain_text("Inputs changed")
            ok("an edit made while the engine runs is kept and flagged as not yet priced")

            # ---- partial result ------------------------------------------------------------
            page.locator("#quote-value").fill("-5")
            page.locator("#reprice").click()
            expect(page.locator("#pricing-alerts")).to_contain_text("Partial result")
            expect(page.locator("#pricing-alerts")).to_contain_text("NON_POSITIVE_PRICE")
            expect(kpis.nth(3)).to_have_text("Not defined")
            expect(page.locator("#pricing-kpis .kpi").nth(0)).to_contain_text("Curve basis")
            ok("exit code 2 keeps the curve valuation, labels the undefined yield, shows diagnostics")

            # ---- invalid inputs ------------------------------------------------------------
            before = runs()
            page.locator("#quote-value").fill("abc")
            page.locator("#reprice").click()
            expect(page.locator("#pricing-alerts")).to_contain_text("must be a number")
            expect(page.locator("#quote-value")).to_have_attribute("aria-invalid", "true")
            expect(page.locator("#quote-value")).to_be_focused()
            assert runs() == before, "invalid quote reached the engine"
            for typed in ("101,25", "1,01.25", "101 25", "1_000", "1,000,00"):
                page.locator("#quote-value").fill(typed)
                page.locator("#reprice").click()
                expect(page.locator("#pricing-alerts")).to_contain_text("Check the input")
                assert runs() == before, f"ambiguous quote {typed!r} reached the engine"
            ok("non-numeric and ambiguous quotes (abc, 101,25, 101 25) are caught before the engine; field marked invalid and focused")
            page.locator("#quote-value").fill("101.25")
            page.locator("#settlement").fill("2020-01-01")
            page.locator("#reprice").click()
            expect(page.locator("#pricing-alerts")).to_contain_text("SETTLEMENT_BEFORE_ISSUE")
            expect(page.locator("#settlement")).to_have_value("2020-01-01")
            page.locator("#settlement").fill("2026-12-14")
            page.locator("#bond-input").fill("BAD-OVER")
            page.keyboard.press("Enter")
            expect(page.locator("#pricing-alerts")).to_contain_text("OVER_REDEMPTION")
            expect(page.locator("#instrument-strip")).to_contain_text("Failed validation")
            ok("engine diagnostics are shown for settlement before issue and an invalid term sheet")

            # ---- sortable table by keyboard ------------------------------------------------
            page.locator("#bond-input").fill("FIX-2031")
            page.keyboard.press("Enter")
            ran("pricing")
            page.locator(".sort-btn[data-key=pv]").focus()
            page.keyboard.press("Enter")
            expect(page.locator("#cf-table th[aria-sort=ascending]")).to_contain_text("Present value")
            page.keyboard.press("Enter")
            expect(page.locator("#cf-table th[aria-sort=descending]")).to_contain_text("Present value")
            expect(page.locator("#cf-table tbody tr").first).to_contain_text("Principal")
            ok("cash-flow table sorts by keyboard and reports aria-sort")

            # ---- portfolio -----------------------------------------------------------------
            page.locator(".nav a[data-view=portfolio]").click()
            ran("portfolio")
            expect(page.locator("#currency-cards")).to_contain_text("INR")
            expect(page.locator("#currency-cards")).to_contain_text("USD")
            expect(page.locator("#scenario-chart svg")).to_contain_text("change, INR")
            page.locator("#scenario-list input[value=flattener]").focus()
            page.keyboard.press("Space")
            expect(page.locator("#positions-sub")).to_contain_text("flattener")
            page.locator("#scenario-chart g.clickable").nth(2).click()
            expect(page.locator("#scenario-list input[value='parallel-100']")).to_be_checked()
            page.locator("label[for=ccy-USD]").click()
            expect(page.locator("#scenario-chart svg")).to_contain_text("change, USD")
            page.select_option("#portfolio-file", "portfolio_mixed.json")
            ran("portfolio")
            expect(page.locator("#portfolio-alerts")).to_contain_text("3 of 5 positions failed")
            expect(page.locator("#positions-table tr.failed")).to_have_count(3)
            expect(page.locator("#positions-table")).to_contain_text("UNKNOWN_BOND")
            expect(page.locator("#positions-table")).to_contain_text("SETTLEMENT_BEFORE_ISSUE")
            expect(page.locator("#currency-cards")).to_contain_text("Incomplete")
            ok("portfolio: scenario chosen by keyboard or chart, currency toggle, failed positions with reasons")
            if shots:
                page.screenshot(path=str(shots / "desktop-portfolio.png"), full_page=True)

            # ---- auction -------------------------------------------------------------------
            page.locator(".nav a[data-view=auction]").click()
            ran("auction")
            a = page.locator("#auction-kpis .kpi")
            expect(a.nth(0)).to_contain_text("290")
            expect(a.nth(1)).to_contain_text("110")
            expect(a.nth(3)).to_contain_text("Not defined")
            expect(a.nth(4)).to_contain_text("101.2241")
            expect(page.locator("#auction-alerts")).to_contain_text("Undersubscribed: 110 of 400 unfilled")
            expect(page.locator("#ladder-table tbody tr")).to_have_count(4)
            expect(page.locator("#demand-chart svg")).to_contain_text("price per 100")
            ok("auction size 400: filled 290, unfilled 110, no clearing price, VWAP 101.2241")
            if shots:
                page.screenshot(path=str(shots / "desktop-auction.png"), full_page=True)
            before = runs()
            for typed in ("1,5", "1,50"):
                page.locator("#auction-size").fill(typed)
                page.locator("#auction-size").press("Enter")
                expect(page.locator("#auction-alerts")).to_contain_text("comma in an unexpected place")
                assert runs() == before, f"ambiguous auction size {typed!r} reached the engine"
            for typed, expected in (("1,000", 1000), ("10,00,000", 1000000), ("1,000.5", 1000.5)):
                page.locator("#auction-size").fill(typed)
                with page.expect_response(lambda response: response.url.endswith("/api/demand")) as reply:
                    page.locator("#auction-size").press("Enter")
                result = reply.value.json()
                assert result["exit_code"] == 0, result
                assert result["result"]["sizes"][0]["requested"] == expected, typed
            page.locator("#auction-size").fill("150")
            page.locator("#auction-size").press("Enter")
            expect(a.nth(3)).to_contain_text("101.2500")
            expect(a.nth(1)).to_contain_text("0")
            page.select_option("#book-file", "book_partial.json")
            ran("auction")
            expect(page.locator("#auction-alerts")).to_contain_text("Partial book coverage")
            expect(page.locator("#book-strip")).to_contain_text("Partial book")
            ok("size 150 clears at 101.2500; partial book coverage is flagged")
            page.locator("#auction-size").fill("-5")
            page.locator("#run-auction").click()
            expect(page.locator("#auction-alerts")).to_contain_text("INVALID_SIZE")
            expect(page.locator("#auction-size")).to_have_value("-5")
            expect(page.locator("#auction-results")).to_have_class("results stale")
            ok("engine exit 1 shows INVALID_SIZE, keeps the input and dims the previous result")

            # ---- keyboard and focus --------------------------------------------------------
            page.goto(base + "#/auction")
            page.reload()
            ran("auction")
            page.keyboard.press("Tab")
            expect(page.locator(".skip-link")).to_be_focused()
            page.keyboard.press("Enter")
            expect(page.locator("main")).to_be_focused()
            expect(page.locator("h1")).to_have_text("Auction Demand")
            page.locator(".nav a[data-view=pricing]").focus()
            page.keyboard.press("Enter")
            ran("pricing")
            expect(page.locator("main")).to_be_focused()
            seen = []
            for _ in range(12):
                page.keyboard.press("Tab")
                info = page.evaluate("""() => { const e = document.activeElement; const s = getComputedStyle(e);
                    return [e.id || e.getAttribute('for') || e.textContent.trim().slice(0, 20), s.boxShadow !== 'none' || s.outlineStyle !== 'none'] }""")
                seen.append(info)
            names = [n for n, _ in seen]
            for needed in ("bond-input", "settlement", "qt-clean", "quote-value", "reprice"):
                assert needed in names, f"{needed} not reachable by Tab: {names}"
            missing = [n for n, visible in seen if not visible]
            assert not missing, f"no visible focus indicator on {missing}: {seen}"
            ok("skip link and nav move focus to the content; Tab reaches every pricing control with a visible focus ring")

            # ---- mobile --------------------------------------------------------------------
            mobile = browser.new_page(viewport={"width": 390, "height": 844})
            for view in ("pricing", "portfolio", "auction"):
                mobile.goto(f"{base}#/{view}")
                expect(mobile.locator(f"#{view}-status")).to_contain_text("Engine exit", timeout=15000)
                width = mobile.evaluate("document.documentElement.scrollWidth")
                assert width <= 390, f"{view} overflows the mobile viewport: {width}px"
                if shots:
                    mobile.screenshot(path=str(shots / f"mobile-{view}.png"), full_page=True)
            expect(mobile.locator("#pricing-kpis .kpi-value").first).to_have_text("101.2500")
            ok("390 px wide: all three views stack without horizontal scrolling")

            assert not errors, f"browser console errors: {errors}"
            ok("no console errors")
            browser.close()
    finally:
        if server is not None:
            server.terminate()
            server.wait(timeout=5)


if __name__ == "__main__":
    main()
