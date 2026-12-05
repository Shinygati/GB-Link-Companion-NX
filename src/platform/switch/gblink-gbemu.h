/* SPDX-License-Identifier: GPL-3.0-only
 * An emulated GB-Link on mGBA's GB link port (see gblink-gbemu.c).
 */
#ifndef GBLINK_GBEMU_H
#define GBLINK_GBEMU_H

#include <stdbool.h>
#include <stddef.h>

struct GB;

/* the scripts' serial stream (struct GBLJsLink send/receive) */
bool gblGbEmuSend(void* context, const void* data, size_t size);
int gblGbEmuReceive(void* context, void* out, size_t max, unsigned ms);
void gblGbEmuClear(void);

/* mGBA's side, from the emulation thread */
void gblGbEmuAttach(struct GB*);
void gblGbEmuDetach(struct GB*);
void gblGbEmuReschedule(void);

#endif
