# Requirement → evidence

| ID | Where it is demonstrated (demo output) | Automated check |
|---|---|---|
| F1 term sheets, validation | `01-four-instruments`, `07-invalid-bonds` | `invalid_terms`, `test_mixed_validity_keeps_good_results` |
| F2 calendar, schedule | `03-edge-schedules` | `roll_rules`, `end_of_month_schedule_across_leap_february`, `short_and_long_stubs`, `coupon_and_redemption_roll_independently`, oracle `test_business_day_rolls` |
| F3 day count, entitlement | `04-pending-payment`, `05-ex-coupon` | `day_count_fixtures`, `pending_payment_after_accrual_boundary`, `ex_coupon_entitlement_and_negative_accrued`, oracle `test_day_counts`, `test_accrued_all_day_counts_and_stubs`, `test_ex_coupon` |
| F4 snapshots, curves | `06b-negative-rate-curve` | `log_linear_interpolation_and_coverage`, `test_curve_rejections`, `test_missing_horizon_is_named`, `test_spot_and_discount_factor_curves_agree` |
| F5 price explanation | `02-price-trace` | `hand_calculated_reference_bond`, `test_reported_present_values_reconcile`, oracle `test_cashflows_and_curve_prices` |
| F6 yields, spreads, risk | `06-negative-yield-and-spread` | `yield_and_spread_round_trips`, `no_admissible_inverse_is_a_status`, `yield_risk_matches_bump_and_reprice`, oracle yield and z-spread tests |
| F7 demand, auction | `08-demand`, `09-demand` | `tied_cutoff_is_pro_rata`, `flat_and_undefined_elasticity`, `random_books_keep_invariants` |
| F8 portfolio, shocks | `10-portfolio`, `12-portfolio-mixed` | `zero_shock_reproduces_base_and_totals_reconcile`, `failed_positions_are_isolated`, oracle `test_scenario_shocks` |
| F9 evaluation interface | `demo`, `14-benchmark`; optional dashboard | `test_demo_runs_end_to_end`, `tests/dashboard/test_server.py`, `tests/dashboard/browser_check.py` |
| N1 determinism | `10` vs `11` byte comparison | `results_do_not_depend_on_worker_count`, `test_repeated_runs_and_worker_counts_are_byte_identical` |
| N2 accuracy | residuals in `implied` blocks | 1e-9 round trips, 1e-8 oracle tolerance |
| N3 throughput | `docs/BENCHMARKS.md` | `bondengine bench`, `scripts/benchmark.py` |
| N4 robustness | `07`, `12` | `test_random_mutations_never_crash`, sanitizer build (`-DBOND_SANITIZE=ON`) |
| N5 reproducibility, time | `docs/BENCHMARKS.md` | `scripts/evaluate.sh` timed on a clean clone |
| N6 traceability | reports carry ids, dates, snapshot, scenario and units | this table |

The [full project review](PROJECT_REVIEW.md) records the current branch's additional
calendar, helper-validation, HTTP, UTF-8 and benchmark portability regressions.
Historical benchmark and prepared-submission evidence remains labeled separately.

## Tolerances (fixed before the comparisons were run)

| Quantity | Tolerance |
|---|---|
| Price vs QuantLib | 1e-8 per 100 face |
| YTM / Z-spread round-trip price residual | max(1e-9, 1e-11 × price) per 100 face |
| Accrued interest, cash-flow amounts | 1e-9 per 100 face |
| Day-count fractions | 1e-12 |
| Modified duration, convexity vs QuantLib | 1e-7 relative |
| Duration vs central difference (h = 1e-5) | 1e-7 |
| Convexity vs central difference | 1e-3 (limited by cancellation in the second difference) |
