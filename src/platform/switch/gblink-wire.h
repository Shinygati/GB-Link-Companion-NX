/* SPDX-License-Identifier: GPL-3.0-only
 * Protocol adapted from Shinygati/GB-Link-Companion-Android (Wire.java).
 */
#ifndef GBLINK_WIRE_H
#define GBLINK_WIRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { GBL_HEADER = 192, GBL_MAX_SAVE = 131072, GBL_WRITE_BLOCK = 4096 };

struct GBLIO {
	void* context;
	bool (*send)(void*, const void*, size_t);
	int (*receive)(void*, void*, size_t, unsigned timeoutMs);
	uint64_t (*now)(void*);
	void (*sleep)(void*, unsigned ms);
	bool (*progress)(void*, const char*, uint32_t done, uint32_t total);
	void* progressContext; /* passed to progress instead of context when set */
};

struct GBLWire {
	struct GBLIO io;
	const char* error;
	uint8_t rx[4096];
	size_t used;
	unsigned gap;
	uint32_t version; /* the GBA helper's version (CMD_HELLO) */
	bool burstReads;
};

struct GBLCart {
	uint8_t header[GBL_HEADER];
	unsigned type;
	uint32_t romSize;
};

size_t gblSaveSize(unsigned type);
bool gblFirmware(struct GBLWire*, uint8_t version[3]);
bool gblStart(struct GBLWire*, const uint8_t* helper, size_t length);
bool gblRomInfo(struct GBLWire*, struct GBLCart*);
bool gblCart(struct GBLWire*, struct GBLCart*);
bool gblReadSave(struct GBLWire*, unsigned type, uint8_t* dst);
bool gblWriteBlock(struct GBLWire*, unsigned type, uint32_t offset, const uint8_t* data,
                   size_t length, unsigned step, unsigned total);
bool gblReadRom(struct GBLWire*, const struct GBLCart*,
                bool (*sink)(void*, const void*, size_t), void* context);
/* The helper's on the GBA and answering (no multiboot). */
bool gblHelperAlive(struct GBLWire*);
/* GBA buttons held (KEYINPUT bits, 1 = pressed), or -1. Only between commands. */
int gblKeys(struct GBLWire*);
bool gblShow(struct GBLWire*, unsigned message, unsigned arg);
/* CMD_STATUS: draw a status screen on the GBA (args[0] is the ST_OP_*, args[1] the data words). */
bool gblStatus(struct GBLWire*, const uint32_t* args, size_t argc, const uint32_t* data, size_t count);
/* Writes the whole save, block by block. */
bool gblWriteSave(struct GBLWire*, unsigned type, const uint8_t* data);
/* reads n bytes (a multiple of 4, at most 32 KB) of the cartridge's ROM at offset */
bool gblReadRomChunk(struct GBLWire*, uint32_t offset, size_t n, uint8_t* out);
bool gblRtc(struct GBLWire*, uint8_t datetime[7], unsigned* status);
/* sends a multiboot program, waiting up to waitMs for a GBA (the progress callback can cancel) */
bool gblMultiboot(struct GBLWire*, const uint8_t* image, size_t length, unsigned waitMs);
/* the link for a GBA in Game Boy Color mode (5 V, a byte a transfer), and back */
bool gblConfigureGB(struct GBLWire*);
bool gblConfigureGBA(struct GBLWire*);
/* swaps bytes with the other end (Game Boy Color mode) */
bool gblExchange(struct GBLWire*, const uint8_t* tx, uint8_t* rx, size_t count, unsigned timeoutMs);
enum { GBL_MSG_CONTROLLER = 1, GBL_MSG_BACKUP_STOPPED = 2, GBL_MSG_BACKUP_SAVE = 3, GBL_MSG_BACKUP_DONE = 4, GBL_MSG_LANG = 5 };
#endif
