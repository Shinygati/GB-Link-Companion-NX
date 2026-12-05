/* SPDX-License-Identifier: GPL-3.0-only
 * A GB-Link in link mode, emulated on mGBA's link port, for Celio online linking from a ROM.
 *
 * This is a port of celi0.link's in-browser adapter (the one its emulator page uses): the same
 * link-mode state machines as the GB-Link firmware, speaking to the Celio server the same way.
 *   - GBA link mode (1): Pokemon Gen 3 and other multiplayer games (link layer, queues, sections)
 *   - Advance Wars mode (4): the keys/packet proxy for Advance Wars 1 and 2
 * The port: the other players' slots are staged for each transfer; when the GBA is the parent the
 * game starts each transfer, otherwise the adapter clocks them at the game's own pace.
 */
#include "gblink-celio-emu.h"

#include <mgba/internal/gba/gba.h>
#include <mgba/internal/gba/io.h>
#include <mgba/internal/gba/sio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>

enum {
	ST_AWAIT_MODE_EMULATOR = 0xFF01, ST_AWAIT_PLAYER_SETTINGS = 0xFF02, ST_HANDSHAKE_RECEIVED = 0xFF03,
	ST_HANDSHAKE_FINISHED = 0xFF04, ST_LINK_CONNECTED = 0xFF05, ST_LINK_RECONNECTING = 0xFF06,
	ST_LINK_CLOSED = 0xFF07, ST_DEVICE_READY = 0xFF08,
};

static const uint32_t sf[5] = {0, 3194, 6075, 8973, 11863}; /* transfer cycles at 115200 baud, by players */
static const uint16_t lv[3] = {29868, 29551, 29282}, mf[3] = {1098, 1166, 1178}, uv[3] = {12673, 9758, 7253};
#define FRAME_CYCLES 280896
#define F1 (197 * 64)

static uint64_t nowMs(void) { return armTicksToNs(armGetSystemTick()) / 1000000; }

/* ======================================================================= the link port */
typedef void (*TransferHandler)(uint16_t gbaValue);

static struct {
	struct GBASIODriver d;
	struct mTimingEvent start, done;
	int mode; /* 0 off, 1 the GBA clocks (parent), 2 we clock */
	int seat, count;
	uint16_t staged[4];
	uint16_t sending;
	bool busy;
	TransferHandler handler;
	bool attached;
} port;

static struct GBA* gba(void) { return port.d.p ? port.d.p->p : NULL; }

static void portConfigure(int mode, int seat, int count) {
	port.mode = mode;
	port.seat = seat;
	port.count = count;
	port.busy = false;
	if (gba()) {
		mTimingDeschedule(&gba()->timing, &port.start);
		mTimingDeschedule(&gba()->timing, &port.done);
	}
}

static void portStage(const uint16_t slots[4]) { memcpy(port.staged, slots, sizeof(port.staged)); }

static void startTransfer(uint32_t late) {
	struct GBA* g = gba();
	if (!g || port.busy)
		return;
	port.busy = true;
	port.sending = g->memory.io[REG_SIOMLT_SEND >> 1];
	g->sio.siocnt |= 0x80;
	const uint32_t cycles = sf[port.count < 2 ? 2 : port.count > 4 ? 4 : port.count];
	mTimingSchedule(&g->timing, &port.done, cycles > late ? cycles - late : 0);
}

static void portClock(uint32_t cycles) {
	struct GBA* g = gba();
	if (!g || port.mode != 2)
		return;
	mTimingDeschedule(&g->timing, &port.start);
	mTimingSchedule(&g->timing, &port.start, cycles);
}

static void startEvent(struct mTiming* timing, void* user, uint32_t late) {
	(void) timing;
	(void) user;
	if (port.mode == 2)
		startTransfer(late);
}

static void doneEvent(struct mTiming* timing, void* user, uint32_t late) {
	(void) timing;
	(void) user;
	struct GBA* g = gba();
	if (!g)
		return;
	port.busy = false;
	for (int k = 0; k < 4; ++k) {
		uint16_t v = 0xFFFF;
		if (k == port.seat)
			v = port.sending;
		else if (k < port.count)
			v = port.staged[k];
		g->memory.io[(REG_SIOMULTI0 >> 1) + k] = v;
	}
	uint16_t cnt = g->sio.siocnt;
	cnt &= ~(0x80 | 0x40 | 0x30);
	cnt |= (port.seat & 3) << 4;
	g->sio.siocnt = cnt;
	if (cnt & 0x4000)
		GBARaiseIRQ(g, GBA_IRQ_SIO, late);
	if (port.handler)
		port.handler(port.sending);
}

static uint16_t writeRegister(struct GBASIODriver* driver, uint32_t address, uint16_t value) {
	(void) driver;
	if (address != REG_SIOCNT)
		return value;
	if (!port.mode) { // not linked: like nothing's plugged in
		value &= 0xFF83;
		value |= 0xC;
		return value;
	}
	const bool start = (value & 0x80) && port.mode == 1 && !port.busy;
	value &= ~(0x80 | 0x40 | 0x3C);
	value |= (port.mode == 2 ? 0x4 : 0) | 0x8 | ((port.seat & 3) << 4);
	if (port.busy)
		value |= 0x80;
	if (start) {
		value |= 0x80;
		gba()->sio.siocnt = value;
		startTransfer(0);
	}
	return value;
}

static bool loadDriver(struct GBASIODriver* driver) {
	(void) driver;
	return true;
}

/* ======================================================================= to the session */
static GBLCelioEmuOut out;
static void* outContext;

static void emitStatus(uint16_t status) {
	if (out.status)
		out.status(outContext, status);
}

static void emitData(const uint8_t data[51]) {
	if (out.data)
		out.data(outContext, data);
}

/* ======================================================================= GBA link mode (1) */
/* the other players' 8-word commands, waiting to be sent to the GBA */
#define QMAX 200
static struct {
	int seats[3];
	uint16_t q[3][QMAX][8];
	int head[3], len[3];
	uint16_t cur[3][8];
	bool hasCur[3];
	int index, partners;
} gq;

static void gqReset(int seat, int count) {
	int r = 0;
	for (int o = 0; o < 3; ++o) {
		if (r == seat)
			++r;
		gq.seats[o] = r++;
		gq.head[o] = gq.len[o] = 0;
		gq.hasCur[o] = false;
	}
	gq.index = 0;
	gq.partners = count - 1;
}

static void gqReceive(const uint8_t* e, size_t n) {
	for (size_t t = 0; t + 17 <= n; t += 17) {
		int r = -1;
		for (int k = 0; k < 3; ++k)
			if (gq.seats[k] == e[t])
				r = k;
		if (r < 0 || gq.len[r] >= QMAX)
			continue;
		uint16_t* slot = gq.q[r][(gq.head[r] + gq.len[r]) % QMAX];
		for (int i = 0; i < 8; ++i)
			slot[i] = e[t + 1 + i * 2] | e[t + 2 + i * 2] << 8;
		++gq.len[r];
	}
}

static void gqTransmit(uint16_t* outv) {
	bool any = false;
	for (int r = 0; r < gq.partners; ++r) {
		if (!gq.hasCur[r]) {
			outv[r] = 0;
			continue;
		}
		const uint16_t i = gq.cur[r][gq.index];
		any = true;
		outv[r] = gq.index == 0 && (i == 0xFF02 || i == 0xFF06 || i == 0xFF07) ? 0x5FFF : i;
		if (gq.index == 7)
			gq.hasCur[r] = false;
	}
	if (any)
		++gq.index;
	if (gq.index == 8)
		gq.index = 0;
}

static void gqLoadNext(void) {
	for (int e = 0; e < 3; ++e) {
		if (gq.len[e]) {
			memcpy(gq.cur[e], gq.q[e][gq.head[e]], sizeof(gq.cur[e]));
			gq.head[e] = (gq.head[e] + 1) % QMAX;
			--gq.len[e];
			gq.hasCur[e] = true;
		} else {
			gq.hasCur[e] = false;
		}
	}
}

/* the link layer */
enum { L_HANDSHAKE, L_CRC, L_COMMAND };
enum { HS_DISABLED, HS_ENABLED, HS_CONNECT };
static struct {
	int seat, count;
	uint16_t receivedHandshake;
	uint16_t transmittedHandshake[3];
	int state, handshakeState;
	uint16_t crc, timing;
	int commandIndex, transmitCommandIndex;
	uint16_t receivedCommand[8];
	uint16_t transmittedCommand[8][3];
} lay;

static void layReset(int seat, int count) {
	memset(&lay, 0, sizeof(lay));
	lay.seat = seat;
	lay.count = count;
	lay.receivedHandshake = 53598;
	lay.state = L_HANDSHAKE;
	lay.handshakeState = HS_DISABLED;
	lay.crc = 47520;
	lay.transmittedHandshake[0] = 0xFFFF; /* nothing sent yet */
}

static uint16_t layTransmit(uint16_t* v) {
	switch (lay.state) {
	case L_CRC:
		for (int i = 0; i < lay.count - 1; ++i)
			v[i] = lay.crc;
		break;
	case L_COMMAND:
		gqTransmit(v);
		memcpy(lay.transmittedCommand[lay.transmitCommandIndex], v, sizeof(uint16_t) * 3);
		for (int t = 0; t < lay.count - 1; ++t)
			lay.crc = (lay.crc + v[t]) & 0xFFFF;
		++lay.transmitCommandIndex;
		break;
	default: {
		const uint16_t e = lay.handshakeState == HS_DISABLED ? 53598 : 47520;
		for (int r = 0; r < lay.count - 1; ++r)
			v[r] = lay.handshakeState == HS_CONNECT && r == 0 ? 36863 : e;
		break;
	}
	}
	return lay.timing;
}

static void sectionEstablish(void);
static void sectionWindow(const uint16_t* e, uint16_t t[8][3]);

static void layDone(uint16_t e, const uint16_t* t) {
	switch (lay.state) { // receive
	case L_COMMAND:
		lay.receivedCommand[lay.commandIndex] = e;
		lay.crc = (lay.crc + e) & 0xFFFF;
		++lay.commandIndex;
		break;
	case L_HANDSHAKE:
		lay.receivedHandshake = e;
		break;
	}
	const int r = lay.count - 2;
	switch (lay.state) {
	case L_HANDSHAKE:
		memcpy(lay.transmittedHandshake, t, sizeof(uint16_t) * 3);
		lay.receivedHandshake = e;
		lay.timing = lv[r];
		if (e == 36863 || t[0] == 36863) {
			lay.state = L_CRC;
			lay.timing = mf[r];
		}
		sectionEstablish();
		break;
	case L_CRC:
		lay.state = L_COMMAND;
		lay.crc = 0;
		break;
	case L_COMMAND: {
		if (lay.commandIndex == 7)
			lay.timing = uv[r];
		if (lay.commandIndex != 8)
			return;
		lay.commandIndex = 0;
		lay.transmitCommandIndex = 0;
		lay.state = L_CRC;
		lay.timing = mf[r];
		uint16_t o[8], i[8][3];
		memcpy(o, lay.receivedCommand, sizeof(o));
		memcpy(i, lay.transmittedCommand, sizeof(i));
		gqLoadNext();
		sectionWindow(o, i);
		break;
	}
	}
}

/* a section: one link session with the GBA */
enum { P_AWAIT_GBA_HANDSHAKE, P_AWAIT_START_HANDSHAKE, P_AWAIT_CONNECT, P_LINKED };
static struct {
	bool active, ended, draining, keepAlive, readyCloseLink;
	bool partnerReadyCloseLink[3];
	int phase, seat, count;
	uint16_t current[3];
	uint16_t currentTiming;
	uint64_t drainAt;
	uint8_t packets[51];
	int waitingBlocks, noDirectionStreak;
} sec;

static struct {
	int state; /* 0 idle, 1 awaitPlayerSettings, 2 running (awaitStart for AW) */
	int mode;  /* 1 or 4 */
	int seat, count, variant;
	uint64_t reconnectAt;
} ad;

static void adapterSectionEnded(bool keepAlive);

static void slotsFrom(const uint16_t* values, uint16_t* slots) {
	for (int k = 0; k < 4; ++k)
		slots[k] = 0xFFFF;
	int r = 0;
	for (int o = 0; o < sec.count; ++o)
		if (o != sec.seat)
			slots[o] = values[r++];
}

static void secFlush(void) {
	if (!sec.waitingBlocks)
		return;
	bool zero = true;
	for (int t = 0; t < sec.waitingBlocks && zero; ++t)
		for (int o = t * 17 + 1; o < t * 17 + 17; ++o)
			if (sec.packets[o]) {
				zero = false;
				break;
			}
	if (!zero)
		emitData(sec.packets);
	memset(sec.packets, 0, sizeof(sec.packets));
	sec.waitingBlocks = 0;
}

static void secEnd(void) {
	if (sec.ended)
		return;
	sec.ended = true;
	sec.draining = false;
	secFlush();
}

static void secFinish(void) {
	if (sec.ended)
		return;
	secEnd();
	sec.active = false;
	adapterSectionEnded(sec.keepAlive);
}

static void secClose(void) {
	secFlush();
	if (sec.seat != 0) {
		secFinish();
		return;
	}
	sec.draining = true;
	sec.drainAt = nowMs() + 100;
}

static uint32_t gapCycles(uint16_t timing) {
	const int t = sec.count - 2;
	const uint32_t r = sf[sec.count];
	if (timing == lv[t])
		return FRAME_CYCLES - r;
	if (timing == mf[t])
		return F1;
	if (timing == uv[t]) {
		const int64_t gap = (int64_t) FRAME_CYCLES - 9 * (int64_t) r - 8 * (int64_t) F1;
		return gap > 0 ? (uint32_t) gap : 0;
	}
	return 0;
}

static void sectionEstablish(void) {
	if (sec.phase == P_AWAIT_GBA_HANDSHAKE) {
		if (lay.receivedHandshake != 47520)
			return;
		emitStatus(ST_HANDSHAKE_RECEIVED);
		sec.phase = P_AWAIT_START_HANDSHAKE;
	}
	if (sec.phase == P_AWAIT_START_HANDSHAKE) {
		if (lay.transmittedHandshake[0] != 47520)
			return;
		sec.phase = P_AWAIT_CONNECT;
	}
	if (sec.phase == P_AWAIT_CONNECT) {
		if (!(sec.seat != 0 ? lay.transmittedHandshake[0] == 36863 : lay.receivedHandshake == 36863))
			return;
		emitStatus(ST_LINK_CONNECTED);
		sec.phase = P_LINKED;
	}
}

static void bufferReceived(const uint16_t* e) {
	const int t = sec.waitingBlocks * 17;
	sec.packets[t] = (uint8_t) sec.seat;
	for (int r = 0; r < 8; ++r) {
		sec.packets[t + 1 + r * 2] = e[r] & 255;
		sec.packets[t + 2 + r * 2] = e[r] >> 8;
	}
	if (e[0] == 0xCAFE && e[1] == 17) {
		if (++sec.noDirectionStreak > 1)
			memset(sec.packets + t + 1, 0, 4);
	} else {
		sec.noDirectionStreak = 0;
	}
	if (++sec.waitingBlocks == 3)
		secFlush();
}

static void sectionWindow(const uint16_t* e, uint16_t t[8][3]) {
	if (sec.draining) {
		secFinish();
		return;
	}
	bufferReceived(e);
	if (e[0] == 0xCAFE && e[1] == 23)
		sec.keepAlive = false;
	if (t[0][0] == 0xCAFE && t[1][0] == 23)
		sec.keepAlive = false;
	if (e[0] == 24575)
		sec.readyCloseLink = true;
	for (int o = 0; o < sec.count - 1; ++o)
		if (t[0][o] == 24575)
			sec.partnerReadyCloseLink[o] = true;
	bool all = true;
	for (int o = 0; o < sec.count - 1; ++o)
		all &= sec.partnerReadyCloseLink[o];
	if (sec.readyCloseLink && all)
		secClose();
}

static void linkTransferDone(uint16_t e) {
	if (!sec.active || sec.ended)
		return;
	uint16_t sent[3];
	memcpy(sent, sec.current, sizeof(sent));
	const uint16_t timing = sec.currentTiming;
	layDone(e, sent);
	if (sec.ended || !sec.active)
		return;
	sec.currentTiming = layTransmit(sec.current);
	uint16_t slots[4];
	slotsFrom(sec.current, slots);
	portStage(slots);
	if (sec.seat != 0)
		portClock(gapCycles(timing));
}

static void startSection(void) {
	memset(&sec, 0, sizeof(sec));
	sec.active = true;
	sec.keepAlive = true;
	sec.seat = ad.seat;
	sec.count = ad.count;
	sec.phase = P_AWAIT_GBA_HANDSHAKE;
	gqReset(ad.seat, ad.count);
	layReset(ad.seat, ad.count);
	port.handler = linkTransferDone;
	portConfigure(ad.seat == 0 ? 1 : 2, ad.seat, ad.count);
	sec.currentTiming = layTransmit(sec.current);
	uint16_t slots[4];
	slotsFrom(sec.current, slots);
	portStage(slots);
	if (ad.seat != 0)
		portClock(0);
}

/* ======================================================================= Advance Wars mode (4) */
#define AW_MAGIC "MAW1"
#define AW_SYNC(variant) ((variant) == 2 ? 39612 : 22136)
enum { S1 = 20479, I2 = 128, M2 = 255, K2W = 4096, T2 = 250, NV = 120, E1 = 65534, R2 = 30, O2 = 600 };
#define AW_FRAMES 48

struct AwFrame {
	bool keys, continues;
	uint16_t n;
	uint16_t words[257];
};

struct AwPeer {
	int state;
	uint64_t lastHeardMs;
	struct AwFrame q[AW_FRAMES];
	int qlen;
	int position;
	bool released;
	uint16_t held;
	int heldFor, lead;
	/* the net parser for this peer */
	int magicIndex, headerLen;
	uint8_t header[4];
	int count;
	uint8_t payload[512];
	int payloadLen;
};

static struct {
	bool active, ended, reportedReconnecting;
	int seat, count, variant, peers;
	int peerSeats[3];
	struct AwPeer peer[3];
	/* the proxy */
	int state; /* 0 commands, 1 sync, 2 intersync */
	uint16_t staged[3];
	uint16_t sync;
	int checksums;
	int parse; /* 0 commands, 1 packetHeader, 2 packetBody */
	bool atBarrier;
	uint16_t accum[NV + 8 + 160];
	int accumLen, bodyWords, syncRun;
	uint16_t lastCommand, held, heldBefore;
	int lastSentState;
	uint64_t lastSentMs;
	/* bytes for the server */
	uint8_t outbound[4096];
	int outboundLen;
} aw;

static int peerQueuedWords(const struct AwPeer* p) {
	int n = 0;
	for (int i = 0; i < p->qlen; ++i)
		n += p->q[i].n;
	return n;
}

static void peerFilter(struct AwPeer* p, bool keepKeys) {
	int w = 0;
	for (int i = 0; i < p->qlen; ++i)
		if (p->q[i].keys == keepKeys) {
			if (w != i)
				p->q[w] = p->q[i];
			++w;
		}
	p->qlen = w;
}

static void peerShift(struct AwPeer* p) {
	if (!p->qlen)
		return;
	memmove(&p->q[0], &p->q[1], sizeof(p->q[0]) * (size_t) (p->qlen - 1));
	--p->qlen;
}

static void awEmitFrame(uint16_t cmd, int state, const uint16_t* words, int n, uint64_t t) {
	if (n > M2 || (n == 0 && state == aw.lastSentState && t - aw.lastSentMs < T2))
		return;
	aw.lastSentState = state;
	aw.lastSentMs = t;
	if (aw.outboundLen + 8 + 2 * n > (int) sizeof(aw.outbound))
		return;
	uint8_t* o = aw.outbound + aw.outboundLen;
	memcpy(o, AW_MAGIC, 4);
	o[4] = cmd >> 8;
	o[5] = cmd & 255;
	o[6] = (uint8_t) state;
	o[7] = (uint8_t) n;
	for (int i = 0; i < n; ++i) {
		o[8 + 2 * i] = words[i] >> 8;
		o[9 + 2 * i] = words[i] & 255;
	}
	aw.outboundLen += 8 + 2 * n;
}

static void awLeaveKeys(void) {
	aw.state = 0;
	for (int i = 0; i < aw.peers; ++i) {
		struct AwPeer* p = &aw.peer[i];
		peerFilter(p, false);
		p->position = 0;
		p->released = false;
		p->held = 0;
		p->lead = 0;
	}
}

static void awEnterIntersync(void) {
	aw.state = 2;
	aw.atBarrier = false;
	aw.accumLen = 0;
	aw.held = aw.heldBefore = 0;
	for (int i = 0; i < aw.peers; ++i) {
		peerFilter(&aw.peer[i], true);
		aw.peer[i].position = 0;
	}
}

static void awKeyWord(uint16_t e, uint64_t t) {
	aw.heldBefore = aw.held;
	aw.held = e;
	if (e & 1023) {
		aw.accum[aw.accumLen++] = e;
		if (aw.accumLen == NV + 2) {
			awEmitFrame(E1, 2, aw.accum, NV, t);
			memmove(aw.accum, aw.accum + NV, sizeof(uint16_t) * 2);
			aw.accumLen = 2;
		}
	} else {
		awEmitFrame(aw.lastCommand, 2, aw.accum, aw.accumLen, t);
		aw.accumLen = 0;
	}
}

static void awHandlePacket(uint16_t e, uint64_t t);

static void awHandleIntersync(uint16_t e, uint64_t t) {
	if (e == 24575) {
		if (aw.lastCommand)
			awKeyWord((aw.lastCommand & 0xFC00) | (aw.heldBefore & 1023), t);
	} else if (e >= 32768 && e <= 40704 && e != aw.sync) {
		awKeyWord(e, t);
		aw.lastCommand = e;
	} else {
		awLeaveKeys();
		awHandlePacket(e, t);
	}
}

static bool awPacketGivenUp(uint16_t e) {
	if (e == aw.sync)
		++aw.syncRun;
	else if (e != 24575 || aw.syncRun == 0)
		aw.syncRun = 0;
	if (aw.syncRun < 2)
		return false;
	aw.syncRun = 0;
	return true;
}

static bool allPeersOnlyKeys(void) {
	for (int i = 0; i < aw.peers; ++i)
		for (int k = 0; k < aw.peer[i].qlen; ++k)
			if (!aw.peer[i].q[k].keys)
				return false;
	return true;
}

static void awHandlePacket(uint16_t e, uint64_t t) {
	if (aw.parse != 0 && awPacketGivenUp(e)) {
		aw.accumLen = 0;
		aw.parse = 0;
	}
	switch (aw.parse) {
	case 0:
		if (e == S1) {
			aw.atBarrier = false;
			aw.syncRun = 0;
			aw.parse = 1;
		} else if (e == aw.sync) {
			if (allPeersOnlyKeys()) {
				aw.atBarrier = false;
				aw.state = 1;
			} else {
				aw.atBarrier = true;
				awEmitFrame(0, 1, NULL, 0, t);
			}
		} else if (e == 24575 && aw.atBarrier) {
			// waiting at the barrier
		} else if (aw.atBarrier && e >= 32768 && e <= 40704) {
			awEnterIntersync();
			awEmitFrame(0, 2, NULL, 0, t);
			awHandleIntersync(e, t);
		} else {
			aw.atBarrier = false;
			awEmitFrame(e, 0, NULL, 0, t);
		}
		break;
	case 1: {
		const int r = (int16_t) e;
		if (r > I2) {
			aw.parse = 0;
			awHandlePacket(e, t);
			break;
		}
		aw.accum[0] = e;
		aw.accumLen = 1;
		aw.bodyWords = (r > 0 ? r : 0) + aw.checksums;
		aw.parse = 2;
		break;
	}
	case 2:
		if (aw.accumLen < (int) (sizeof(aw.accum) / sizeof(*aw.accum)))
			aw.accum[aw.accumLen++] = e;
		if (aw.accumLen == aw.bodyWords + 1) {
			aw.parse = 0;
			awEmitFrame(S1, 0, aw.accum, aw.accumLen, t);
		}
		break;
	}
}

static uint16_t awReplayKeys(struct AwPeer* p) {
	if (p->released) {
		p->released = false;
		return 0;
	}
	struct AwFrame* f = p->qlen ? &p->q[0] : NULL;
	if (!f || !f->keys) {
		if (p->held) {
			if (++p->heldFor > O2)
				p->held = 0;
			return p->held;
		}
		return 0;
	}
	if (p->position == 0 && f->continues && !p->held && p->lead < R2) {
		++p->lead;
		return 0;
	}
	const uint16_t r = f->words[p->position++];
	if (p->position == f->n) {
		const bool continues = f->continues;
		peerShift(p);
		p->position = 0;
		p->lead = 0;
		p->heldFor = 0;
		p->held = continues ? r : 0;
		p->released = !continues;
	}
	return r;
}

static uint16_t awReplayPacket(struct AwPeer* p) {
	if (!aw.atBarrier && p->qlen && p->q[0].keys)
		peerFilter(p, false);
	struct AwFrame* f = p->qlen ? &p->q[0] : NULL;
	if (!f || f->keys) {
		const bool r = aw.seat != 0 || aw.parse == 0; // !gbaIsParent || parse == commands
		const bool o = p->state == 1 || (aw.atBarrier && p->state == 2);
		return r && o ? aw.sync : 32767;
	}
	if (p->position < f->n)
		return f->words[p->position++];
	peerShift(p);
	p->position = 0;
	return 32767;
}

static void awStageNext(void) {
	for (int e = 0; e < aw.peers; ++e) {
		struct AwPeer* p = &aw.peer[e];
		switch (aw.state) {
		case 1:
			aw.staged[e] = p->state >= 1 ? aw.sync : 32767;
			break;
		case 2: {
			const uint16_t k = awReplayKeys(p);
			aw.staged[e] = k ? k : (aw.lastCommand & 0xFC00);
			break;
		}
		default:
			aw.staged[e] = awReplayPacket(p);
		}
	}
}

static void awOnRound(uint16_t e, uint64_t t) {
	if (aw.state == 1) {
		if (e == 32767) {
			awLeaveKeys();
			if (aw.seat != 0)
				awHandlePacket(e, t);
		} else {
			const bool r = e != aw.sync && e != 24575;
			if (r)
				awEnterIntersync();
			awEmitFrame(0, r ? 2 : 1, NULL, 0, t);
			if (r)
				awHandleIntersync(e, t);
		}
	} else if (aw.state == 2) {
		awHandleIntersync(e, t);
	} else {
		awHandlePacket(e, t);
	}
	awStageNext();
}

static void awApplyNetFrame(int idx, uint16_t cmd, int state, const uint16_t* words, int n, uint64_t now) {
	struct AwPeer* o = &aw.peer[idx];
	o->state = state;
	o->lastHeardMs = now ? now : 1;
	if (n == 0 || peerQueuedWords(o) + n >= K2W || o->qlen >= AW_FRAMES)
		return;
	if (state == 2) {
		if (aw.state == 0 && !aw.atBarrier)
			return;
		struct AwFrame* f = &o->q[o->qlen++];
		f->keys = true;
		f->continues = cmd == E1;
		f->n = (uint16_t) n;
		memcpy(f->words, words, sizeof(uint16_t) * (size_t) n);
	} else if (state == 0 && n >= 2) {
		struct AwFrame* f = &o->q[o->qlen++];
		f->keys = false;
		f->continues = false;
		f->words[0] = cmd;
		memcpy(f->words + 1, words, sizeof(uint16_t) * (size_t) n);
		f->n = (uint16_t) (n + 1);
	}
}

static void awParseByte(int idx, uint8_t e) {
	struct AwPeer* p = &aw.peer[idx];
	if (p->magicIndex < 4) {
		if (e == (uint8_t) AW_MAGIC[p->magicIndex])
			++p->magicIndex;
		else
			p->magicIndex = e == (uint8_t) AW_MAGIC[0] ? 1 : 0;
		return;
	}
	if (p->headerLen < 4) {
		p->header[p->headerLen++] = e;
		if (p->headerLen == 4) {
			p->count = p->header[3];
			p->payloadLen = 0;
			if (p->count == 0)
				goto finish;
		}
		return;
	}
	p->payload[p->payloadLen++] = e;
	if (p->payloadLen != 2 * p->count)
		return;
finish: {
	uint16_t words[256];
	for (int r = 0; r < p->count; ++r)
		words[r] = p->payload[2 * r] << 8 | p->payload[2 * r + 1];
	const uint16_t cmd = p->header[0] << 8 | p->header[1];
	const int state = p->header[2];
	const int count = p->count;
	p->magicIndex = 0;
	p->headerLen = 0;
	awApplyNetFrame(idx, cmd, state, words, count, nowMs());
}
}

static void awSlots(uint16_t* e) {
	for (int k = 0; k < 4; ++k)
		e[k] = 0xFFFF;
	for (int r = 0; r < aw.peers; ++r)
		e[aw.peerSeats[r]] = aw.staged[r];
}

static void awFlush(void) {
	for (int t = 0; t < aw.outboundLen; t += 50) {
		uint8_t r[51] = {(uint8_t) aw.seat};
		const int n = aw.outboundLen - t > 50 ? 50 : aw.outboundLen - t;
		memcpy(r + 1, aw.outbound + t, (size_t) n);
		emitData(r);
	}
	aw.outboundLen = 0;
}

static void awSupervise(void) {
	const uint64_t e = nowMs();
	bool heard = false, late = false;
	for (int i = 0; i < aw.peers; ++i)
		if (aw.peer[i].lastHeardMs) {
			heard = true;
			if (e - aw.peer[i].lastHeardMs > 4000)
				late = true;
		}
	if (!heard)
		return;
	if (late != aw.reportedReconnecting) {
		aw.reportedReconnecting = late;
		emitStatus(late ? ST_LINK_RECONNECTING : ST_LINK_CONNECTED);
	}
}

static void awTransferDone(uint16_t e) {
	if (!aw.active || aw.ended)
		return;
	awOnRound(e, nowMs());
	uint16_t slots[4];
	awSlots(slots);
	portStage(slots);
	if (aw.seat != 0) {
		const uint32_t t = aw.state >= 1 ? FRAME_CYCLES + 1024 : FRAME_CYCLES / 2;
		portClock(t - sf[aw.count]);
	}
	awSupervise();
	if (aw.outboundLen)
		awFlush();
}

static void awStart(void) {
	memset(&aw, 0, sizeof(aw));
	aw.active = true;
	aw.seat = ad.seat;
	aw.count = ad.count;
	aw.variant = ad.variant;
	for (int a = 0; a < ad.count; ++a)
		if (a != ad.seat)
			aw.peerSeats[aw.peers++] = a;
	aw.sync = AW_SYNC(ad.variant);
	aw.checksums = ad.variant == 2 ? 2 : 1;
	aw.lastSentState = -1;
	for (int i = 0; i < 3; ++i)
		aw.staged[i] = 32767;
	port.handler = awTransferDone;
	portConfigure(ad.seat == 0 ? 1 : 2, ad.seat, ad.count);
	uint16_t slots[4];
	awSlots(slots);
	portStage(slots);
	if (ad.seat != 0)
		portClock(0);
}

/* ======================================================================= the adapter */
static void adapterStop(void) {
	if (!ad.state)
		return;
	if (ad.mode == 4) {
		aw.ended = true;
		aw.active = false;
		aw.outboundLen = 0;
	} else {
		if (sec.active)
			secEnd();
		sec.active = false;
	}
	ad.reconnectAt = 0;
	ad.state = 0;
	port.handler = NULL;
	portConfigure(0, 0, 2);
	emitStatus(ST_LINK_CLOSED);
}

static void adapterSectionEnded(bool keepAlive) {
	if (!keepAlive) {
		adapterStop();
		return;
	}
	emitStatus(ST_LINK_RECONNECTING);
	ad.reconnectAt = nowMs() + 400;
}

void gblCelioEmuCommand(const uint8_t* bytes, size_t length) {
	if (!length)
		return;
	switch (bytes[0]) {
	case 1: // Cancel
		adapterStop();
		break;
	case 0: { // SetMode
		const int mode = length > 1 ? bytes[1] : 1;
		if (mode != 1 && mode != 4)
			return;
		adapterStop();
		ad.mode = mode;
		ad.variant = length > 2 && bytes[2] == 2 ? 2 : 1;
		ad.state = 1;
		emitStatus(ST_DEVICE_READY);
		emitStatus(ST_AWAIT_PLAYER_SETTINGS);
		break;
	}
	case 16: { // PlayerSettings
		if (length < 3)
			return;
		const int count = bytes[1], index = bytes[2];
		if (count < 2 || count > 4 || index >= count)
			return;
		ad.count = count;
		ad.seat = index;
		if (ad.state == 1) {
			if (ad.mode == 4) {
				ad.state = 2; // awaitStart
				emitStatus(ST_HANDSHAKE_RECEIVED);
			} else {
				ad.state = 2;
				startSection();
			}
		}
		break;
	}
	case 18: // StartHandshake
		if (ad.mode == 4) {
			if (ad.state == 2 && !aw.active) {
				awStart();
				emitStatus(ST_LINK_CONNECTED);
			}
		} else if (sec.active) {
			lay.handshakeState = HS_ENABLED;
		}
		break;
	case 19: // ConnectLink
		if (ad.mode != 4 && ad.seat != 0 && sec.active)
			lay.handshakeState = HS_CONNECT;
		break;
	}
}

void gblCelioEmuReceive(const uint8_t* data, size_t length) {
	if (!ad.state)
		return;
	if (ad.mode == 4) {
		if (!aw.active || aw.ended || !length)
			return;
		for (int t = 0; t < aw.peers; ++t)
			if (aw.peerSeats[t] == data[0])
				for (size_t i = 1; i < length; ++i)
					awParseByte(t, data[i]);
	} else {
		gqReceive(data, length);
	}
}

void gblCelioEmuTick(void) {
	const uint64_t now = nowMs();
	if (ad.mode != 4 && sec.active && sec.draining && now >= sec.drainAt)
		secFinish();
	if (ad.reconnectAt && now >= ad.reconnectAt) {
		ad.reconnectAt = 0;
		if (ad.state == 2 && ad.mode != 4)
			startSection();
	}
}

void gblCelioEmuAttach(struct GBA* g, const GBLCelioEmuOut* sink, void* context) {
	out = *sink;
	outContext = context;
	memset(&ad, 0, sizeof(ad));
	memset(&sec, 0, sizeof(sec));
	memset(&aw, 0, sizeof(aw));
	if (port.attached)
		return;
	memset(&port, 0, sizeof(port));
	port.d.load = loadDriver;
	port.d.writeRegister = writeRegister;
	port.start.context = &port;
	port.start.name = "Celio link start";
	port.start.callback = startEvent;
	port.start.priority = 0x80;
	port.done.context = &port;
	port.done.name = "Celio link done";
	port.done.callback = doneEvent;
	port.done.priority = 0x81;
	port.count = 2;
	GBASIOSetDriver(&g->sio, &port.d, SIO_MULTI);
	port.attached = true;
}

void gblCelioEmuDetach(struct GBA* g) {
	if (!port.attached)
		return;
	adapterStop();
	portConfigure(0, 0, 2);
	GBASIOSetDriver(&g->sio, NULL, SIO_MULTI);
	port.attached = false;
	memset(&out, 0, sizeof(out));
}
