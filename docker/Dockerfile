# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
#
# The build environment of W98SB (docs/build.md "The build container"): gcc, make, python3 (host
# tests, lefix.py, check_version.py), MinGW-w64 (i686-w64-mingw32-gcc:
# W98SBH.EXE, W98RUN.EXE), Open Watcom V2 in /opt/watcom (W98SB.VXD, the DOS
# test programs), zip and git (make kit). Nothing of the repository is copied
# into the image: the checkout is mounted at /work.
#
#   docker build -t w98sb-build -f docker/Dockerfile .
#   docker run --rm -v "$PWD:/work" w98sb-build tools/build_all.sh
#
# Both the base image and the Open Watcom archive are pinned: the base by its
# digest, the archive by its release tag and sha256 (GitHub's published
# digest of the asset). To move to a newer Open Watcom, change OW_TAG and
# OW_SHA256 together.

FROM debian:trixie-20261104-slim@sha256:a72b4433de1cf7d6bae0c4cee74d0547f58601a643b3375f070c51600d63b6b2

ARG OW_TAG=2026-11-01-Build
ARG OW_SHA256=89e90b7544cf3ea4a38124ec4c104a5027f31101405d7115c3f833daa465bb48

RUN apt-get update \
 && apt-get install -y --no-install-recommends \
        make gcc libc6-dev python3 gcc-mingw-w64-i686 \
        zip git ca-certificates curl xz-utils \
 && rm -rf /var/lib/apt/lists/*

# Open Watcom V2 snapshot (the archive unpacks binl64/, binw/, h/, lib386/ ...
# at its top level). Only the x86-64 Linux binaries (binl64) are used.
RUN curl -fsSL -o /tmp/ow.tar.xz \
        "https://github.com/open-watcom/open-watcom-v2/releases/download/${OW_TAG}/ow-snapshot.tar.xz" \
 && echo "${OW_SHA256}  /tmp/ow.tar.xz" | sha256sum -c - \
 && mkdir -p /opt/watcom \
 && tar -xJf /tmp/ow.tar.xz -C /opt/watcom \
 && rm /tmp/ow.tar.xz \
 && test -x /opt/watcom/binl64/wcc386 && test -f /opt/watcom/binw/dos4gw.exe

ENV WATCOM=/opt/watcom
WORKDIR /work
