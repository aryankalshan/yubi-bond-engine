#
#   docker build -t bondengine . && docker run --rm bondengine      # build and run every sample
#   docker build --target verify .                                  # unit, CLI and QuantLib tests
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

FROM ${BASE_IMAGE} AS runtime
WORKDIR /app
COPY --from=build /app/build/bondengine /usr/local/bin/bondengine
COPY examples ./examples
ENTRYPOINT ["bondengine"]
CMD ["demo", "--data", "/app/examples", "--out", "/tmp/out"]
