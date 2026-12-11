#
#   docker build -t bondengine . && docker run --rm bondengine      # build and run every sample
#   docker build --target verify .                                  # unit, CLI and QuantLib tests
#   docker compose up --build                                      # browser dashboard
#
# Pin the base image by digest before submitting if you can resolve one:
#   docker build --build-arg BASE_IMAGE=ubuntu@sha256:<digest> -t bondengine .
ARG BASE_IMAGE=ubuntu:24.04

FROM ${BASE_IMAGE} AS toolchain
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      "g++-13=13.3.0-*" libc6-dev "cmake=3.28.3-*" "ninja-build=1.11.1-*" \
 && rm -rf /var/lib/apt/lists/*

FROM toolchain AS build
WORKDIR /app
COPY CMakeLists.txt ./
COPY src ./src
RUN cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=g++-13 -DBUILD_TESTING=OFF \
 && cmake --build build

# Not part of the default image: built only with --target verify.
FROM toolchain AS verify
RUN apt-get update \
 && apt-get install -y --no-install-recommends python3 python3-pip ca-certificates \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY tests/requirements.txt tests/requirements.txt
RUN pip3 install --break-system-packages --no-cache-dir -r tests/requirements.txt
COPY . .
RUN cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=g++-13 \
 && cmake --build build \
 && ./build/unit_tests \
 && BONDENGINE=/app/build/bondengine python3 -m unittest discover -s tests/cli \
 && BONDENGINE=/app/build/bondengine python3 -m unittest discover -s tests/oracle \
 && BONDENGINE=/app/build/bondengine python3 -m unittest discover -s tests/dashboard -p "test_*.py"

FROM ${BASE_IMAGE} AS cli
WORKDIR /app
COPY --from=build /app/build/bondengine /usr/local/bin/bondengine
COPY examples ./examples
ENTRYPOINT ["bondengine"]
CMD ["demo", "--data", "/app/examples", "--out", "/tmp/out"]

# Optional browser workspace over the same compiled C++ engine.
FROM cli AS dashboard
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends python3 \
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
