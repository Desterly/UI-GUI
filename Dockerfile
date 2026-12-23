# syntax=docker/dockerfile:1

# Builds u1-gui for the printer without installing a compiler on this computer. The last stage holds only the
# finished program, so that it can be copied out.

FROM --platform=$BUILDPLATFORM debian:bookworm-slim AS tools
ARG BUILDARCH
ARG TARGETARCH
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential cmake ninja-build ca-certificates binutils \
    $(if [ "$BUILDARCH" != "$TARGETARCH" ] && [ "$TARGETARCH" = arm64 ]; then echo g++-aarch64-linux-gnu; fi) \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src

FROM tools AS build
ARG BUILDARCH
ARG TARGETARCH
COPY CMakeLists.txt ./
COPY cmake/ cmake/
COPY config/ config/
COPY src/ src/
RUN set -eu; \
    if [ "$BUILDARCH" != "$TARGETARCH" ]; then \
        test "$TARGETARCH" = arm64; \
        set -- -DCMAKE_TOOLCHAIN_FILE=/src/cmake/aarch64-linux-gnu.cmake; \
    fi; \
    cmake -S /src -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DU1_GUI_STATIC=ON "$@"; \
    cmake --build /build --target u1-gui; \
    mkdir /artifact; \
    if [ "$BUILDARCH" = "$TARGETARCH" ]; then \
        strip /build/u1-gui -o /artifact/u1-gui; \
    else \
        aarch64-linux-gnu-strip /build/u1-gui -o /artifact/u1-gui; \
    fi

FROM scratch AS artifact
COPY --from=build /artifact/u1-gui /u1-gui
