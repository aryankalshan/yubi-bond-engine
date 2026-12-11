# Reproducible container dependencies

The Docker build pins the Ubuntu 24.04 base manifest by SHA-256 and reads packages
only from Canonical's immutable `20261210T000000Z` archive snapshot. Direct package
versions are exact; transitive packages resolve from that same frozen, signed
archive. There is no live-mirror fallback. APT index failures fail the build.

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
