# Assumptions

Choices made where the plan and the implementation prompt are silent, ambiguous, or
could not be checked. Each one is reversible; the "Where" column says what to change.

## Inputs to the work itself

| # | Assumption | Why | Where |
|---|---|---|---|
| P1 | The official four-page IIT Delhi/Yubi assignment PDF was supplied and reviewed on 11 December 2026. It is the submission-requirements source. | The earlier project plan remains implementation context, not a replacement for the official brief. | `docs/SUBMISSION_CHECKLIST.md` |
| P2 | The report follows the official eight-section template and the strict 800-word maximum, including the required header and AI audit. | Official brief, page 3. | `SUBMISSION.md` |
| P3 | Candidate: Aryan; IIT Delhi; roll number 2023MT10693. | User-confirmed name and roll number; institution identified by the supplied brief. | `SUBMISSION.md` |
| P4 | Published commits use the GitHub identity `aryankalshan`, with no AI co-author trailers. | Requested publication identity. Original local history is preserved separately. | git history |
| P5 | Source is published privately at `aryankalshan/yubi-bond-engine`. No container registry image or assignment submission has been published. | GitHub source publication was authorized; images are built locally using the documented commands. | `README.md` |

## Stack and build

| # | Assumption | Why | Where |
|---|---|---|---|
| S1 | The C++ engine has no third-party libraries: JSON parsing/writing and the test harness are in-tree. | Nothing to download or pin for the evaluator build; strict parsing (duplicate and unknown keys rejected) is needed anyway. | `src/util/json.*` |
| S2 | Toolchain target is Ubuntu 24.04 with GCC 13 and CMake 3.28. | Matches the machine used for verification. | `Dockerfile` |
| S3 | QuantLib 1.44 (Python wheel) is the oracle and is only needed for verification, never for the evaluation run. | Keeps the sample run offline and small. | `tests/requirements.txt` |
| S4 | The Ubuntu base manifest is pinned by SHA-256. A fixed, signed Canonical archive snapshot supplies all APT packages, without live fallback. | Freeze base bytes and direct/transitive package resolution. TLS and package-signature verification remain enabled. | `Dockerfile`, `docker/ubuntu.sources` |
| S5 | CLI, dashboard, and verification targets were built from the official Ubuntu 24.04 image on 11 December 2026 using Docker Desktop Linux/amd64. The CLI demo, all 79 tests, and dashboard browser checks passed. | Container execution was verified separately from the native Windows build. | `README.md`, `Dockerfile`, `compose.yaml` |
| S6 | Direct Ubuntu packages use exact distro revisions; dependencies come from snapshot `20261210T000000Z`. QuantLib and optional browser clients use exact versions and wheel SHA-256 hashes. | The frozen archive retains those revisions and pins transitive resolution; Python installs enforce the hash locks. | `docker/README.md`, `tests/*requirements.txt` |

## Input contracts

| # | Assumption | Why |
|---|---|---|
| I1 | Rates and yields are decimals (`0.075` = 7.5%). Shocks and spreads in scenarios are basis points. | One unit per field, named in the field (`_bp`). |
| I2 | Unknown keys, duplicate keys and wrong types are errors. | A misspelt `coupon_rate` must not silently become a default. |
| I3 | `coupon_roll`, `day_count`, `end_of_month`, `calendar`, `currency` and `frequency` are required. `redemption_roll` defaults to `coupon_roll` and the resolved value is echoed in output. | No silent defaults for anything that changes money. |
| I4 | Bare `30/360`, `ACT/ACT` and `ACT/365` are rejected as ambiguous. | Each name covers more than one rule. |
| I5 | Prices, accrued interest and cash flows are always per 100 original face, whatever `face` the contract states. | Prompt requirement; avoids factor confusion on amortizers. |
| I6 | Coupon rates must be zero or positive. Yields and spreads may be negative. | Negative-coupon notes are outside the supported instrument set. |
| I7 | Dates are limited to years 1900–2299. | Bounded, documented domain. |
| I8 | Input files are UTF-8; a leading UTF-8 byte-order mark is ignored. UTF-16/32 files are refused with `INVALID_ENCODING`. | Windows editors and PowerShell add byte-order marks; RFC 8259 allows ignoring one. |

## Schedules and day counts

| # | Assumption | Why |
|---|---|---|
| D1 | The coupon grid is anchored on `penultimate_coupon_date` if given, else maturity. Dates are `anchor + k × months`, never iterated, so day-of-month is preserved. | Prevents Jan 31 → Feb 28 → Mar 28 drift. |
| D2 | An irregular first or last period needs an explicit boundary date; otherwise the bond is rejected. A stub may be short, or long up to (not including) two regular periods. | "Reject ambiguous terms". |
| D3 | `end_of_month: true` has an effect only if the anchor is itself a month-end. | Usual market meaning. |
| D4 | Each coupon is `rate × outstanding principal × day-count fraction` of the unadjusted accrual period. There is no "regular coupon = rate/frequency" override: ACT/365F coupons vary with period length. | Single rule for all day counts. |
| D5 | Accrual dates are never adjusted; only payment dates are rolled. | Prompt requirement. |
| D6 | `30U/360` needs an explicit `day_count_eom`. `true` applies the SIFMA end-of-February rules, `false` is the plain 30/360 bond basis. | "Explicit end-of-month treatment". |
| D7 | Bundled calendars are illustrative (weekends plus a few fixed holidays). They are **not** official exchange or RBI calendars. | No authoritative holiday source was verified. Supply your own for real use. |

## Settlement, accrual and entitlement

| # | Assumption | Why |
|---|---|---|
| E1 | A buyer receives a cash flow only if its adjusted payment date is strictly after settlement. | Same-day cash goes to the seller. |
| E2 | Ex-coupon start = adjusted coupon payment date minus N calendar or business days, inclusive. Settlement on or after it loses that coupon. | Same anchor QuantLib uses. |
| E3 | Ex-coupon applies to coupons only; principal (including amortization paydowns) is decided by E1 alone. | Documented single rule. |
| E4 | Accrued interest = coupons still owed to the buyer for periods already ended, plus either `+rate × N × fraction(start, S)` (current coupon still coming) or `−rate × N × fraction(S, end)` (ex-coupon or already paid early under a preceding roll). | Keeps `dirty = clean + accrued` and a continuous clean price when a rolled payment is pending. |
| E5 | Settlement before issue is an error. Settlement with no remaining cash returns status `CLOSED` with no yield or risk. | Prompt requirement. |
| E6 | Settlement may be any date, including a weekend or holiday; it is not checked against a calendar or a T+n rule. | No settlement-cycle rule was specified. |
| E7 | Principal that is contractually due but not yet paid stays in both dirty and clean price (it is not accrued interest). | It is cash the buyer receives, not interest. |
| E8 | Ex-coupon days must be 0–60 and shorter than every coupon period, including short stubs; otherwise the bond is rejected as `UNSUPPORTED_TERMS`. | One entitlement rule for the whole bond; per-period exceptions are not implemented. |

## Yields, curves, spreads and risk

| # | Assumption | Why |
|---|---|---|
| V1 | Yield is compounded at the coupon frequency (for zero-coupon bonds, at the stated `frequency`). Every period, including the last, is compounded; no money-market simple yield. | One convention. |
| V2 | Yield time is counted in quasi-coupon periods from settlement to payment date. The part-period uses actual days, except 30/360 bonds which use 30/360 days (`E − A`, as spreadsheet `PRICE` does). | Gives price = par when yield = coupon on a coupon date for ICMA and 30/360 bonds. QuantLib instead chains 30/360 fractions, so it differs when coupon dates are February month-ends (pinned by `test_month_end_30e360_street_convention`). |
| V3 | Supported yield domain: `-0.99 × frequency ≤ y ≤ 10`. Supported Z-spread domain: `-0.99 ≤ z ≤ 10`. Outside returns a status, not a number. | Bounded numerics. |
| V4 | Curve time basis is `ACT/365F`, `ACT/360` or `ACT/ACT ISDA`. Discount factor at `as_of` is 1. Pillars must be strictly increasing in file order. No extrapolation. | Additive time bases only. |
| V5 | Curve prices are values at settlement: `PV / DF(settlement)`. Settlement must not precede `as_of`. | "All quoted values are at settlement". |
| V6 | Z-spread is a constant continuously compounded spread on the curve's zero rates. | Preserves log-linear interpolation. |
| V7 | Yield risk shocks the quoted yield; curve risk shocks continuously compounded zero rates in parallel. Both are on dirty price; DV01 is positive when price falls as rates rise. | Reported with the basis named. |
| V8 | Curve-shape shocks are piecewise-linear in tenor, flat beyond the end points, applied at curve pillars and then re-interpolated. | Simple and exactly reproducible. |
| V9 | Curve pillar rates above 100% in magnitude are treated as a unit mistake; scenario shocks are limited to ±100,000 bp. This broad stress domain can produce very large finite valuations. A `complete` result means no calculation failed, not that its economic assumptions are plausible. | Numeric/unit bounds are separate from economic judgment. |

## Demand and auction

| # | Assumption | Why |
|---|---|---|
| A1 | Bids are bids to **buy** from the seller/issuer; quantities are incremental face amounts. | "Sell quantity" in F7. |
| A2 | Zero quantity is allowed (a price level with no new demand, giving a flat interval); negative quantity or non-positive price is rejected and the whole book fails. | A partly-read book would misstate demand. |
| A3 | Levels tie only when the parsed prices are exactly equal. | No hidden bucketing. |
| A4 | Pro-rata allocation is exact (fractional), with no lot rounding. | Lot rules were not given. |
| A5 | An undersubscribed uniform auction reports no clearing price; the lowest bid is shown separately. | "Without inventing a full-clear price". |

## Portfolio and benchmarks

| # | Assumption | Why |
|---|---|---|
| R1 | `quantity_face` is original face amount and may be negative (short). Value = dirty/100 × quantity. | Natural position convention. |
| R2 | A repeated `position_id` fails the second and later occurrences. A `bond_id` defined twice fails every position using it. Repeated `scenario_id` fails the whole run. | Never guess which definition was meant. |
| R3 | Portfolio values use the market curve for the bond's currency plus a position Z-spread (given, or implied once from a base quote and then held fixed). | One valuation path for base and shocks. |
| R4 | Benchmark workloads are synthetic and seeded; they are not market data. | No data supplied. |

## Dashboard

| # | Assumption | Why |
|---|---|---|
| U1 | The dashboard is a Python standard-library adapter plus static HTML, CSS and JavaScript, with no build step or third-party front-end code. Inter is bundled (SIL Open Font License). | Runs offline next to the CLI; nothing to install for the evaluator. |
| U2 | It reads only the known example file names inside `--data` (bonds, bonds_edge, bonds_invalid, market variants, portfolios, books, scenarios). Editing positions or bids is done in those files, not in the browser. | Keeps every engine argument a validated, known path. |
| U3 | Selecting a bond reprices at once and loads that bond's quote from `quotes.json` when one exists. Edits to settlement or quote wait for Reprice or Enter, and the results are marked stale until then. | The spec asks for both "changing the bond triggers a calculation" and a clear Reprice button. |
| U4 | The headline prices use the yield basis when a quote or yield is given, otherwise the curve basis; both are shown side by side and labelled. | The two bases give different clean prices for the same bond. |
| U5 | Display rounding: prices 4 dp, yields 4 dp in percent, spreads 2 dp in bp, money 0 dp. The downloaded JSON keeps the engine's full precision. | Rounding happens only at presentation. |
| U6 | Windows support means the adapter accepts an explicit `.exe` path and the engine source avoids POSIX-only headers. Neither was built or run on Windows here. | No Windows machine was available. |

## Scope

| # | Assumption | Why |
|---|---|---|
| X1 | No extension (bootstrapping, SEBI day count, floating-rate notes, key-rate risk, continuous demand model, dashboard, CSV) is implemented. | The prompt gates extensions behind every baseline check, and the Docker check against the real base image is still open. |
