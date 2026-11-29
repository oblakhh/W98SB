/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/*
 * ownotice.h - the notice the Sybase Open Watcom Public License 1.0, section
 * 2.2(d), asks for "in the code itself": every DOS program built with Open
 * Watcom links its C run-time library. A file-scope array, so the compiler
 * keeps it in the executable (check: strings PROGRAM.EXE | grep "Open Watcom").
 */
#ifndef OWNOTICE_H
#define OWNOTICE_H
const char ow_notice[] =
    "This program contains code of the Open Watcom C run-time library. Its "
    "Source Code is available under the Sybase Open Watcom Public License 1.0 "
    "from https://github.com/open-watcom/open-watcom-v2 .";
#endif
