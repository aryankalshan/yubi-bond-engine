# Technical defense guide

Use these answers to trace and understand the actual implementation. Be ready to
change assumptions live; memorizing an answer is not a substitute for following
its code path.

## 1. Why split the calculation library from the CLI and dashboard?

`src/core/` implements financial operations without file or network I/O. `src/io/`
loads validated contracts; `src/cli/` coordinates and reports them. The Python HTTP
adapter invokes that same executable, so browser and CLI calculations share one
implementation. The trade-off is process-start overhead on each dashboard request.

## 2. How is a single price explained?

Follow terms and calendar through schedule construction, settlement entitlement,
and valuation. Only eligible payments contribute to dirty price. Clean price is
dirty minus accrued interest, stated per 100 original face. The text/JSON reports
expose payment dates, amounts, entitlement, discounting, and present values.
Trace `src/core/schedule.cpp`, `src/core/valuation.cpp`, and `src/cli/analyze.cpp`.

## 3. Why distinguish accrual dates from payment dates?

Contractual accrual periods determine coupon amounts. Calendars roll payment dates.
An accrual period can have finished while its coupon remains unpaid after a holiday
roll. Settlement also changes entitlement around ex-coupon dates; accrued interest
can become negative there. Treating all these dates as identical misprices cash.
Use the pending-payment and ex-coupon demo fixtures to explain the distinction.

## 4. What exactly does the curve interpolate?

`src/core/curve.cpp` interpolates log discount factors between dated pillars, with
discount factor one at the snapshot date. It rejects unsupported extrapolation.
Settlement-relative PV divides payment-date discounting by settlement discounting.
A constant Z-spread adds continuously compounded discounting over the remaining time.
The project does not bootstrap curves from market instruments.

## 5. How does the inverse solver avoid unstable Newton steps?

`solve_exponential_sum` in `src/core/valuation.cpp` solves a log-price residual.
Log-sum-exp avoids overflowing individual price terms. A bracket confines the
unknown; if Newton leaves it, the next step is its midpoint. The solver checks the
final price residual and reports statuses for non-positive prices, unreachable
prices, non-unique solutions, or failure to converge.

## 6. How are duration, convexity, and DV01 checked?

The implementation differentiates the chosen discounting basis. Yield risk and
curve risk are separately labelled. Tests compare risk against bump-and-reprice
calculations and compare matching conventions with QuantLib. DV01 is the price fall
for a positive one-basis-point shift. Explain the units as well as the formula;
portfolio currency risk scales per-100 price risk by face quantity divided by 100.

## 7. Why is output independent of worker count?

`parallel_for` in `src/core/portfolio.cpp` allocates chunks through an atomic index.
Each worker writes distinct position slots. Aggregation is serial and follows the
original input order, so thread scheduling does not reorder floating-point sums.
That guarantee concerns a fixed build/platform. It does not promise identical
floating-point results on different compilers or CPUs.

## 8. What makes scenario valuation faster than repricing everything?

Preparation builds each position's schedule and settlement state once and stores
reduced cash flows: amount, time, pillar index, and interpolation weight. Scenario
valuation shifts curve nodes and spreads, then reuses those values. Compare this
with the reference path that shocks a curve and invokes the general pricer for
each position/scenario pair. The recorded tests compare their numerical output.

## 9. How are auction ties and undersubscription handled?

`demand_ladder` stable-sorts bids by descending price and groups equal prices.
`execute` fills better prices first. At a partially accepted price level, the same
acceptance ratio applies to every bid at that level, giving pro-rata allocations.
An undersubscribed order reports an unfilled amount and no uniform clearing price.
Execution VWAP remains a separately labelled running weighted average.

## 10. What does demand elasticity mean here?

`arc_elasticity` divides the midpoint percentage change in cumulative demand by the
midpoint percentage change in price. Equal prices or absent demand produce explicit
undefined statuses. Averaging halves before adding helps avoid large-quantity
overflow. This is a discrete observed bid-book calculation, not a fitted continuous
demand model or a forecast of future buyer behavior.

## 11. What are the main robustness boundaries?

JSON parsing rejects duplicate/unknown keys and wrong types. The HTTP adapter checks
identifiers, real dates, finite numbers, and allowed filenames and passes an argument
list to `subprocess.run`, without shell interpolation. CLI exit codes distinguish
complete results (0), partial item failures (2), and global input/usage errors (1).
Tests include invalid terms, mixed-validity portfolios, extreme values, and 400
seeded input mutations. These checks do not prove every possible input is safe.

## 12. What breaks first at ten times the stress workload?

The dense position/scenario result matrix uses 32 bytes per pair. At 100 million
pairs it approaches 3 GiB before other state. Aggregate during valuation and retain
per-position detail only when requested; then consider more workers and vectorized
exponentials. The approximately 11-second compute estimate is a projection, not a
new benchmark. Recorded results and machine parameters are in `BENCHMARKS.md`.

## 13. How is the submitted environment reproduced?

The Docker base is digest-pinned. Exact direct packages and all transitive APT
resolution use a fixed, signed Ubuntu snapshot. Python wheels use version/hash
locks. The evaluation Compose profile builds and runs sample data with runtime
networking disabled. Source code accepts supplied input files; bundled examples
are fixtures, not hardcoded pricing answers. Explain the difference between a
cached run, a clean build, and a measured financial benchmark.

## 14. What did AI get wrong, and what evidence supports the fixes?

The recorded audit describes generated issue dates after settlement, a reference
benchmark selecting the wrong currency curve, and dashboard navigation behavior.
Explain each input, failure, cause, correction, and regression check. Separate those
recorded development incidents from the validation performed in this preparation
session. The mandatory tools audit is in `SUBMISSION.md`; GitHub authorship is a
different mechanism and credits the candidate's commits.
