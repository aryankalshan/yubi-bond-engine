# Full project review

Reviewed on 11 December 2026 on `edge-case-hardening`, following the first
[edge-case pass](EDGE_CASE_REVIEW.md). This is a review of the working branch;
the existing submission tag, `main`, and handoff ZIP still identify the older
prepared revision and do not contain these changes.

## Findings corrected

| Area | Finding and correction |
|---|---|
| Calendar coverage | Modified Following on 31 January 2026 incorrectly consulted February outside a January-only calendar before reversing to 30 January. Modified Preceding had the corresponding February-start problem. Reverse immediately when the month changes, without requiring irrelevant out-of-month calendar coverage. Ordinary Following/Preceding and invalid starting dates still enforce coverage. |
| Verification CLI | `daycount` and `adjust` could emit an unfinished JSON object when a later case was invalid. Incorrect field types could also be silently accepted, and a huge frequency reached an unchecked floating-point-to-integer cast. Validate shapes, keys, types, whole-number frequency bounds and strictly increasing reference dates; compute all results before writing output. |
| CLI options | Misspelled `--timings` and `--reference` values silently behaved as `off`. Require exactly `on` or `off`, with a usage diagnostic otherwise. |
| HTTP media type | Prefix matching accepted `application/json-extra` and rejected valid `Application/JSON`. Compare the complete media type case-insensitively, independently of parameters. |
| Windows JSON encoding | Subprocess text decoding inherited the Windows ANSI code page. Explicitly decode the engine's JSON as UTF-8; a real engine response containing Chinese text, an accent and an emoji is covered by regression. |
| Benchmark portability | `os.sched_getaffinity` and `os.wait4` are unavailable on Windows. Use a CPU-count fallback and normal process waiting; mark unavailable peak RSS as JSON `null`. Normalize macOS RSS bytes and Linux RSS KiB to MiB. Cap requested benchmark workers at the CLI limit of 256. |
| Windows API test harness | The expanded access logs filled an undrained subprocess pipe on Windows and blocked the test server. Capture to a temporary file instead, preserve startup diagnostics, and always close HTTP connections on request errors. |
| Repository hygiene | Explicitly ignore virtual environments and environment secrets. Enforce LF checkout for executable Python and shell scripts. No credentials or generated binaries are included in the changes. |

The calendar, partial-output, on/off-option and media-type regressions were first
observed failing before their fixes. The Windows UTF-8 test exercises the actual
engine rather than only a mocked response.

## Validation

The validation record is [project-review-validation.json](project-review-validation.json).
Test counts refer to test functions, many containing additional fixtures or loops.

- Linux Docker verification: 51 C++ unit, 20 CLI, 12 QuantLib, 14 dashboard/adapter
  and 4 benchmark-runner tests, **101 total**.
- Fresh native Windows GCC build: the same suites, with Python 3.13 and QuantLib
  1.44. The native compiler logs contain no warnings.
- Chrome walkthrough: all 17 desktop/mobile checks, including all three views,
  keyboard navigation, downloads, stale results, errors and partial results.
- AddressSanitizer and UndefinedBehaviorSanitizer: 51 unit and 20 CLI tests passed,
  including 400 input mutations with seed 20261214. No sanitizer errors were reported.
- The exact one-command Compose evaluation built and completed every sample
  workflow, with container networking disabled, in **23.474 seconds**. Dependencies
  were already cached; this is not a fresh-download timing claim.
- The native Windows demo benchmark completed all compute and end-to-end runs.
  Its unavailable OS peak-RSS measurement is explicitly `null`. It ran alongside
  other review work and is a portability smoke check, not a performance baseline.
- Tracked JSON parsing, Python syntax, JavaScript syntax, relative Markdown links,
  Compose configuration, Git author identity, repository privacy and saved
  submission references were checked. No credential signatures were found by the
  local pattern scan; this is not an exhaustive security audit.

Detailed local logs and screenshots are under ignored `out/project-review-*`.
New regression tests run through both `scripts/verify.sh` and the Docker `verify`
target. QuantLib remains a test dependency; no runtime libraries were added.

## Assignment and submission state

Candidate details remain **Aryan, IIT Delhi, 2023MT10693**, Problem 1. The private
repository is `aryankalshan/yubi-bond-engine`. `SUBMISSION.md` remains within the
800-word limit, retains the required eight sections and AI-use audit, and refers
to the original prepared implementation. Its historical target and benchmarks
must not be read as evidence for this newer branch.

No submission was sent and no reviewers were added. The saved references remain:

- `main`: `6b8a294bfc7420aef31bbeb888897d9551dc4c4f`
- `submission-2023MT10693`: `5a939e6c9e528480485cb09d3b210ea8c508b9ed`

Before submitting this branch, choose the updated target revision, update the
short report and handoff to match it, and grant the assigned reviewers access.
The actual calendar date of the assignment cutoff and reviewer usernames have
not been provided. A frozen submission reference must not be moved after the
cutoff. No AI co-author or contributor identity is added to the review commit;
the assignment's required AI-use disclosure remains in the report.

## Limits

The original cold-build timing and stress-performance figures remain historical
measurements. This review does not claim a new cold-download guarantee or a new
stress-performance baseline. Pinned packages can still download slowly, as noted
in the first edge-case review. macOS benchmark behavior is tested with simulated
OS resource units, not a physical macOS run. The original prepared handoff was
not regenerated, and a previously running local server may still use its earlier
binary. The tests cover the documented contracts, not every possible input.
