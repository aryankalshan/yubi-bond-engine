# Pre-submission patch review

Reviewed on 12 December 2026 against `b621015`, using the supplied
`yubi-fixes-before-submission.patch` and `CHANGES_BEFORE_SUBMISSION.md` as proposals.
Their reported results were not substituted for local verification.
This records the input-fix snapshot. The later [startup review](STARTUP_REVIEW.md)
identifies the current prepared implementation and container timing.

## Decisions

| Finding | Review and correction |
|---|---|
| Ambiguous numeric input | Confirmed: removing all commas and spaces changed `101,25` into 10125. Accept Western/Indian digit grouping; reject decimal commas, malformed grouping, internal whitespace and underscores before the engine runs. Browser checks also verify accepted grouping reaches the engine unchanged. |
| File encoding | Accept one leading UTF-8 BOM in C++ file loading. Reject UTF-16/32, with and without BOMs, using `INVALID_ENCODING` and a UTF-8 conversion hint. |
| Adapter encoding gap | The proposed patch changed only the C++ reader. The dashboard's bond index and metadata reader also need `utf-8-sig`; otherwise BOM files disappear from the selector. Added an end-to-end adapter regression with BOM-prefixed data files. Unsupported metadata encodings no longer raise an uncaught decode error. |
| CMake script order | Choose Ninja only for a new cache; preserve the existing generator. Check verify/evaluate in both orders and the dashboard launcher. |
| Prepared tag/report | Select the final documentation commit for the tag and handoff, so checking out the tag includes the refreshed report. The report cites the separately tested implementation; the final commit has identical code/build inputs. |
| Repository visibility | GitHub reports the repository is public on 12 December; update current instructions. Historical validation records retain the visibility observed when those runs occurred. |
| Candidate name | Keep Aryan, as explicitly confirmed by the candidate. |
| Commit attribution | Apply the file changes without importing the supplied commit's AI co-author/session trailers. Retain the assignment's AI-use disclosure. |

## Validation

Tested implementation for this review: `b5d891e05b99ef5f5b7d79d66fc8523c4a3a2098`. At this step the
prepared tag selected its documentation-only successor on `main`, including this
review and the refreshed `SUBMISSION.md`. Its resolved SHA is the submission SHA
and appears in the handoff manifest and draft message.

See [patch-validation.json](patch-validation.json) for the local validation record.
The Linux and Windows suites contain 101 test functions: 51 C++ unit, 20 CLI,
12 QuantLib, 14 adapter and 4 benchmark-runner tests. Encoding/grouping regression
cases extend existing tests; the Chrome walkthrough retains 17 reported checks.
Logs and screenshots are under ignored `out/submission-fixes-*`.

The final handoff additionally records an evaluation run from a fresh extraction
of its source ZIP, checksums, exact implementation/final-report SHAs, and the
candidate's unsent submission-message draft. No coordinator message is sent.

## Remaining observations assessed

- Scenario shocks already have a numeric limit of ±100,000 bp. That deliberately
  broad stress domain is not an economic plausibility check; a huge finite result
  can be complete. This distinction is now explicit in `ASSUMPTIONS.md`.
- Ex-coupon days must be shorter than every coupon period, including short stubs.
  The existing rejection is an explicit unsupported-terms policy, now documented.
- Dashboard yield inputs are labeled percent: `0.075` means 0.075%, while the CLI
  accepts decimal yields. No undocumented heuristic rescales small inputs.
- Existing author emails in Git history are unchanged. No history rewrite or
  removal of earlier authorship is performed.

The original review's fresh-clone timings, extra random seeds and 3,000-mutation
claim remain claims in the supplied notes. The linked record reports only runs
performed in this workspace. No new cold-download performance guarantee is made.
