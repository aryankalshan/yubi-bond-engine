# Reproducible container dependencies

The Docker build pins the Ubuntu 24.04 base manifest by SHA-256 and reads packages
only from Canonical's immutable `20261210T000000Z` archive snapshot. Direct package
versions are exact; transitive packages resolve from that same frozen, signed
archive. There is no live-mirror fallback. APT index failures fail the build.

Production builds read only the `main` indexes and install GCC plus libc headers;
they do not download CMake or Ninja. The verification toolchain fetches Ninja 1.11.1
directly from the same snapshot with its explicit SHA-256 checksum and installs
pinned CMake. The optional `verify` target enables Universe from
`ubuntu-test.sources` for pip and its test-only dependencies.

`install-packages.sh` resolves dependencies through APT's signed indexes, then
uses the recorded SHA-256 values to fetch six archives concurrently, largest
first. Unknown hashes or download failures stop the build. Installation uses
`--no-download`, so a missing archive cannot silently fall back to serial network
access. TLS and signature validation remain enabled.

The minimal base has no public CA bundle. Docker downloads the official
`ca-certificates_20261130ubuntu0.24.04.1_all.deb` with a fixed SHA-256 checksum and
extracts its public roots. TLS certificate validation and APT signature/package-hash
verification remain enabled. The historical snapshot's Release-file expiry is
ignored because it is intentionally frozen; its signature remains mandatory.

| Dependency | Exact version |
|---|---|
| Ubuntu base manifest | `sha256:168a88cc61bdd95c8f871e3903d4e0a525e340c2b28a70dadd6d1503ecc7c391` |
| GCC C++ compiler | `13.3.0-6ubuntu2~24.04.1` |
| libc development headers | `2.39-0ubuntu8.13` |
| CMake | `3.28.3-1build7` |
| Ninja | `1.11.1-2` |
| Python | `3.12.3-0ubuntu2.1` |
| pip | `24.0+dfsg-1ubuntu1.3` |
| CA certificates | `20261130ubuntu0.24.04.1` |
| QuantLib test oracle | `1.44`, wheel hashes in `tests/requirements.txt` |
| Playwright test client | `1.66.0`, wheel hashes in `tests/browser-requirements.txt` |
| Greenlet test dependency | `3.5.6`, same hash lock |

The C++ engine has no third-party C++ libraries. The dashboard has no pip/npm runtime
dependencies. Oracle installation uses `--require-hashes --only-binary=:all:`.
The optional browser suite accepts Chrome using `--chrome`; the browser version is
recorded with the validation evidence.

The packaged container toolchain targets **Linux/amd64**; Compose selects that
platform explicitly. For standalone builds on another host architecture, pass
`--platform linux/amd64` (Docker emulation may be slower). Native C++ builds keep
their existing host compiler path.

The production `build-engine.sh` driver reads the source lists and fast-build
exclusions from CMakeLists.txt, groups sources in batches of four, and invokes the
pinned compiler with at most six concurrent jobs. It needs no CMake/Ninja executable.
Pricing, risk, solvers and portfolio calculations remain at `-O2`; command/reporting
uses `-O1`. Floating-point contraction stays disabled and fast-math remains off.
The verification target uses CMake with `BOND_FAST_BUILD` and four workers. Native
builds retain the original separate translation units and `-O2`; enable the fast
option explicitly if desired. Production/CMake demo output equality is checked.

Install the optional browser client with:

```sh
python -m pip install --require-hashes --only-binary=:all: -r tests/browser-requirements.txt
```

Updating a digest, snapshot, version, or hash requires rebuilding runtime targets
and rerunning verification. Host hardware and registry/network latency still affect
wall-clock startup. This is dependency reproducibility, not a claim of identical
image metadata or floating-point output across architectures.

Sources: [Ubuntu Snapshot Service](https://snapshot.ubuntu.com/),
[pip hash checking](https://pip.pypa.io/en/stable/topics/secure-installs/).
