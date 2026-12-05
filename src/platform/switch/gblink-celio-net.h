/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef GBLINK_CELIO_NET_H
#define GBLINK_CELIO_NET_H

#include <stdbool.h>
#include "gblink-celio-types.h"

struct GBA;

/* a Celio session run by the Switch itself (for a ROM in mGBA); op GBL_CELIO_CREATE / _JOIN */
bool gblCelioNetStart(int op, unsigned players, const char* id, unsigned mode, unsigned variant);
void gblCelioNetStop(void);
bool gblCelioNetRunning(void);
void gblCelioNetStatus(GBLCelioStatus*);
/* the emulator side: put the emulated GB-Link on the link port, and feed it once a frame */
void gblCelioNetAttach(struct GBA*);
void gblCelioNetPump(void);
void gblCelioNetRelink(void);
/* a line in sdmc:/switch/GB-Link/celio-log.txt while a session runs */
void gblCelioLog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

#endif
