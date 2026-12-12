# Cold-start optimization

Checked on 12 December 2026. Tested implementation:
`ee25dd2978f091e03858d726e41325bc52e895d6`. The final prepared tag selects its
documentation-only successor on `main`; implementation and build inputs match.

## Measured result

The exact README evaluation command completed from a clean Git export and a new
empty BuildKit builder in **134.616 seconds**, including base-image and package
downloads, compilation, image import, and every sample workflow. Runtime networking
was disabled. Docker Desktop and builder startup were already complete and excluded.

```sh
docker compose --profile evaluation run --build --rm evaluation
```

The preceding largest-first prototype completed in 136.864 seconds. The original
submission-readiness run took 234.966 seconds. These are individual wall-clock
observations on the same host, not a guarantee for every network or machine.
The full conditions, source fingerprint, log hashes and intermediate trial results
are in [startup-validation.json](startup-validation.json).

Host: Intel Core i5-1335U, 12 Docker CPUs, 3,941,216,256 bytes of Docker memory,
Linux/amd64, Ubuntu 24.04, GCC 13.3, CMake 3.28.3, Ninja 1.11.1. The final cold
run had no competing verification build. No local base/layer/package cache was used.

## Changes

- Production APT reads Main only. The 129 kB Ninja package is downloaded directly
  from the immutable snapshot with its SHA-256 checksum; test-only dependencies
  enable Universe in the optional verification target.
- Dependencies are resolved using signed indexes. Six sandboxed download workers
  fetch archives with their expected SHA-256 hashes, largest first. The standard
  APT installer then runs with `--no-download`; missing or invalid downloads fail.
- CMake groups small source files so repeated standard-library parsing is reduced.
  CLI files with private helper/type names remain isolated. Financial calculations
  retain `-O2`; CLI/reporting uses `-O1`. Floating-point contraction remains disabled,
  fast-math remains off, and no pricing formula or tolerance was changed.
- Ninja overlaps independent compilation work using six workers. Verification
  uses four. Compose explicitly selects Linux/amd64 for the pinned toolchain.
  Native builds keep their previous default compilation mode unless fast mode is enabled.

## Correctness and security evidence

- All **101 Linux tests** passed in the final Docker `verify` target: 51 C++ unit,
  20 CLI, 12 QuantLib, 14 adapter, and 4 benchmark-runner tests.
- The production executable is byte-identical to the executable that passed those
  tests: SHA-256 `8480b7668225704cf51fd6acfe589d9dec327657e4da19c7132dcbf88aca0cad`.
- All **17 desktop/mobile Chrome checks** passed against the new production engine.
- The final dashboard image also built and passed readiness and sample-pricing checks.
- The fast configuration passed AddressSanitizer and UndefinedBehaviorSanitizer:
  51 unit tests and 20 CLI tests, including **1,000 mutations, seed 20261216**.
- An intentionally incorrect archive SHA-256 was rejected. The final package
  downloader retained APT's `_apt` network sandbox; TLS, signatures and hash checks
  were not disabled.
- Runtime C++, dashboard, scripts and test sources are unchanged from the earlier
  patch review. The prior **101 Windows tests** remain evidence for that unchanged
  native path; the new container/fast build was verified on Linux/amd64.

## Submission state

The refreshed handoff contains the final report, source ZIP, current and historical
validation records, checksums and an unsent coordinator-message draft. Its manifest
records the final submission/tag SHA and the tested implementation above. The
repository remains public; no AI co-author credit is added. The required AI-use
audit remains in `SUBMISSION.md`. Nothing is submitted to the coordinator.

The earlier readiness report's cold-start warning refers to the previous snapshot.
The new committed implementation is the one verified below three minutes. Preserve
the selected final SHA and do not push post-cutoff changes.
