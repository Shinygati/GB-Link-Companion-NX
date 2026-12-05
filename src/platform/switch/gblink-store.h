/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef GBLINK_STORE_H
#define GBLINK_STORE_H

#include "gblink-wire.h"

enum { GBL_HASH = 32, GBL_PATH = 256 };
#define GBL_ROOT "sdmc:/switch/GB-Link"

struct GBLSession {
	uint32_t serial, type;
	uint8_t header[GBL_HEADER];
	uint8_t base[GBL_HASH], save[GBL_HASH];
	uint8_t before[GBL_HASH], after[GBL_HASH];
};

struct GBLStore {
	char directory[GBL_PATH];
	struct GBLSession session;
};

bool gblStorage(void);
bool gblStoreOpen(struct GBLStore*, const char* rom, uint8_t header[GBL_HEADER]);
bool gblSaveSession(struct GBLStore*, struct GBLSession);
bool gblReadSnapshot(const struct GBLStore*, const uint8_t hash[GBL_HASH], void*, size_t);
bool gblSnapshot(const struct GBLStore*, const void*, size_t, uint8_t hash[GBL_HASH]);
bool gblPending(const struct GBLSession*);
bool gblAccepts(const struct GBLSession*, const uint8_t hash[GBL_HASH]);
bool gblFlush(void* file);
#endif
