#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
#
# docker-build.sh [COMMAND...] - the build in the container of docker/Dockerfile
# on your own machine (docs/build.md "The build container"), with the checkout mounted at /work
# and your uid, so everything lands in build/ of this checkout and is yours.
#
#   tools/docker-build.sh                 # tools/build_all.sh: make, make test, make kit
#   tools/docker-build.sh make clean      # any other command in the container
#
# Uses docker, or podman when docker is missing ($DOCKER overrides). The image
# is built (or brought up to date) first: $IMAGE, default w98sb-build. On a
# non-x86-64 host the image needs --platform linux/amd64 (Open Watcom's
# binl64 tools are x86-64 binaries): set PLATFORM=linux/amd64. CI builds the
# same image with docker/build-push-action (.github/workflows/ci.yaml).
set -eu
cd "$(dirname "$0")/.."
DOCKER=${DOCKER:-$(command -v docker || command -v podman || true)}
[ -n "$DOCKER" ] || { echo "docker-build.sh: neither docker nor podman found" >&2; exit 2; }
IMAGE=${IMAGE:-w98sb-build}
PLAT=${PLATFORM:+--platform $PLATFORM}
# shellcheck disable=SC2086
"$DOCKER" build $PLAT -t "$IMAGE" -f docker/Dockerfile docker/
USERNS=
case "$(basename "$DOCKER")" in podman*) USERNS=--userns=keep-id ;; esac
[ $# -gt 0 ] || set -- tools/build_all.sh
# shellcheck disable=SC2086
exec "$DOCKER" run --rm $PLAT $USERNS -u "$(id -u):$(id -g)" -e HOME=/tmp -e W98SB_BUILD \
    -v "$PWD:/work" -w /work "$IMAGE" "$@"
