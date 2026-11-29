#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
#
# build_all.sh - the whole build: make, make test, make kit (docs/build.md).
# Runs natively and in the build container (docs/build.md "The build container"), where CI
# starts it as the checkout's owner (--user) with the checkout mounted at /work.
set -eu
cd "$(dirname "$0")/.."
make
make test
make kit
