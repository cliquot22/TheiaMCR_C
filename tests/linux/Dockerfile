# Linux test environment for TheiaMCR_C (GCC + clang/libFuzzer).  Used by tests/run_all_tests.py --linux.
#   docker build -t theiamcr-c-tests tests/linux
FROM ubuntu:24.04
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        cmake make g++ clang libclang-rt-18-dev ca-certificates \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /work
