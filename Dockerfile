# Stonefish 1.6 with a headless demo of the functions presented in
# "Stonefish: Supporting Machine Learning Research in Marine Robotics" (ICRA 2025, arXiv 2502.11887).
#
#   docker build -t stonefish .                      # the library as it is
#   docker build --build-arg FIXES=1 -t stonefish:fixes .   # with docker/patches/0*.patch, FIXES=2: with all patches
#   docker run --rm stonefish                        # CPU only: Mesa llvmpipe renders OpenGL 4.5 in Xvfb
#   docker run --rm --gpus all -e NVIDIA_DRIVER_CAPABILITIES=all -e RENDERER=gpu stonefish
#   docker run --rm -v "$PWD/out:/out" -e OUT_DIR=/out stonefish   # keep images and raw data ("out" must be writable)
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get -o Acquire::Retries=5 update \
    && apt-get -o Acquire::Retries=5 install -y --no-install-recommends \
        build-essential cmake patch libfreetype6-dev libglm-dev libsdl2-dev libgl-dev libegl1 \
    && rm -rf /var/lib/apt/lists/*
RUN apt-get -o Acquire::Retries=5 update \
    && apt-get -o Acquire::Retries=5 install -y --no-install-recommends \
        libgl1-mesa-dri libglx-mesa0 libegl-mesa0 xvfb xauth \
        python3-numpy python3-scipy python3-matplotlib \
    && rm -rf /var/lib/apt/lists/*

ARG JOBS=2
# 0: unmodified library. 1: with the patches 01 (drag) and 02 (water surface in Mesa). 2: with the "extra" ones too.
ARG FIXES=0
WORKDIR /opt/stonefish
COPY CMakeLists.txt StonefishConfig.cmake stonefish.pc.in version.h.in ./
COPY 3rdparty 3rdparty
COPY Library Library
COPY docker/patches docker/patches
RUN if [ "${FIXES}" -ge 1 ]; then for p in docker/patches/0*.patch; do patch -p1 < "$p" || exit 1; done; fi \
    && if [ "${FIXES}" -ge 2 ]; then for p in docker/patches/extra-*.patch; do patch -p1 < "$p" || exit 1; done; fi
RUN cmake -S /opt/stonefish -B /tmp/build -DCMAKE_BUILD_TYPE=Release \
    && cmake --build /tmp/build -j "${JOBS}" \
    && cmake --install /tmp/build \
    && ldconfig \
    && rm -rf /tmp/build
COPY Tests Tests
COPY docker docker
RUN cmake -S /opt/stonefish/docker/demo -B /tmp/demo \
    && cmake --build /tmp/demo -j "${JOBS}" \
    && cmake --install /tmp/demo \
    && rm -rf /tmp/demo

USER ubuntu
CMD ["bash", "docker/demo/run_demo.bash"]
