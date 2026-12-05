/* SPDX-License-Identifier: GPL-3.0-only
 * Game Boy and Game Boy Color cartridges over GB-Link, the way GB-Link Cart Doctor reads them
 * (github.com/GB-Link/gb-cart-doctor-web, GPL-3.0), ported from GB-Link Companion's gbcart.go.
 */
#ifndef GBLINK_GB_H
#define GBLINK_GB_H

#include "gblink-link.h"
#include <mgba-util/gui.h>

struct GBHeader {
	uint8_t raw[0x50];
	char title[17];
	char typeName[32];
	int type, romBanks, romSize, ramSize, headerSum, global;
	bool ok, battery, timer, cgb;
};

void gblParseGBHeader(const uint8_t raw[0x50], struct GBHeader*);
bool gblGBHeaderOfROM(const uint8_t* rom, size_t size, struct GBHeader*);

/* the cart agent's programs */
enum { GBP_MAX = 0xEFF, GBP_RESULT_MAX = 0xB00 - 5 };
struct GBProgram {
	uint8_t bytes[GBP_MAX];
	int length, ops, resultBytes;
	bool overflow;
};
struct GBHandle {
	int at, length;
};
struct GBResult {
	int status, executed, length;
	uint8_t data[0xB00];
};

struct GBHandle gbpWr(struct GBProgram*, int addr, int value);
struct GBHandle gbpRd(struct GBProgram*, int addr, int n);
struct GBHandle gbpWait(struct GBProgram*, int addr, int mask, int value, int ms);
struct GBHandle gbpDelay(struct GBProgram*, int ms);
struct GBHandle gbpTmpl(struct GBProgram*, const int (*steps)[3], int count); /* {kind, addr, value} */
struct GBHandle gbpProg(struct GBProgram*, int addr, const uint8_t* data, int n);
struct GBHandle gbpCrc(struct GBProgram*, int addr, int n);
struct GBHandle gbpBlank(struct GBProgram*, int addr, int n);
struct GBHandle gbpWrBlk(struct GBProgram*, int addr, const uint8_t* data, int n);
struct GBHandle gbpInfo(struct GBProgram*);
struct GBHandle gbpExit(struct GBProgram*);
int gbpRoom(const struct GBProgram*);
int gbpResultRoom(const struct GBProgram*);

struct GBClient {
	struct GBLLink* link;
	char error[192];
	int retries;
};

/* Puts the GBA in Game Boy Color mode (asking the player) unless it already is. */
bool gbcStart(struct GBClient*, struct GUIParams*, const char* why, const char* which);
bool gbcConnect(struct GBClient*, unsigned timeoutMs);
bool gbcDisconnect(struct GBClient*);
bool gbcRun(struct GBClient*, struct GBProgram*, struct GBResult*, unsigned timeoutMs);
bool gbcReadHeader(struct GBClient*, struct GBHeader*);
/* the GBC program's fast transfers */
uint8_t* gbcDump(struct GBClient*, bool save, size_t* size);
bool gbcRestore(struct GBClient*, const uint8_t* save, size_t size);
uint8_t* gbcReadSRAMRaw(struct GBClient*);
bool gbcWriteSRAMRaw(struct GBClient*, const uint8_t* data);

/* tools */
void gblGBBackup(struct GUIParams*, bool rom, bool save);
void gblGBRestore(struct GUIParams*);
#endif
