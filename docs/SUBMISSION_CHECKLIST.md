# Submission checklist

Source: the supplied four-page official IIT Delhi/Yubi assignment brief, reviewed
11 December 2026. This checklist does not submit the project, grant reviewer access,
or declare the branch frozen.

The reviewed fixes from `edge-case-hardening` are now integrated into `main`.
The prepared tag and refreshed handoff select the implementation below.
[PROJECT_REVIEW.md](PROJECT_REVIEW.md) records the verification evidence.

## Prepared repository

- Candidate: **Aryan**.
- Institution: **Indian Institute of Technology Delhi**.
- Roll number: **2023MT10693**.
- Problem: **1 - High-Precision Bond Pricing Engine**.
- Repository: https://github.com/aryankalshan/yubi-bond-engine.
- Prepared, tested implementation: `c7ff896e8062ee9eadb59aaa159458410e8031db`.
- Prepared tag: `submission-2023MT10693`.
- This revision has not been submitted or formally frozen. A documentation-only
  follow-up records its SHA; it does not change the tested code or build inputs.
- `README.md`, `SUBMISSION.md`, `Dockerfile`, `src/`, and `tests/` are present.
- `SUBMISSION.md` includes all eight specified sections and is below 800 words.
- The mandatory AI audit names the known tools and explains generated bugs and fixes.
- Financial benchmark data and environment assumptions are in `docs/BENCHMARKS.md`.
- Dependency locks and their verification model are documented in `docker/README.md`.
- Automated tests cover invariants, edge cases, partial failures, and input mutations.
- All 101 tests passed on Windows and Linux, plus 17 browser checks. Sanitizers
  passed 51 unit and 20 CLI tests. The new handoff includes both validation records;
  its manifest identifies the exact code and documentation commits.

Evaluation command (builds and runs the sample data, then exits):

```sh
docker compose --profile evaluation run --build --rm evaluation
```

Dashboard command:

```sh
docker compose up --build
```

## Steps for the candidate before formal submission

1. Confirm the calendar date with the assigned campus coordinator. The PDF states
   **Sunday, 5:00 PM IST**, but does not provide a calendar date.
2. Obtain the designated GitHub reviewer usernames and grant them repository access,
   or deliberately choose a public repository. The current repository is private.
3. Use the prepared implementation SHA above as the evaluation checkout and the
   refreshed report from `main` or the handoff. The final report is a separate
   documentation-only follow-up because a commit cannot contain its own hash.
   The handoff source ZIP includes that final report and byte-identical code/build
   inputs. If you change implementation/build inputs again, retest and select a
   new target.
4. Send the coordinator the candidate name, roll number, problem identifier/title,
   accessible repository URL, and exact frozen SHA before the cutoff.
5. Do not push further commits to the submitted branch after the cutoff. No formal
   submission or branch freeze has been performed by this preparation work.

The brief does not request a video, slide deck, public deployment, or registry image.

## Live technical defense

Be ready to explain the actual implementation, its trade-offs, and changes under new
constraints. The defense contributes 20% of the evaluation; correctness/invariants
are 35%, engineering rigor 25%, and quantitative performance 20%.
Use [DEFENSE_GUIDE.md](DEFENSE_GUIDE.md) for implementation-specific questions and
answers, then follow the source paths below.

Trace these paths in the code before the defense:

- `src/core/schedule.cpp`: accrual boundaries, payment rolls, and stubs.
- `src/core/daycount.cpp`: day-count conventions and month-end cases.
- `src/core/valuation.cpp`: settlement entitlement, yield/curve pricing, inverse solvers, and risk.
- `src/core/portfolio.cpp`: prepared flows, worker slots, and ordered aggregation.
- `src/core/demand.cpp`: demand levels, tied allocations, elasticity, and clearing.
- `src/io/load.cpp`: input validation and per-item failure handling.
- `dashboard/server.py`: validated arguments, subprocess calls, diagnostics, and HTTP.

Keep benchmark measurements separate from projections. The documented 10x matrix
growth is a space/compute estimate, not a measured stress result.
