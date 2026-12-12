# Edge-case review

Checked on 11 December 2026, initially on `edge-case-hardening`. That initial pass
left the original submission references unchanged. After the full review, the
candidate requested integration: `main`, the prepared tag and refreshed handoff
first used reviewed implementation `c7ff896e8062ee9eadb59aaa159458410e8031db`.
The later [patch review](PATCH_REVIEW.md) records input corrections; the
[startup review](STARTUP_REVIEW.md) describes the current prepared snapshot.
The later [full project review](PROJECT_REVIEW.md) adds further corrections and
updates the test counts. Results below describe the initial edge-case pass.

## Findings and corrections

The initial 37 exploratory checks found 11 failing checks. Several failures shared
one underlying cause; health-recovery checks are included in that count.

| Finding | Before | Correction and regression coverage |
|---|---|---|
| Supported year boundaries | Valid bonds near 1900 or 2299 failed because the internal reference grid padded into 1899 or 2300 and reused the public-input date restriction. | Construct internal reference dates separately; input parsing remains restricted to 1900-2299. Test both limits, all six day counts, all four frequencies, zero-coupon bonds, and closed settlement. |
| Extremely small amortizing face | `100 / face` overflowed at `face = 1e-308`; schedule output could become partial invalid JSON when a non-finite payment was written. | Normalize each paydown as `(amount / face) * 100`. Check scale-invariant principal totals and prices from subnormal face values through the largest finite double. |
| Wrong filename types | JSON arrays or objects supplied as market/portfolio/book filenames caused an unhashable-type exception and closed the HTTP connection. | Validate the filename is a string before lookup. Reject before invoking the engine. |
| Huge integers and malformed request bodies | A 401-digit numeric value, invalid UTF-8, or an integer token beyond Python's conversion limit could close the HTTP connection. | Compare integers against bounds before float conversion; reject malformed encoding, decoding limits, and excessive nesting with HTTP 400. Verify subsequent requests still succeed. |
| Duplicate/non-standard JSON fields | Duplicate request keys used the last value; Python also accepts non-standard NaN/Infinity tokens by default. | Reject duplicate fields at every object depth and non-standard numeric constants. |
| Raw UTF-8 in CLI JSON | The C++ string reader checked escape sequences but did not validate raw multibyte sequences. | Reject invalid leading/continuation bytes, overlong forms, encoded surrogates, truncated sequences, and code points above U+10FFFF. Valid accented/CJK/emoji strings and escaped surrogate pairs still parse. |
| Engine unavailable after startup | The adapter handled timeouts but did not handle execution-time operating-system errors. | Return structured diagnostics for both unavailable executables and timeouts. |

## Edge cases exercised

| Area | Checks |
|---|---|
| Dates and schedules | Invalid leap dates; leap-year and February month ends; modified following/preceding crossing month/year; calendar coverage; short/long front/back stubs; invalid stubs; independent coupon/redemption rolls; supported year endpoints. |
| Settlement and entitlement | Before issue; on issue; day before/on coupon payment; on/after maturity; redemption pending after maturity; ex-coupon boundary inclusive; negative accrued interest; fully closed positions. |
| Pricing, curves, and solvers | Zero/negative yields; exact yield-domain endpoints and just outside them; zero/negative quote prices; unreachable/non-unique inverses; negative curves/spreads; duplicate/unordered pillars; missing horizon; curve valuation at settlement; risk by bumping. |
| Numeric scale | Tiny/huge face values; finite extreme quantities; overflow-producing shocks; no NaN/Infinity JSON; conservation of normalized amortization and price identities. |
| Auctions | Empty book; all-zero bids; size zero/negative; exact subscription; fractional pro-rata ties; undersubscription; extremely small/large prices and quantities; undefined elasticity; clearing-price/VWAP distinction. |
| Portfolios | Empty/closed portfolios; partial failures; missing bonds/curves; long/short positions; exactly offsetting totals; currency-filtered shocks; workers exceeding position count; deterministic results across worker counts. |
| CLI/API contracts | Invalid and duplicate JSON; invalid UTF-8; unknown fields/IDs; arrays/objects/null/booleans instead of filenames; huge integers; NaN/Infinity; malformed/deep/oversized bodies; Host/content-type/path validation; backend execution failure/timeout. |
| Browser | Pricing, portfolio, and auction flows; stale inputs and partial/error states; keyboard navigation; downloads; desktop/mobile widths; no console errors. |

## Results

- **91 Linux tests passed:** 50 C++ unit, 17 CLI, 12 QuantLib comparison, and 12
  dashboard/adapter tests. Individual tests also contain parameterized/property
  cases; 91 is the test-function count.
- **38 targeted exploratory checks passed** after the corrections, including
  recovery requests. The extra check exercises malformed raw UTF-8 through the CLI.
- AddressSanitizer and UndefinedBehaviorSanitizer: 50 unit tests and all 17 CLI
  tests passed, including **2,000 mutations with seed 20261213**. No sanitizer
  errors were reported.
- The full desktop/mobile Chrome walkthrough passed using the fixed engine and
  adapter with the existing pinned Python runtime. The standalone dashboard image
  also built successfully.

The detailed before/after check names and validation summary are in
[edge-case-validation.json](edge-case-validation.json). Regressions live in
[test_boundaries.cpp](../tests/unit/test_boundaries.cpp),
[test_demand_portfolio.cpp](../tests/unit/test_demand_portfolio.cpp),
[test_cli.py](../tests/cli/test_cli.py), and
[test_server.py](../tests/dashboard/test_server.py).

## Scope and limits

These tests provide evidence for the cases above, not proof over every possible
input. New financial stress-performance benchmarks and native Windows recompilation
were not performed for this branch. The original submission's build timing remains
historical evidence for that original revision.

The optional dashboard image's package-download stage took about 273 seconds during
this review because of snapshot-server latency. It is separate from the assignment's
CLI sample-evaluation routine. Dependency pinning fixes versions; it does not bound
external network latency. Do not treat one successful cold-build observation as a
universal three-minute startup guarantee.
