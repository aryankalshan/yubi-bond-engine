#
#   docker build -t bondengine . && docker run --rm bondengine      # build and run every sample
#   docker build --target verify .                                  # unit, CLI and QuantLib tests
#   docker compose up --build                                      # browser dashboard
#
# Base bytes and the complete Ubuntu archive are frozen. See docker/README.md.
FROM ubuntu:24.04@sha256:168a88cc61bdd95c8f871e3903d4e0a525e340c2b28a70dadd6d1503ecc7c391 AS base
# The minimal Ubuntu image has no CA bundle. Bootstrap public roots from a
# checksum-verified official package, without disabling TLS or APT signatures.
ADD --checksum=sha256:6feae1120bdccd6ed2c8895b965f83868e6d9bbe02ea95a37c1546ac86608364 https://snapshot.ubuntu.com/ubuntu/20261210T000000Z/pool/main/c/ca-certificates/ca-certificates_20261130ubuntu0.24.04.1_all.deb /tmp/ca-certificates.deb
RUN mkdir -p /etc/ssl/certs /tmp/ca-roots \
 && dpkg-deb -x /tmp/ca-certificates.deb /tmp/ca-roots \
 && cat /tmp/ca-roots/usr/share/ca-certificates/mozilla/*.crt > /etc/ssl/certs/ca-certificates.crt \
 && rm -rf /tmp/ca-roots /tmp/ca-certificates.deb
COPY docker/ubuntu.sources /etc/apt/sources.list.d/ubuntu.sources
COPY docker/apt.conf /etc/apt/apt.conf.d/99bondengine-snapshot

FROM base AS toolchain
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      "g++-13=13.3.0-6ubuntu2~24.04.1" "libc6-dev=2.39-0ubuntu8.13" \
      "cmake=3.28.3-1build7" "ninja-build=1.11.1-2" \
 && rm -rf /var/lib/apt/lists/*

FROM toolchain AS build
WORKDIR /app
COPY CMakeLists.txt ./
COPY src ./src
RUN cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=g++-13 -DBUILD_TESTING=OFF \
 && cmake --build build --parallel 4

# Not part of the default image: built only with --target verify.
FROM toolchain AS verify
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      "python3=3.12.3-0ubuntu2.1" "python3-pip=24.0+dfsg-1ubuntu1.3" \
      "ca-certificates=20261130ubuntu0.24.04.1" \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY tests/requirements.txt tests/requirements.txt
RUN pip3 install --break-system-packages --no-cache-dir --require-hashes --only-binary=:all: -r tests/requirements.txt
COPY . .
RUN cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=g++-13 \
 && cmake --build build --parallel 4 \
 && ./build/unit_tests \
 && BONDENGINE=/app/build/bondengine python3 -m unittest discover -s tests/cli \
 && BONDENGINE=/app/build/bondengine python3 -m unittest discover -s tests/oracle \
 && BONDENGINE=/app/build/bondengine python3 -m unittest discover -s tests/dashboard -p "test_*.py" \
 && python3 -m unittest discover -s tests/scripts

FROM base AS cli
WORKDIR /app
COPY --from=build /app/build/bondengine /usr/local/bin/bondengine
COPY examples ./examples
ENTRYPOINT ["bondengine"]
CMD ["demo", "--data", "/app/examples", "--out", "/tmp/out"]

# Optional browser workspace over the same compiled C++ engine.
FROM cli AS dashboard
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends "python3=3.12.3-0ubuntu2.1" \
 && rm -rf /var/lib/apt/lists/*
COPY dashboard ./dashboard
ENV PYTHONUNBUFFERED=1
EXPOSE 8050
HEALTHCHECK --interval=30s --timeout=5s --start-period=10s --retries=3 \
  CMD ["python3", "-c", "import json, urllib.request; r = json.load(urllib.request.urlopen('http://127.0.0.1:8050/api/health', timeout=3)); assert r['ok']"]
ENTRYPOINT ["python3", "/app/dashboard/server.py"]
CMD ["--engine", "/usr/local/bin/bondengine", "--data", "/app/examples", "--host", "0.0.0.0", "--port", "8050"]

# Keep an untargeted docker build compatible with the CLI evaluation command.
FROM cli AS runtime
