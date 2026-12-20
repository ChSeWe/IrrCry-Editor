# Pinned legacy build environment for the CUDA SM30 compatibility backend.
# CUDA 10.1.243 can emit compute_30/sm_30 code; this port uses only
# CUDA 10.1 runtime and CUDA/OpenGL interop APIs.
#
# Base image supplies user-space toolkit only; it does not replace the host
# kernel driver. The host needs driver >= 418.39 for CUDA 10.1 execution.
FROM nvidia/cuda:10.1-devel-ubuntu18.04

RUN nvcc --version | grep -q "release 10.1," \
 && nvcc --version

RUN apt-get update -qq && apt-get install -y --no-install-recommends \
        python3 python3-pip ninja-build \
    && rm -rf /var/lib/apt/lists/* \
 && pip3 install --quiet "cmake>=3.21"

WORKDIR /workspace
COPY . /workspace/ports/cuda-compat

RUN cmake -S ports/cuda-compat -B build \
        -DCMAKE_BUILD_TYPE=Release \
        -DDLSS5VK_BUILD_CUDA_SM30=ON \
        -DDLSS5VK_BUILD_TESTS=ON \
 && cmake --build build --parallel "$(nproc)"

CMD ["bash", "-c", "ctest --test-dir build --output-on-failure -L host -L audit"]
