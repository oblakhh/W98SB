#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
#
# source_archive.sh LABEL - dist/w98sb-LABEL-source.tar.gz: the committed
# tree of HEAD (git archive), the folder w98sb-LABEL/ inside. The release
# workflow publishes it next to the kit; it is the complete source of the
# binaries, Nuked OPL3 and SoX's ADPCM codec included (the kit's
# NUKEDOPL.TXT and SOXADPCM.TXT name it).
set -eu
cd "$(dirname "$0")/.."
LABEL=${1:?usage: source_archive.sh LABEL}
mkdir -p dist
git archive --format=tar.gz --prefix="w98sb-$LABEL/" -o "dist/w98sb-$LABEL-source.tar.gz" HEAD
ls -l "dist/w98sb-$LABEL-source.tar.gz"
