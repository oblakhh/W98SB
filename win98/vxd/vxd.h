/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 W98SB contributors */
/* vxd.h - W98SB.VXD internals. */
#ifndef W98SB_VXD_H
#define W98SB_VXD_H

#include "vmm.h"
#include "sbcore.h"
#include "direct.h"
#include "version.h"

extern struct w98sb_shm *g_shm;     /* NULL until Device_Init has allocated it */
void log_attach(void);

#endif
