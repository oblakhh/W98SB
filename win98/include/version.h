/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * version.h - the release version of W98SB, the one place it is kept
 * (docs/build.md "The version"). W98SB.VXD's DDB takes MAJOR and MINOR,
 * the VxD's and the helper's logs print W98SB_VERSION_STR.
 * tools/check_version.py (make test) checks that the user documents and
 * the INF name the same version.
 *
 * This is not the interface version of the shared memory between the VxD
 * and the helper: that is W98SB_VERSION in w98sb.h, and changes only when
 * that layout does.
 */
#ifndef W98SB_VERSION_H
#define W98SB_VERSION_H

#define W98SB_NAME_STR      "W98SB"
#define W98SB_VERSION_MAJOR 0
#define W98SB_VERSION_MINOR 5
#define W98SB_VERSION_PATCH 0
#define W98SB_VERSION_STR   "0.5.0"

#endif
