/* SPDX-License-Identifier: GPL-3.0-only
 * Game Boy and Game Boy Color cartridges over GB-Link (see gblink-gb.h).
 *
 * A program sent to the GBA by multiboot switches it into its built-in Game Boy Color mode. The
 * GBC program shows a little menu and listens to the link cable, where the GB-Link drives the
 * clock and every byte sent swaps with one from the GBC. Two ways of working with the cartridge:
 *   - the "cart agent", uploaded into the GBC's RAM, runs short programs of cartridge reads and
 *     writes (the header, raw save memory, flash carts);
 *   - the GBC program's own fast transfers for ROM dumps, save dumps and save restores: 256-byte
 *     sections, each with an XOR check that's answered OK (or "again").
 */
#include "gblink-gb.h"
#include "gblink-app.h"
#include "gblink-store.h"
#include "gblink-ui.h"

#include <mgba/core/core.h>
#include <mgba-util/vfs.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
	CMD_DUMP_ROM = 0xC1, CMD_DUMP_SAVE = 0xC2, CMD_RESTORE = 0xC3, CMD_ENTER = 0xC5,
	LOADER_TAG = 0x5C, LOADER_GO = 0xA5, TAG_READY = 0xA7, TAG_DONE = 0xD7, GO1 = 0x5A, GO2 = 0x96,
	ACK_OK = 0x01, NAK = 0x00, AGENT_MAX = 0xE00, FRAME_MAX = 0xB00 - 2, AGENT_VERSION = 1,
	OP_END = 0, OP_WR, OP_RD, OP_WAIT, OP_DELAY, OP_TMPL, OP_PROG, OP_CRC, OP_BLANK, OP_WRBLK, OP_INFO, OP_EXIT,
	ST_OK = 0, ST_TIMEOUT = 1, ST_BAD = 2,
	FAST_MAGIC = 0xF5, FAST_ROM = 1, FAST_SRAM = 2, FAST_RESTORE = 3, FAST_OK = 0x01, FAST_FAIL = 0x00,
	FAST_ABORT = 0xCA,
};

static const int fastROMBanks[] = {2, 4, 8, 16, 32, 64, 128, 256, 512, 0, 0, 0, 0, 0, 0, 0, 0, 0, 72, 80, 96};
static const int fastSRAMBankSizes[] = {0, 8, 0x20, 0x20, 0x20, 0x20, 2};
static const int fastSRAMBanks[] = {0, 1, 1, 4, 16, 8, 1};

/* ------------------------------------------------------------------------- the header */
static const struct {
	int type;
	const char* name;
} cartTypes[] = {
	{0x00, "ROM only"}, {0x01, "MBC1"}, {0x02, "MBC1+RAM"}, {0x03, "MBC1+RAM+BATTERY"}, {0x05, "MBC2"},
	{0x06, "MBC2+BATTERY"}, {0x08, "ROM+RAM"}, {0x09, "ROM+RAM+BATTERY"}, {0x0B, "MMM01"}, {0x0C, "MMM01+RAM"},
	{0x0D, "MMM01+RAM+BATTERY"}, {0x0F, "MBC3+TIMER+BATTERY"}, {0x10, "MBC3+TIMER+RAM+BATTERY"}, {0x11, "MBC3"},
	{0x12, "MBC3+RAM"}, {0x13, "MBC3+RAM+BATTERY"}, {0x19, "MBC5"}, {0x1A, "MBC5+RAM"}, {0x1B, "MBC5+RAM+BATTERY"},
	{0x1C, "MBC5+RUMBLE"}, {0x1D, "MBC5+RUMBLE+RAM"}, {0x1E, "MBC5+RUMBLE+RAM+BATTERY"}, {0x20, "MBC6"},
	{0x22, "MBC7"}, {0xFC, "Pocket Camera"}, {0xFD, "TAMA5"}, {0xFE, "HuC3"}, {0xFF, "HuC1"},
};

void gblParseGBHeader(const uint8_t h[0x50], struct GBHeader* g) {
	memset(g, 0, sizeof(*g));
	memcpy(g->raw, h, 0x50);
	int sum = 0;
	for (int i = 0x34; i <= 0x4C; ++i)
		sum = (sum - h[i] - 1) & 0xFF;
	g->cgb = h[0x43] & 0x80;
	const int end = g->cgb ? 0x43 : 0x44;
	int n = 0;
	for (int i = 0x34; i < end && h[i]; ++i)
		if (h[i] >= 0x20 && h[i] < 0x7F && n < 16)
			g->title[n++] = h[i];
	while (n && g->title[n - 1] == ' ')
		g->title[--n] = '\0';
	g->type = h[0x47];
	const int romCode = h[0x48];
	g->romBanks = romCode <= 8 ? 2 << romCode : romCode == 0x52 ? 72 : romCode == 0x53 ? 80 : romCode == 0x54 ? 96 : 0;
	g->romSize = g->romBanks * 0x4000;
	static const int ramSizes[] = {0, 0x800, 0x2000, 0x8000, 0x20000, 0x10000};
	g->ramSize = h[0x49] < 6 ? ramSizes[h[0x49]] : 0;
	if (g->type == 0x05 || g->type == 0x06)
		g->ramSize = 0x200;
	static const int withRAM[] = {0x02, 0x03, 0x05, 0x06, 0x08, 0x09, 0x0C, 0x0D, 0x10, 0x12, 0x13, 0x1A, 0x1B, 0x1D, 0x1E,
	                              0xFC, 0xFE, 0xFF};
	bool hasRAM = false;
	for (unsigned i = 0; i < sizeof(withRAM) / sizeof(*withRAM); ++i)
		hasRAM |= withRAM[i] == g->type;
	if (!hasRAM)
		g->ramSize = 0;
	snprintf(g->typeName, sizeof(g->typeName), "unknown (0x%02X)", g->type);
	for (unsigned i = 0; i < sizeof(cartTypes) / sizeof(*cartTypes); ++i)
		if (cartTypes[i].type == g->type)
			snprintf(g->typeName, sizeof(g->typeName), "%s", cartTypes[i].name);
	g->ok = sum == h[0x4D];
	g->battery = strstr(g->typeName, "BATTERY") != NULL;
	g->timer = strstr(g->typeName, "TIMER") != NULL;
	g->headerSum = h[0x4D];
	g->global = h[0x4E] << 8 | h[0x4F];
}

bool gblGBHeaderOfROM(const uint8_t* rom, size_t size, struct GBHeader* g) {
	if (size < 0x150)
		return false;
	gblParseGBHeader(rom + 0x100, g);
	return true;
}

static bool sameGBGame(const struct GBHeader* a, const struct GBHeader* b) {
	return !strcmp(a->title, b->title) && a->global == b->global && a->headerSum == b->headerSum;
}

/* ------------------------------------------------------------------------ programs */
static struct GBHandle op(struct GBProgram* p, int code, const uint8_t* args, int n, int results) {
	struct GBHandle h = {p->resultBytes, results};
	if (p->length + 1 + n > GBP_MAX - 1) {
		p->overflow = true;
		return h;
	}
	p->bytes[p->length++] = code;
	memcpy(p->bytes + p->length, args, n);
	p->length += n;
	++p->ops;
	p->resultBytes += results;
	return h;
}

int gbpRoom(const struct GBProgram* p) { return GBP_MAX - 1 - p->length; }
int gbpResultRoom(const struct GBProgram* p) { return GBP_RESULT_MAX - p->resultBytes; }

struct GBHandle gbpWr(struct GBProgram* p, int addr, int value) {
	const uint8_t a[] = {addr, addr >> 8, value};
	return op(p, OP_WR, a, 3, 0);
}

struct GBHandle gbpRd(struct GBProgram* p, int addr, int n) {
	const uint8_t a[] = {addr, addr >> 8, n, n >> 8};
	return op(p, OP_RD, a, 4, n);
}

struct GBHandle gbpWait(struct GBProgram* p, int addr, int mask, int value, int ms) {
	int t = (ms * 64 + 999) / 1000; // 15.625 ms ticks
	t = t < 1 ? 1 : t > 0xFFFF ? 0xFFFF : t;
	const uint8_t a[] = {addr, addr >> 8, mask, value, t, t >> 8};
	return op(p, OP_WAIT, a, 6, 1);
}

struct GBHandle gbpDelay(struct GBProgram* p, int ms) {
	const uint8_t a[] = {ms, ms >> 8};
	return op(p, OP_DELAY, a, 2, 0);
}

struct GBHandle gbpTmpl(struct GBProgram* p, const int (*steps)[3], int count) {
	uint8_t a[1 + 4 * 16];
	if (count > 16)
		count = 16;
	a[0] = count;
	for (int i = 0; i < count; ++i) {
		a[1 + 4 * i] = steps[i][0];
		a[2 + 4 * i] = steps[i][2];
		a[3 + 4 * i] = steps[i][1];
		a[4 + 4 * i] = steps[i][1] >> 8;
	}
	return op(p, OP_TMPL, a, 1 + 4 * count, 0);
}

static struct GBHandle withData(struct GBProgram* p, int code, int addr, const uint8_t* data, int n, int results) {
	uint8_t a[4 + 0x800];
	if (n > 0x800) {
		p->overflow = true;
		return (struct GBHandle) {0, 0};
	}
	a[0] = addr;
	a[1] = addr >> 8;
	a[2] = n;
	a[3] = n >> 8;
	memcpy(a + 4, data, n);
	return op(p, code, a, 4 + n, results);
}

struct GBHandle gbpProg(struct GBProgram* p, int addr, const uint8_t* data, int n) {
	return withData(p, OP_PROG, addr, data, n, 4);
}

struct GBHandle gbpCrc(struct GBProgram* p, int addr, int n) {
	const uint8_t a[] = {addr, addr >> 8, n, n >> 8};
	return op(p, OP_CRC, a, 4, 4);
}

struct GBHandle gbpBlank(struct GBProgram* p, int addr, int n) {
	const uint8_t a[] = {addr, addr >> 8, n, n >> 8};
	return op(p, OP_BLANK, a, 4, 2);
}

struct GBHandle gbpWrBlk(struct GBProgram* p, int addr, const uint8_t* data, int n) {
	return withData(p, OP_WRBLK, addr, data, n, 0);
}

struct GBHandle gbpInfo(struct GBProgram* p) { return op(p, OP_INFO, NULL, 0, 2); }
struct GBHandle gbpExit(struct GBProgram* p) { return op(p, OP_EXIT, NULL, 0, 0); }

/* ---------------------------------------------------------------------- the client */
static uint64_t nowMs(struct GBClient* c) { return c->link->wire.io.now(c->link->wire.io.context); }

static bool failf(struct GBClient* c, const char* message) {
	snprintf(c->error, sizeof(c->error), "%s", message);
	return false;
}

static bool cancelled(struct GBClient* c) {
	if (c->link->gui && gblBack(gblPollKeys(c->link->gui))) {
		failf(c, "Cancelled.");
		return true;
	}
	return false;
}

static bool xchg(struct GBClient* c, const uint8_t* tx, uint8_t* rx, size_t n) {
	if (!gblExchange(&c->link->wire, tx, rx, n, 5000)) {
		snprintf(c->error, sizeof(c->error), "The GB-Link stopped answering (%s).",
		         c->link->wire.error ? c->link->wire.error : "connection");
		return false;
	}
	return true;
}

static int byteX(struct GBClient* c, int b) {
	uint8_t tx = b, rx = 0;
	return xchg(c, &tx, &rx, 1) ? rx : -1;
}

static int syncTags(struct GBClient* c, const uint8_t* tags, int count, unsigned timeoutMs, bool cancel) {
	const uint64_t end = nowMs(c) + timeoutMs;
	for (;;) {
		if (cancel && cancelled(c))
			return -1;
		const uint8_t tx[3] = {0x00, GO1, GO2};
		uint8_t r[3];
		if (!xchg(c, tx, r, 3))
			return -1;
		bool want = false, loaderWanted = false;
		for (int i = 0; i < count; ++i) {
			want |= tags[i] == r[2];
			loaderWanted |= tags[i] == LOADER_TAG;
		}
		if (r[1] == r[2] && want)
			return r[2];
		if (r[2] == LOADER_TAG && !loaderWanted)
			return LOADER_TAG; // the agent has exited and the loader is back
		if (nowMs(c) > end) {
			failf(c, "The Game Boy Color stopped answering.");
			return -1;
		}
	}
}

static void fletcher(const uint8_t* b, size_t n, uint8_t s[2]) {
	uint8_t a = s[0], c = s[1];
	for (size_t i = 0; i < n; ++i) {
		a += b[i];
		c += a;
	}
	s[0] = a;
	s[1] = c;
}

/* 1: a frame, 0: damaged, -1: link error */
static int readFrame(struct GBClient* c, struct GBResult* out) {
	uint8_t zero[2] = {0, 0}, head[2];
	if (!xchg(c, zero, head, 2))
		return -1;
	const int n = head[0] | head[1] << 8;
	if (n < 3 || n > FRAME_MAX)
		return 0;
	static uint8_t tx[FRAME_MAX + 2], body[FRAME_MAX + 2];
	memset(tx, 0, n + 2);
	if (!xchg(c, tx, body, n + 2))
		return -1;
	uint8_t sum[2] = {0, 0};
	fletcher(head, 2, sum);
	fletcher(body, n, sum);
	if (sum[0] != body[n] || sum[1] != body[n + 1])
		return 0;
	out->status = body[0];
	out->executed = body[1] | body[2] << 8;
	out->length = n - 3;
	memcpy(out->data, body + 3, n - 3);
	return 1;
}

static bool drainFrame(struct GBClient* c, struct GBResult* out) {
	for (int i = 0; i < 4; ++i) {
		const int f = readFrame(c, out);
		if (f < 0)
			return false;
		if (byteX(c, f ? ACK_OK : NAK) < 0)
			return false;
		if (f)
			return true;
		const uint8_t done = TAG_DONE;
		if (syncTags(c, &done, 1, 5000, false) < 0)
			return false;
	}
	return failf(c, "The link to the Game Boy Color keeps failing. Check the cable.");
}

static bool sendBlock(struct GBClient* c, const uint8_t* buf, int n) {
	const uint8_t len[4] = {n, n >> 8, ~n, (~n) >> 8};
	if (!xchg(c, len, NULL, 4))
		return false;
	static uint8_t frame[GBP_MAX + 2 + AGENT_MAX];
	memcpy(frame, buf, n);
	uint8_t sum[2] = {0, 0};
	fletcher(buf, n, sum);
	frame[n] = sum[0];
	frame[n + 1] = sum[1];
	return xchg(c, frame, NULL, n + 2);
}

bool gbcRun(struct GBClient* c, struct GBProgram* p, struct GBResult* out, unsigned timeoutMs) {
	if (!p->length || p->overflow || p->length > GBP_MAX - 1 || p->resultBytes > GBP_RESULT_MAX)
		return failf(c, "Internal error: the Game Boy program is too large.");
	const uint8_t readyDone[2] = {TAG_READY, TAG_DONE}, doneReady[2] = {TAG_DONE, TAG_READY}, done = TAG_DONE;
	int tag = syncTags(c, readyDone, 2, 5000, false);
	if (tag < 0)
		return false;
	int failures = 0;
	for (;;) {
		if (tag == LOADER_TAG)
			return failf(c, "The Game Boy Color left the app's control.");
		if (tag == TAG_DONE) { // an earlier result is still waiting: our "got it" went missing
			if (!drainFrame(c, out))
				return false;
			if ((tag = syncTags(c, readyDone, 2, 5000, false)) < 0)
				return false;
			continue;
		}
		if (!sendBlock(c, p->bytes, p->length))
			return false;
		if ((tag = syncTags(c, doneReady, 2, timeoutMs, false)) < 0)
			return false;
		if (tag == TAG_READY) {
			if (++failures > 4)
				return failf(c, "The Game Boy Color keeps rejecting programs. Check the cable.");
			++c->retries;
			continue;
		}
		for (int i = 0;; ++i) {
			const int f = readFrame(c, out);
			if (f < 0)
				return false;
			if (f) {
				if (byteX(c, ACK_OK) < 0)
					return false;
				if (out->status == ST_BAD) {
					snprintf(c->error, sizeof(c->error), "The Game Boy Color refused step %d of the program.",
					         out->executed + 1);
					return false;
				}
				return true;
			}
			if (i >= 4)
				return failf(c, "Results from the Game Boy Color keep arriving damaged. Check the cable.");
			++c->retries;
			if (byteX(c, NAK) < 0 || syncTags(c, &done, 1, 5000, false) < 0)
				return false;
		}
	}
}

static const uint8_t* agent(size_t* size) {
	static uint8_t* data;
	static size_t length;
	if (!data)
		data = gblLoadAsset("cartdoctor/gbc-agent.bin", &length);
	*size = length;
	return data;
}

static bool upload(struct GBClient* c) {
	size_t size;
	const uint8_t* a = agent(&size);
	if (!a || size > AGENT_MAX)
		return failf(c, "The cart agent is missing from the app.");
	const int r = byteX(c, LOADER_GO);
	if (r < 0)
		return false;
	if (r != LOADER_TAG)
		return true;
	return sendBlock(c, a, size);
}

bool gbcConnect(struct GBClient* c, unsigned timeoutMs) {
	const uint64_t end = nowMs(c) + timeoutMs;
	int uploads = 0;
	uint8_t enter[8];
	memset(enter, CMD_ENTER, sizeof(enter));
	static struct GBResult res;
	for (;;) {
		uint8_t r[8];
		if (!xchg(c, enter, r, 8))
			return false;
		if (r[7] == TAG_READY && r[6] == TAG_READY) {
			struct GBProgram p = {0};
			struct GBHandle h = gbpInfo(&p);
			if (!gbcRun(c, &p, &res, 30000))
				return false;
			if (res.data[h.at] == AGENT_VERSION)
				return true;
			struct GBProgram q = {0};
			gbpExit(&q);
			if (!gbcRun(c, &q, &res, 30000))
				return false;
			continue;
		}
		if (r[7] == TAG_DONE && r[6] == TAG_DONE) {
			const uint8_t done = TAG_DONE;
			if (syncTags(c, &done, 1, 2000, false) < 0 || !drainFrame(c, &res))
				return false;
			continue;
		}
		if (r[7] == LOADER_TAG && r[6] == LOADER_TAG) {
			if (++uploads > 3)
				return failf(c, "Sending to the Game Boy Color keeps failing. Make sure the cartridge is in, and check the cable.");
			if (!upload(c))
				return false;
			const uint8_t tags[2] = {TAG_READY, LOADER_TAG};
			const int tag = syncTags(c, tags, 2, 3000, false);
			if (tag == TAG_READY) {
				struct GBProgram p = {0};
				gbpInfo(&p);
				const uint8_t done = TAG_DONE;
				if (!sendBlock(c, p.bytes, p.length) || syncTags(c, &done, 1, 3000, false) < 0 || !drainFrame(c, &res))
					return false;
				if (res.length < 1 || res.data[0] != AGENT_VERSION)
					return failf(c, "The cart agent didn't start.");
				return true;
			}
			continue;
		}
		if (nowMs(c) > end)
			return failf(c, "The GBA isn't answering in Game Boy Color mode. Switch it off, then send the program again.");
	}
}

bool gbcDisconnect(struct GBClient* c) {
	struct GBProgram p = {0};
	gbpExit(&p);
	static struct GBResult res;
	return gbcRun(c, &p, &res, 30000);
}

bool gbcReadHeader(struct GBClient* c, struct GBHeader* h) {
	if (!gbcConnect(c, 5000))
		return false;
	struct GBProgram p = {0};
	gbpWr(&p, 0x0000, 0x00);
	gbpWr(&p, 0x6000, 0x00);
	struct GBHandle hd = gbpRd(&p, 0x0100, 0x50);
	static struct GBResult r;
	const bool ok = gbcRun(c, &p, &r, 30000);
	if (ok)
		gblParseGBHeader(r.data + hd.at, h);
	char keep[sizeof(c->error)];
	memcpy(keep, c->error, sizeof(keep));
	gbcDisconnect(c);
	memcpy(c->error, keep, sizeof(keep));
	return ok;
}

/* ---------------------------------------------------------------------- fast transfers */
static int fastHeader(struct GBClient* c, int trigger, int want, unsigned timeoutMs) {
	const uint64_t start = nowMs(c);
	for (;;) {
		if (cancelled(c))
			return -1;
		if (nowMs(c) - start > timeoutMs) {
			failf(c, "The Game Boy Color didn't start the transfer. Switch the GBA off, then start again.");
			return -1;
		}
		const int rx = byteX(c, trigger);
		if (rx < 0)
			return -1;
		if (rx != FAST_MAGIC)
			continue;
		int hb[3];
		for (int i = 0; i < 3; ++i)
			if ((hb[i] = byteX(c, 0)) < 0)
				return -1;
		if (hb[2] != (FAST_MAGIC ^ hb[0] ^ hb[1])) {
			byteX(c, FAST_FAIL);
			continue;
		}
		if (hb[0] != want) {
			byteX(c, FAST_FAIL); // another transfer started: refuse it, so nothing is written
			if (want == FAST_RESTORE) {
				failf(c, "The Game Boy Color started a dump instead of writing the save.");
				return -1;
			}
			continue;
		}
		return hb[1];
	}
}

static void abortFast(struct GBClient* c) {
	const uint8_t a[5] = {FAST_ABORT, FAST_ABORT, FAST_ABORT, FAST_ABORT, FAST_ABORT};
	gblExchange(&c->link->wire, a, NULL, 5, 5000);
}

/* 1: good, 0: damaged (sent again), -1: error */
static int readSection(struct GBClient* c, uint8_t* out) {
	static const uint8_t zeros[256];
	if (!xchg(c, zeros, out, 256))
		return -1;
	uint8_t x = 0;
	for (int i = 0; i < 256; ++i)
		x ^= out[i];
	const int ck = byteX(c, 0);
	if (ck < 0)
		return -1;
	if (cancelled(c)) {
		byteX(c, FAST_ABORT);
		return -1;
	}
	if (x == ck)
		return byteX(c, FAST_OK) < 0 ? -1 : 1;
	return byteX(c, FAST_FAIL) < 0 ? -1 : 0;
}

static void progressOf(struct GBClient* c, const char* label, size_t done, size_t total) {
	if (c->link->wire.io.progress)
		c->link->wire.io.progress(c->link->wire.io.progressContext, label, done, total);
}

uint8_t* gbcDump(struct GBClient* c, bool save, size_t* size) {
	const int idx = fastHeader(c, save ? CMD_DUMP_SAVE : CMD_DUMP_ROM, save ? FAST_SRAM : FAST_ROM, 5000);
	if (idx < 0)
		return NULL;
	int per = 0, banks = 0;
	if (save && idx < 7) {
		per = fastSRAMBankSizes[idx];
		banks = fastSRAMBanks[idx];
	} else if (!save && idx < (int) (sizeof(fastROMBanks) / sizeof(*fastROMBanks))) {
		per = 0x40;
		banks = fastROMBanks[idx];
	}
	if (!per || !banks) {
		byteX(c, FAST_FAIL);
		failf(c, "There's nothing to copy: the cartridge says it has no save memory.");
		return NULL;
	}
	if (byteX(c, FAST_OK) < 0)
		return NULL;
	const size_t total = (size_t) per * banks * 256;
	uint8_t* out = malloc(total);
	if (!out) {
		abortFast(c);
		failf(c, "Out of memory.");
		return NULL;
	}
	const char* label = save ? "Copying the cartridge's save" : "Copying the cartridge's game";
	progressOf(c, label, 0, total);
	for (size_t got = 0; got < total; got += 256) {
		int r = 0;
		for (int tries = 0; r == 0; ++tries) {
			r = readSection(c, out + got);
			if (r < 0) {
				free(out);
				return NULL;
			}
			if (!r && tries > 30) {
				abortFast(c);
				free(out);
				failf(c, "The data kept arriving damaged. Check the link cable.");
				return NULL;
			}
		}
		if (!(got & 0xFFF))
			progressOf(c, label, got + 256, total);
	}
	progressOf(c, label, total, total);
	*size = total;
	return out;
}

bool gbcRestore(struct GBClient* c, const uint8_t* save, size_t size) {
	const int idx = fastHeader(c, CMD_RESTORE, FAST_RESTORE, 5000);
	if (idx < 0)
		return false;
	const size_t want = idx < 7 ? (size_t) fastSRAMBankSizes[idx] * fastSRAMBanks[idx] * 256 : 0;
	if (!want) {
		byteX(c, FAST_FAIL);
		return failf(c, "This cartridge has no save memory.");
	}
	if (size != want) {
		byteX(c, FAST_FAIL);
		snprintf(c->error, sizeof(c->error), "The save is %u bytes, but this cartridge's save memory is %u bytes. "
		         "Nothing was written.", (unsigned) size, (unsigned) want);
		return false;
	}
	if (byteX(c, FAST_OK) < 0)
		return false;
	progressOf(c, "Writing the save to the cartridge", 0, size);
	for (size_t off = 0; off < size; off += 256) {
		const uint8_t* sec = save + off;
		uint8_t x = 0;
		for (int i = 0; i < 256; ++i)
			x ^= sec[i];
		bool ok = false;
		for (int t = 0; t < 8 && !ok; ++t) {
			if (!xchg(c, sec, NULL, 256) || byteX(c, x) < 0)
				return false;
			const int ack = byteX(c, 0);
			if (ack < 0)
				return false;
			ok = ack == FAST_OK;
		}
		if (!ok) {
			snprintf(c->error, sizeof(c->error), "Writing the save kept failing at 0x%X. The link lost step: start again.",
			         (unsigned) off);
			return false;
		}
		if (!(off & 0xFFF))
			progressOf(c, "Writing the save to the cartridge", off + 256, size);
	}
	progressOf(c, "Writing the save to the cartridge", size, size);
	return true;
}

uint8_t* gbcReadSRAMRaw(struct GBClient* c) {
	if (!gbcConnect(c, 5000))
		return NULL;
	uint8_t* out = malloc(0x8000);
	bool ok = out != NULL;
	static struct GBResult r;
	for (int bank = 0; ok && bank < 4; ++bank) {
		for (int off = 0; ok && off < 0x2000; off += 0x800) {
			struct GBProgram p = {0};
			gbpWr(&p, 0x0000, 0x0A);
			gbpWr(&p, 0x6000, 0x01); // MBC1: banked RAM
			gbpWr(&p, 0x4000, bank);
			struct GBHandle h = gbpRd(&p, 0xA000 + off, 0x800);
			gbpWr(&p, 0x0000, 0x00);
			ok = gbcRun(c, &p, &r, 30000);
			if (ok)
				memcpy(out + bank * 0x2000 + off, r.data + h.at, 0x800);
			progressOf(c, "Copying the cartridge's save", bank * 0x2000 + off + 0x800, 0x8000);
		}
	}
	char keep[sizeof(c->error)];
	memcpy(keep, c->error, sizeof(keep));
	gbcDisconnect(c);
	memcpy(c->error, keep, sizeof(keep));
	if (!ok) {
		free(out);
		return NULL;
	}
	return out;
}

bool gbcWriteSRAMRaw(struct GBClient* c, const uint8_t* data) {
	if (!gbcConnect(c, 5000))
		return false;
	bool ok = true;
	static struct GBResult r;
	for (int bank = 0; ok && bank < 4; ++bank) {
		for (int off = 0; ok && off < 0x2000; off += 0x800) {
			struct GBProgram p = {0};
			gbpWr(&p, 0x0000, 0x0A);
			gbpWr(&p, 0x6000, 0x01);
			gbpWr(&p, 0x4000, bank);
			gbpWrBlk(&p, 0xA000 + off, data + bank * 0x2000 + off, 0x800);
			gbpWr(&p, 0x0000, 0x00);
			ok = gbcRun(c, &p, &r, 30000);
			progressOf(c, "Writing the save to the cartridge", bank * 0x2000 + off + 0x800, 0x8000);
		}
	}
	gbcDisconnect(c);
	if (!ok)
		return false;
	uint8_t* back = gbcReadSRAMRaw(c);
	if (!back)
		return false;
	ok = !memcmp(back, data, 0x8000);
	free(back);
	return ok || failf(c, "The cartridge's save didn't match what was written.");
}

/* ------------------------------------------------- putting the GBA into GBC mode */
static bool aliveLoose(struct GBClient* c) {
	if (!gbcConnect(c, 1500))
		return false;
	gbcDisconnect(c);
	return true;
}

bool gbcStart(struct GBClient* c, struct GUIParams* gui, const char* why, const char* which) {
	struct GBLLink* link = c->link;
	if (!gblLinkOpen(link, gui, false))
		return failf(c, gblLinkError(link));
	link->helper = false; // the GBA isn't running the GBA helper while it's a Game Boy Color
	gblConfigureGB(&link->wire);
	if (aliveLoose(c)) // still running from before (the GBA stayed on)
		return true;
	size_t size = 0;
	uint8_t* image = gblLoadAsset("cartdoctor/gba-switch-to-gbc_mb.gba", &size);
	if (!image)
		return failf(c, "The Game Boy Color program is missing from the app.");
	bool ok = false;
	while (appletMainLoop()) {
		char text[384];
		snprintf(text, sizeof(text), "%s\n\nSwitch the GBA off and take the cartridge out. Then switch the GBA on "
		         "with no cartridge in: it gets a program over the link cable that turns it into a Game Boy Color. "
		         "(B cancels)", why);
		link->waitText = text;
		gblDrawProgress(gui, text, 0, 0);
		const bool sent = gblMultiboot(&link->wire, image, size, 10 * 60 * 1000);
		link->waitText = NULL;
		if (!sent) {
			if (!link->wire.error || strstr(link->wire.error, "cancelled")) {
				failf(c, "Cancelled.");
				break;
			}
			char message[384];
			snprintf(message, sizeof(message), "The GBA didn't connect: %s Check the link cable is pushed in at both ends.",
			         link->wire.error);
			if (gblAsk(gui, message, "Try again", "Cancel") != 0) {
				failf(c, "Cancelled.");
				break;
			}
			continue;
		}
		gblDrawProgress(gui, "Switching the GBA to Game Boy Color mode...", 0, 0);
		svcSleepThread(2000000000ULL);
		gblConfigureGB(&link->wire);
		bool resend = false;
		while (appletMainLoop()) {
			char ask[320];
			snprintf(ask, sizeof(ask), "The GBA is now a Game Boy Color. Push %s into it, all the way. (If the GBA "
			         "restarts when the cartridge goes in, push it in slowly.)", which);
			if (gblAsk(gui, ask, "It's in", "Cancel") != 0) {
				failf(c, "Cancelled.");
				goto out;
			}
			gblDrawProgress(gui, "Checking the cartridge...", 0, 0);
			if (gbcConnect(c, 5000)) {
				gbcDisconnect(c);
				ok = true;
				goto out;
			}
			char message[384];
			snprintf(message, sizeof(message), "The GBA isn't answering. %s Check the link cable is pushed in at both ends.",
			         c->error);
			if (gblAsk(gui, message, "Try again", "Cancel") != 0) {
				failf(c, "Cancelled.");
				goto out;
			}
			if (!aliveLoose(c)) { // not in Game Boy Color mode any more: send the program again
				resend = true;
				break;
			}
		}
		if (!resend)
			break;
	}
out:
	free(image);
	return ok;
}

/* ---------------------------------------------------- playing with a cartridge's save */
static struct {
	struct GBHeader header;
	char folder[GBL_PATH];
	uint8_t synced[GBL_HASH], current[GBL_HASH];
	bool pending;
} gb;

static void hexOf(const uint8_t* h, char* out) {
	for (int i = 0; i < GBL_HASH; ++i)
		sprintf(out + 2 * i, "%02x", h[i]);
}

static void loadState(void) {
	char path[GBL_PATH + 16];
	snprintf(path, sizeof(path), "%s/state.txt", gb.folder);
	FILE* f = fopen(path, "r");
	memset(gb.synced, 0, sizeof(gb.synced));
	gb.pending = false;
	if (!f)
		return;
	char line[160];
	while (fgets(line, sizeof(line), f)) {
		char hexs[80];
		int v;
		if (sscanf(line, "synced=%64s", hexs) == 1 && strlen(hexs) == 64) {
			for (int i = 0; i < GBL_HASH; ++i) {
				unsigned b;
				sscanf(hexs + 2 * i, "%2x", &b);
				gb.synced[i] = b;
			}
		} else if (sscanf(line, "pending=%d", &v) == 1) {
			gb.pending = v;
		}
	}
	fclose(f);
}

static bool saveState(void) {
	char path[GBL_PATH + 16], hexs[GBL_HASH * 2 + 1], text[128];
	snprintf(path, sizeof(path), "%s/state.txt", gb.folder);
	hexOf(gb.synced, hexs);
	const int n = snprintf(text, sizeof(text), "synced=%s\npending=%d\n", hexs, gb.pending);
	return gblWriteFile(path, text, n);
}

static void currentPath(char* out, size_t size) { snprintf(out, size, "%s/current.sav", gb.folder); }

static void gbFolderOf(const struct GBHeader* h, char* out, size_t size) {
	char clean[20] = {0};
	for (int i = 0; h->title[i] && i < 16; ++i) {
		const char ch = h->title[i];
		clean[i] = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ? ch : '_';
	}
	snprintf(out, size, GBL_ROOT "/gb/%s-%04X", clean[0] ? clean : "GAME", h->global);
}

static void stampNow(char* out, size_t size) {
	const time_t now = time(NULL);
	struct tm* t = localtime(&now);
	if (!t || !strftime(out, size, "%Y-%m-%d %H-%M-%S", t))
		snprintf(out, size, "%llx", (unsigned long long) armGetSystemTick());
}

static bool checkCart(struct GBClient* c, struct GBHeader* now) {
	if (!gbcReadHeader(c, now))
		return false;
	if (!now->ok)
		return failf(c, "No Game Boy cartridge was found. Push it in all the way, or clean its contacts, then try again.");
	if (!sameGBGame(now, &gb.header)) {
		snprintf(c->error, sizeof(c->error), "The cartridge in the GBA is %s, but the game you picked is %s. Put the right "
		         "cartridge in.", now->title[0] ? now->title : "another game", gb.header.title);
		return false;
	}
	return true;
}

static bool pull(struct GUIParams* gui) {
	struct GBClient c = {.link = &gblPlayLink};
	char which[64];
	snprintf(which, sizeof(which), "the %s cartridge", gb.header.title[0] ? gb.header.title : "game's");
	if (!gbcStart(&c, gui, "Switch on your GBA to load your save", which)) {
		if (strcmp(c.error, "Cancelled."))
			gblNotify(gui, c.error);
		return false;
	}
	struct GBHeader now;
	if (!checkCart(&c, &now)) {
		gblNotify(gui, c.error);
		return false;
	}
	size_t size = 0;
	uint8_t* data = gbcDump(&c, true, &size);
	if (!data) {
		gblNotify(gui, c.error);
		return false;
	}
	if ((int) size != gb.header.ramSize) {
		free(data);
		gblNotify(gui, "The cartridge sent a different amount of save than its header says.");
		return false;
	}
	char when[32], path[GBL_PATH + 64];
	stampNow(when, sizeof(when));
	snprintf(path, sizeof(path), "%s/cart %s.sav", gb.folder, when);
	gblWriteFile(path, data, size);
	currentPath(path, sizeof(path));
	const bool ok = gblWriteFile(path, data, size);
	sha256CalculateHash(gb.synced, data, size);
	memcpy(gb.current, gb.synced, GBL_HASH);
	gb.pending = false;
	free(data);
	if (!ok || !saveState()) {
		gblNotify(gui, "Couldn't keep the save on the microSD card.");
		return false;
	}
	return true;
}

bool gblPrepareGB(struct mGUIRunner* runner, const char* path) {
	struct GUIParams* gui = &runner->params;
	if (runner->core->platform(runner->core) != mPLATFORM_GB) {
		gblNotify(gui, "Pick a Game Boy or Game Boy Color ROM (.gb or .gbc).");
		return false;
	}
	FILE* f = fopen(path, "rb");
	uint8_t head[0x150];
	const bool read = f && fread(head, 1, sizeof(head), f) == sizeof(head);
	if (f)
		fclose(f);
	if (!read) {
		gblNotify(gui, "Couldn't read that ROM.");
		return false;
	}
	memset(&gb, 0, sizeof(gb));
	gblGBHeaderOfROM(head, sizeof(head), &gb.header);
	if (!gb.header.ramSize || !gb.header.battery) {
		gblNotify(gui, "This game doesn't keep a save on its cartridge, so there's nothing to copy.");
		return false;
	}
	gbFolderOf(&gb.header, gb.folder, sizeof(gb.folder));
	gblMakeDirs(gb.folder);
	loadState();
	char cur[GBL_PATH + 16];
	currentPath(cur, sizeof(cur));
	size_t size = 0;
	uint8_t* local = gblReadFile(cur, &size);
	bool useLocal = false;
	if (local && gb.pending)
		useLocal = gblConfirm(gui, "This game has a save on the microSD card that hasn't gone to the cartridge yet. "
		                       "Carry on with it?");
	if (!useLocal) {
		free(local);
		local = NULL;
		if (!pull(gui)) {
			local = gblReadFile(cur, &size);
			if (!local || !gblConfirm(gui, "Play with the last save copied to the microSD card instead?")) {
				free(local);
				return false;
			}
		} else {
			local = gblReadFile(cur, &size);
		}
	}
	if (!local) {
		gblNotify(gui, "Couldn't read the save from the microSD card.");
		return false;
	}
	sha256CalculateHash(gb.current, local, size);
	struct VFile* save = VFileMemChunk(local, size);
	free(local);
	if (!save || !runner->core->loadSave(runner->core, save)) {
		if (save)
			save->close(save);
		gblNotify(gui, "mGBA could not load the cartridge's save.");
		return false;
	}
	runner->externalSave = true;
	return true;
}

void gblCheckpointGB(struct mGUIRunner* runner) {
	void* data = NULL;
	const size_t size = runner->core->savedataClone(runner->core, &data);
	if (!data || !size) {
		free(data);
		return;
	}
	uint8_t hash[GBL_HASH];
	sha256CalculateHash(hash, data, size);
	if (memcmp(hash, gb.current, GBL_HASH)) {
		char cur[GBL_PATH + 16];
		currentPath(cur, sizeof(cur));
		if (gblWriteFile(cur, data, size))
			memcpy(gb.current, hash, GBL_HASH);
		// mGBA puts the cartridge's clock after the save: only the save is compared and written
		uint8_t part[GBL_HASH];
		sha256CalculateHash(part, data, size < (size_t) gb.header.ramSize ? size : (size_t) gb.header.ramSize);
		const bool pending = memcmp(part, gb.synced, GBL_HASH) != 0;
		if (pending != gb.pending) {
			gb.pending = pending;
			saveState();
		}
	}
	free(data);
}

static bool push(struct GUIParams* gui, char* error, size_t errorSize) {
	char cur[GBL_PATH + 16];
	currentPath(cur, sizeof(cur));
	size_t size = 0;
	uint8_t* data = gblReadFile(cur, &size);
	if (!data || size < (size_t) gb.header.ramSize) {
		free(data);
		snprintf(error, errorSize, "The save on the microSD card is smaller than the cartridge's save.");
		return false;
	}
	struct GBClient c = {.link = &gblPlayLink};
	char which[64];
	snprintf(which, sizeof(which), "the %s cartridge", gb.header.title[0] ? gb.header.title : "game's");
	bool ok = gbcStart(&c, gui, "Switch on your GBA to save to the cartridge", which);
	struct GBHeader now;
	ok = ok && checkCart(&c, &now);
	if (ok) {
		gb.pending = true; // until it's checked, it isn't on the cartridge
		saveState();
		ok = gbcRestore(&c, data, gb.header.ramSize);
	}
	if (ok) {
		size_t backSize = 0;
		uint8_t* back = gbcDump(&c, true, &backSize);
		ok = back && backSize == (size_t) gb.header.ramSize && !memcmp(back, data, backSize);
		if (back && !ok)
			failf(&c, "The cartridge's save didn't match what was written. Clean the cartridge's contacts, then try again.");
		free(back);
	}
	if (ok) {
		sha256CalculateHash(gb.synced, data, gb.header.ramSize);
		gb.pending = false;
		saveState();
	}
	free(data);
	if (!ok)
		snprintf(error, errorSize, "%s", c.error);
	return ok;
}

void gblSyncGB(struct mGUIRunner* runner) {
	struct GUIParams* gui = &runner->params;
	gblCheckpointGB(runner);
	if (!gb.pending) {
		gblNotify(gui, "The cartridge already has this save.");
		return;
	}
	if (!gblConfirm(gui, "Write this save to the cartridge now?"))
		return;
	while (appletMainLoop()) {
		char error[256];
		if (push(gui, error, sizeof(error))) {
			gblNotify(gui, "The save is on the cartridge and checked.");
			return;
		}
		if (!strcmp(error, "Cancelled."))
			return;
		char message[400];
		snprintf(message, sizeof(message), "Couldn't save to the cartridge: %s\n\nThe save is safe on the microSD card.", error);
		if (gblAsk(gui, message, "Try again", "Later") != 0)
			return;
	}
}

void gblFinishGB(struct mGUIRunner* runner) {
	gblCheckpointGB(runner);
	if (gb.pending)
		gblSyncGB(runner);
	if (gblPlayLink.open && !gblLinkBroken(&gblPlayLink))
		gblConfigureGBA(&gblPlayLink.wire); // back to 3.3 V for the next GBA program
}

/* --------------------------------------------------------------------------- tools */
void gblGBBackup(struct GUIParams* gui, bool rom, bool save) {
	struct GBLLink link = {0};
	struct GBClient c = {.link = &link};
	if (!gbcStart(&c, gui, "Switch on your GBA to back up a Game Boy cartridge", "the Game Boy cartridge")) {
		if (strcmp(c.error, "Cancelled."))
			gblNotify(gui, c.error);
		if (link.open)
			gblConfigureGBA(&link.wire);
		gblLinkClose(&link);
		return;
	}
	struct GBHeader h;
	if (!gbcReadHeader(&c, &h)) {
		gblNotify(gui, c.error);
		goto done;
	}
	char folder[GBL_PATH], when[32], path[GBL_PATH + 80], report[640] = "";
	stampNow(when, sizeof(when));
	const char* name = h.title[0] ? h.title : "Game Boy game";
	snprintf(folder, sizeof(folder), GBL_ROOT "/backups/GB/%s", name);
	gblMakeDirs(folder);
	const bool flashMenu = !h.ok; // a flash cart showing its own menu: its header isn't a game's
	if (save) {
		size_t size = 0;
		uint8_t* data = NULL;
		if (flashMenu) {
			data = gbcReadSRAMRaw(&c);
			size = data ? 0x8000 : 0;
		} else if (h.ramSize) {
			data = gbcDump(&c, true, &size);
		}
		if (data) {
			snprintf(path, sizeof(path), "%s/%s %s.sav", folder, name, when);
			const bool ok = gblWriteFile(path, data, size);
			snprintf(report + strlen(report), sizeof(report) - strlen(report), ok ? "Save backed up:\n%s\n\n" :
			         "Couldn't write %s\n\n", path + 5);
			free(data);
		} else if (!h.ramSize && !flashMenu) {
			snprintf(report + strlen(report), sizeof(report) - strlen(report), "%s has no save memory.\n\n", name);
		} else {
			snprintf(report + strlen(report), sizeof(report) - strlen(report), "The save couldn't be copied: %s\n\n", c.error);
		}
	}
	if (rom && !flashMenu) {
		size_t size = 0;
		uint8_t* data = gbcDump(&c, false, &size);
		if (data) {
			snprintf(path, sizeof(path), "%s/%s%s", folder, name, h.cgb ? ".gbc" : ".gb");
			const bool ok = gblWriteFile(path, data, size);
			snprintf(report + strlen(report), sizeof(report) - strlen(report), ok ? "Game backed up (%u KB):\n%s\n" :
			         "Couldn't write the game (%u KB) to %s\n", (unsigned) (size / 1024), path + 5);
			free(data);
		} else {
			snprintf(report + strlen(report), sizeof(report) - strlen(report), "The game couldn't be copied: %s\n", c.error);
		}
	} else if (rom) {
		snprintf(report + strlen(report), sizeof(report) - strlen(report),
		         "The cartridge shows a flash cart's menu, so only its save memory was copied.\n");
	}
	gblNotify(gui, report);
done:
	if (link.open)
		gblConfigureGBA(&link.wire);
	gblLinkClose(&link);
}

void gblGBRestore(struct GUIParams* gui) {
	static const char* const ext[] = {".sav", ".srm", NULL};
	char path[GBL_PATH];
	if (!gblPickFile(gui, "Save to write to the Game Boy cartridge", GBL_ROOT "/backups/GB", ext, path, sizeof(path)))
		return;
	size_t size = 0;
	uint8_t* data = gblReadFile(path, &size);
	if (!data) {
		gblNotify(gui, "Couldn't read that file.");
		return;
	}
	struct GBLLink link = {0};
	struct GBClient c = {.link = &link};
	if (!gbcStart(&c, gui, "Switch on your GBA to write a save to a Game Boy cartridge", "the Game Boy cartridge")) {
		if (strcmp(c.error, "Cancelled."))
			gblNotify(gui, c.error);
		goto done;
	}
	struct GBHeader h;
	if (!gbcReadHeader(&c, &h)) {
		gblNotify(gui, c.error);
		goto done;
	}
	const bool flashMenu = !h.ok;
	const size_t want = flashMenu ? 0x8000 : (size_t) h.ramSize;
	if (!want) {
		gblNotify(gui, "This cartridge has no save memory.");
		goto done;
	}
	if (size < want) {
		gblNotify(gui, "That save is smaller than the cartridge's save memory. Pick a save of this game.");
		goto done;
	}
	char question[256];
	snprintf(question, sizeof(question), "Replace the save on %s with this file? The cartridge's save is backed up first.",
	         flashMenu ? "the flash cart" : h.title);
	if (!gblConfirm(gui, question))
		goto done;
	size_t oldSize = 0;
	uint8_t* old = flashMenu ? gbcReadSRAMRaw(&c) : gbcDump(&c, true, &oldSize);
	if (!old) {
		gblNotify(gui, c.error);
		goto done;
	}
	char folder[GBL_PATH], when[32], backup[GBL_PATH + 80];
	stampNow(when, sizeof(when));
	snprintf(folder, sizeof(folder), GBL_ROOT "/backups/GB/%s", h.title[0] ? h.title : "Game Boy game");
	gblMakeDirs(folder);
	snprintf(backup, sizeof(backup), "%s/%s %s (before restore).sav", folder, h.title[0] ? h.title : "save", when);
	const bool kept = gblWriteFile(backup, old, want);
	free(old);
	if (!kept) {
		gblNotify(gui, "Couldn't back up the cartridge's save, so nothing was written.");
		goto done;
	}
	bool ok;
	if (flashMenu) {
		ok = gbcWriteSRAMRaw(&c, data);
	} else {
		ok = gbcRestore(&c, data, want);
		size_t backSize = 0;
		uint8_t* back = ok ? gbcDump(&c, true, &backSize) : NULL;
		if (ok) {
			ok = back && backSize == want && !memcmp(back, data, want);
			if (back && !ok)
				failf(&c, "The cartridge's save didn't match what was written.");
		}
		free(back);
	}
	gblNotify(gui, ok ? "The save is on the cartridge and checked." : c.error);
done:
	free(data);
	if (link.open)
		gblConfigureGBA(&link.wire);
	gblLinkClose(&link);
}
