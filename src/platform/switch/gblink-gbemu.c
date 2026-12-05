/* SPDX-License-Identifier: GPL-3.0-only
 * A GB-Link (firmware 3, GB Link mode) for the Game Boy emulated here, on mGBA's GB link port: the
 * online games' scripts talk to it over the same framed serial stream as a real GB-Link, and it
 * clocks the game at the game's own (emulated) time. Ported from the gblink.io pages' emulated
 * adapter (EmulatedAdapter.js): active mode (the adapter clocks), passive (the Game Boy clocks, the
 * adapter answers) and hybrid (they take turns).
 *
 * The scripts' side (gblGbEmuSend/Receive) runs on the JavaScript thread; the rest on mGBA's.
 */
#include "gblink-gbemu.h"
#include "gblink-js.h"

#include <mgba/internal/gb/gb.h>
#include <mgba/internal/gb/io.h>
#include <mgba/internal/gb/sio.h>
#include <string.h>
#include <switch.h>

enum {
	BYTE_CYCLES = 67,     /* the adapter's own byte on the wire (8 us) */
	TRANSFER_CYCLES = 8192, /* a byte clocked by the Game Boy (8 kHz) */
	TICK_CYCLES = 512,
	QUEUE = 1023,
	HOST_ITEMS = 512,
	OUT_SIZE = 128 * 1024,
	MODE_NONE = -1,
	MODE_GB_LINK = 2,
};
enum { LINK_ACTIVE, LINK_PASSIVE, LINK_HYBRID };
enum { TURN_NONE, TURN_GAMEBOY, TURN_ADAPTER };
enum { SET_TIMING = 0x30, SET_ACTIVE = 0x33, SET_PASSIVE = 0x34, SET_HYBRID = 0x35, IDLE_BYTE = 0x36,
       CLEAR_QUEUES = 0x37, RESTART = 0x38 };
#define US(x) ((uint64_t) ((double) (x) * 8.388608 + 0.5))

struct HostItem {
	uint8_t kind; /* 0 data, 1 link command, 2 SetMode, 3 Cancel */
	uint8_t length;
	uint8_t bytes[64];
};

static struct {
	Mutex lock;
	bool lockReady;
	/* the scripts' side */
	struct HostItem items[HOST_ITEMS];
	int itemHead, itemCount;
	uint8_t out[OUT_SIZE];
	size_t outUsed;
	uint8_t frame[5 + 256];
	size_t have, need;
	/* mGBA's side */
	struct GB* gb;
	struct GBSIODriver driver;
	struct mTimingEvent tick, masterDone;
	bool attached;
	int mode, link;
	uint32_t usBetween, bytesPerTransfer, hybridGapUs;
	uint8_t idle;
	bool hybridGameBoyFirst;
	struct {
		bool on;
		uint8_t bytes[64], replies[64];
		int length, index, inChunk;
		uint64_t nextAt;
	} transfer;
	uint64_t freeAt;
	uint8_t toGameBoy[QUEUE], toHost[QUEUE];
	int toGameBoyLength, toHostLength;
	bool scheduled, turnWaiting;
	int turn, turnByte;
	uint64_t turnAt;
	int follower;
	uint8_t masterByte;
} A;

/* ------------------------------------------------------------------------ the scripts' side */
static void outFrame(uint8_t channel, const uint8_t* payload, size_t length) {
	// called with the lock held
	if (A.outUsed + 5 + length > sizeof(A.out))
		return;
	uint8_t* o = A.out + A.outUsed;
	o[0] = 'G';
	o[1] = 'B';
	o[2] = channel;
	o[3] = (uint8_t) length;
	o[4] = (uint8_t) (length >> 8);
	memcpy(o + 5, payload, length);
	A.outUsed += 5 + length;
}

static void pushItem(int kind, const uint8_t* bytes, size_t length) {
	if (A.itemCount >= HOST_ITEMS)
		return;
	struct HostItem* it = &A.items[(A.itemHead + A.itemCount) % HOST_ITEMS];
	it->kind = (uint8_t) kind;
	it->length = (uint8_t) (length > 64 ? 64 : length);
	memcpy(it->bytes, bytes, it->length);
	++A.itemCount;
}

static void hostFrame(uint8_t channel, const uint8_t* p, size_t n) {
	mutexLock(&A.lock);
	if (channel == 1) {
		for (size_t off = 0; off < n; off += 64)
			pushItem(0, p + off, n - off > 64 ? 64 : n - off);
	} else if (channel == 0 && n) {
		switch (p[0]) {
		case 0x00: // SetMode: the GB Link mode from here on
			pushItem(2, p, n);
			break;
		case 0x01: // Cancel
			pushItem(3, p, n);
			break;
		case 0x0F: { // GetFirmwareInfo: firmware 3.0.0
			const uint8_t info[] = {0x0F, 3, 0, 0};
			outFrame(1, info, sizeof(info));
			break;
		}
		default:
			if ((p[0] & 0xF0) == 0x30)
				pushItem(1, p, n); // the GB Link mode's own, in turn with the data
			break; // voltage, LED: nothing to do
		}
	}
	mutexUnlock(&A.lock);
}

static void initLock(void) {
	if (!A.lockReady) {
		mutexInit(&A.lock);
		A.lockReady = true;
	}
}

bool gblGbEmuSend(void* context, const void* data, size_t size) {
	(void) context;
	initLock();
	const uint8_t* d = data;
	for (size_t i = 0; i < size; ++i) {
		const uint8_t c = d[i];
		if (A.have < 5) {
			if ((A.have == 0 && c != 'G') || (A.have == 1 && c != 'B')) {
				A.have = c == 'G';
				if (A.have)
					A.frame[0] = c;
				continue;
			}
			A.frame[A.have++] = c;
			if (A.have == 5) {
				A.need = A.frame[3] | (size_t) A.frame[4] << 8;
				if (A.need > sizeof(A.frame) - 5) {
					A.have = A.need = 0;
					continue;
				}
			}
			if (A.have != 5 || A.need)
				continue;
		} else {
			A.frame[A.have++] = c;
		}
		if (A.have != 5 + A.need)
			continue;
		hostFrame(A.frame[2], A.frame + 5, A.need);
		A.have = A.need = 0;
	}
	return true;
}

int gblGbEmuReceive(void* context, void* out, size_t max, unsigned ms) {
	(void) context;
	initLock();
	for (unsigned waited = 0;; ++waited) {
		mutexLock(&A.lock);
		size_t n = A.outUsed < max ? A.outUsed : max;
		if (n) {
			memcpy(out, A.out, n);
			memmove(A.out, A.out + n, A.outUsed - n);
			A.outUsed -= n;
		}
		mutexUnlock(&A.lock);
		if (n || waited >= ms)
			return (int) n;
		svcSleepThread(1000000);
	}
}

/* ------------------------------------------------------------------------ mGBA's side */
static uint64_t now(void) { return mTimingGlobalTime(&A.gb->timing); }

static void setFollower(int byte) { A.follower = byte; }

/* the adapter clocks a byte: the game's, or 0xFF when it wasn't listening */
static uint8_t clockByte(uint8_t byte) {
	uint8_t* io = A.gb->memory.io;
	if ((io[GB_REG_SC] & 0x81) != 0x80)
		return 0xFF;
	const uint8_t in = io[GB_REG_SB];
	io[GB_REG_SB] = byte;
	io[GB_REG_SC] &= ~0x80;
	io[GB_REG_IF] |= 1 << GB_IRQ_SIO;
	GBUpdateIRQs(A.gb);
	return in;
}

static void toHostPacket(const uint8_t* bytes, int length) {
	if (length <= 0)
		return;
	mutexLock(&A.lock);
	outFrame(1, bytes, (size_t) length);
	mutexUnlock(&A.lock);
}

static void pushToHost(uint8_t byte) {
	if (A.toHostLength < QUEUE)
		A.toHost[A.toHostLength++] = byte;
}

static void sendToHost(void) {
	for (int at = 0; at < A.toHostLength; at += 64)
		toHostPacket(A.toHost + at, A.toHostLength - at > 64 ? 64 : A.toHostLength - at);
	A.toHostLength = 0;
}

static void clearPassive(void) {
	A.toGameBoyLength = A.toHostLength = 0;
	A.scheduled = false;
	A.turn = TURN_NONE;
	A.turnByte = -1;
	A.turnAt = 0;
	A.turnWaiting = false;
}

static void resetLink(void) {
	A.link = LINK_ACTIVE;
	A.usBetween = 1000;
	A.bytesPerTransfer = 1;
	A.idle = 0;
	A.hybridGapUs = 0;
	A.hybridGameBoyFirst = false;
	A.transfer.on = false;
	A.freeAt = 0;
	clearPassive();
	setFollower(0xFF);
}

static int takeGameBoyByte(void) {
	if (!A.toGameBoyLength)
		return -1;
	const int b = A.toGameBoy[0];
	memmove(A.toGameBoy, A.toGameBoy + 1, (size_t) --A.toGameBoyLength);
	return b;
}

static void startHybrid(void) {
	clearPassive();
	A.link = LINK_HYBRID;
	if (A.hybridGameBoyFirst) {
		A.turn = TURN_GAMEBOY;
		setFollower(A.idle);
	} else {
		A.turn = TURN_ADAPTER;
		A.turnWaiting = true;
		A.turnAt = now() + US(A.hybridGapUs);
		setFollower(0xFF);
	}
}

static void hybridTurn(uint64_t t) {
	if (A.turn != TURN_ADAPTER || A.turnByte < 0 || t < A.turnAt)
		return;
	const uint8_t in = clockByte((uint8_t) A.turnByte);
	A.turnByte = -1;
	pushToHost(in);
	A.turn = TURN_GAMEBOY;
	const int next = takeGameBoyByte();
	if (next >= 0) {
		A.scheduled = true;
		setFollower(next);
	} else {
		setFollower(A.idle);
	}
}

static void resumeHybrid(void) {
	if (!A.turnWaiting || !A.toGameBoyLength)
		return;
	A.turnWaiting = false;
	A.turnByte = takeGameBoyByte();
	hybridTurn(now());
}

static void linkCommand(const uint8_t* b, int n) {
	const uint8_t* t = b + 1;
	const int tn = n - 1;
	switch (b[0]) {
	case SET_TIMING:
		if (tn < 4)
			break;
		A.usBetween = t[0] | t[1] << 8 | t[2] << 16;
		A.bytesPerTransfer = t[3] < 1 ? 1 : t[3] > 64 ? 64 : t[3];
		break;
	case SET_ACTIVE:
		if (A.link == LINK_ACTIVE)
			break;
		A.link = LINK_ACTIVE;
		A.turn = TURN_NONE;
		setFollower(0xFF);
		break;
	case SET_PASSIVE:
		if (A.link == LINK_PASSIVE)
			break;
		clearPassive();
		A.link = LINK_PASSIVE;
		setFollower(A.idle);
		break;
	case SET_HYBRID:
		if (tn < 5)
			break;
		A.hybridGapUs = (uint32_t) (t[0] | t[1] << 8 | t[2] << 16 | (uint32_t) t[3] << 24);
		A.hybridGameBoyFirst = t[4] != 0;
		startHybrid();
		break;
	case IDLE_BYTE:
		if (tn >= 1)
			A.idle = t[0];
		break;
	case CLEAR_QUEUES:
		A.toGameBoyLength = A.toHostLength = 0;
		break;
	case RESTART:
		if (A.link == LINK_HYBRID)
			startHybrid();
		else if (A.link == LINK_PASSIVE) {
			clearPassive();
			setFollower(A.idle);
		}
		break;
	default:
		break;
	}
}

/* active mode: clocks what's due; true once the whole packet is through */
static bool clockActive(uint64_t t) {
	const uint64_t gap = US(A.usBetween);
	while (A.transfer.index < A.transfer.length && t >= A.transfer.nextAt) {
		A.transfer.replies[A.transfer.index] = clockByte(A.transfer.bytes[A.transfer.index]);
		++A.transfer.index;
		++A.transfer.inChunk;
		if (A.transfer.inChunk >= (int) A.bytesPerTransfer || A.transfer.index == A.transfer.length) {
			A.transfer.inChunk = 0;
			A.transfer.nextAt = t + BYTE_CYCLES + gap;
		} else {
			A.transfer.nextAt = t + BYTE_CYCLES;
		}
	}
	if (A.transfer.index < A.transfer.length || t < A.transfer.nextAt)
		return false;
	A.transfer.on = false;
	A.freeAt = A.transfer.nextAt;
	toHostPacket(A.transfer.replies, A.transfer.length);
	return true;
}

static void linkData(const uint8_t* bytes, int n, uint64_t at) {
	if (A.link == LINK_ACTIVE) {
		A.transfer.on = true;
		memcpy(A.transfer.bytes, bytes, (size_t) n);
		A.transfer.length = n;
		A.transfer.index = A.transfer.inChunk = 0;
		A.transfer.nextAt = at;
		clockActive(now());
		return;
	}
	for (int i = 0; i < n && A.toGameBoyLength < QUEUE; ++i)
		A.toGameBoy[A.toGameBoyLength++] = bytes[i];
	if (A.link == LINK_HYBRID)
		resumeHybrid();
}

static void run(void) {
	const uint64_t t = now();
	for (;;) {
		if (A.transfer.on && !clockActive(t))
			break;
		mutexLock(&A.lock);
		if (!A.itemCount) {
			mutexUnlock(&A.lock);
			break;
		}
		struct HostItem it = A.items[A.itemHead];
		A.itemHead = (A.itemHead + 1) % HOST_ITEMS;
		--A.itemCount;
		if (it.kind == 2 || it.kind == 3) // SetMode drops replies not read yet, as the adapter does
			A.outUsed = 0;
		mutexUnlock(&A.lock);
		switch (it.kind) {
		case 0:
			if (A.mode == MODE_GB_LINK && it.length)
				linkData(it.bytes, it.length, t > A.freeAt ? t : A.freeAt);
			break;
		case 1:
			if (A.mode == MODE_GB_LINK)
				linkCommand(it.bytes, it.length);
			break;
		case 2:
			A.mode = it.length > 1 ? it.bytes[1] : MODE_NONE;
			resetLink();
			break;
		case 3:
			A.mode = MODE_NONE;
			resetLink();
			break;
		}
	}
	if (A.link == LINK_HYBRID)
		hybridTurn(t);
	sendToHost();
}

/* the Game Boy clocked a byte out itself */
static void gameBoyTransfer(uint8_t byte, uint64_t t) {
	if (A.link == LINK_PASSIVE) {
		if (A.scheduled)
			pushToHost(byte);
		A.scheduled = false;
		int next = A.idle;
		const int queued = takeGameBoyByte();
		if (queued >= 0) {
			next = queued;
			A.scheduled = true;
		}
		setFollower(next);
	} else if (A.link == LINK_HYBRID && A.turn == TURN_GAMEBOY) {
		if (A.scheduled)
			pushToHost(byte);
		A.scheduled = false;
		A.turn = TURN_ADAPTER;
		A.turnAt = t + TRANSFER_CYCLES + US(A.hybridGapUs);
		setFollower(0xFF);
		const int queued = takeGameBoyByte();
		if (queued >= 0) {
			A.turnByte = queued;
		} else {
			A.turnByte = -1;
			A.turnWaiting = true;
		}
	}
}

static void schedule(void) {
	int32_t when = TICK_CYCLES;
	const uint64_t t = now();
	if (A.transfer.on && A.transfer.nextAt > t && A.transfer.nextAt - t < (uint64_t) when)
		when = (int32_t) (A.transfer.nextAt - t);
	if (A.link == LINK_HYBRID && A.turn == TURN_ADAPTER && A.turnByte >= 0 && A.turnAt > t &&
	    A.turnAt - t < (uint64_t) when)
		when = (int32_t) (A.turnAt - t);
	if (when < 1)
		when = 1;
	mTimingDeschedule(&A.gb->timing, &A.tick);
	mTimingSchedule(&A.gb->timing, &A.tick, when);
}

static void tickEvent(struct mTiming* timing, void* context, uint32_t late) {
	(void) timing, (void) context, (void) late;
	run();
	schedule();
}

static void masterDoneEvent(struct mTiming* timing, void* context, uint32_t late) {
	(void) timing, (void) context, (void) late;
	gameBoyTransfer(A.masterByte, now());
	run();
	schedule();
}

static bool driverInit(struct GBSIODriver* d) {
	(void) d;
	return true;
}

static void driverDeinit(struct GBSIODriver* d) { (void) d; }

static void driverWriteSB(struct GBSIODriver* d, uint8_t value) { (void) d, (void) value; }

static uint8_t driverWriteSC(struct GBSIODriver* d, uint8_t value) {
	(void) d;
	if ((value & 0x81) == 0x81) {
		// the Game Boy clocks a byte out: it gets the follower byte back
		A.masterByte = A.gb->memory.io[GB_REG_SB];
		A.gb->sio.pendingSB = (uint8_t) (A.follower < 0 ? 0xFF : A.follower);
		const int32_t bitTime = GBSIOCyclesPerTransfer[(value >> 1) & 1] * (2 - (int) A.gb->doubleSpeed);
		mTimingDeschedule(&A.gb->timing, &A.masterDone);
		mTimingSchedule(&A.gb->timing, &A.masterDone, bitTime * 8 + 2);
	}
	return value;
}

void gblGbEmuAttach(struct GB* gb) {
	initLock();
	if (A.attached)
		gblGbEmuDetach(A.gb);
	A.gb = gb;
	A.mode = MODE_NONE;
	resetLink();
	memset(&A.driver, 0, sizeof(A.driver));
	A.driver.init = driverInit;
	A.driver.deinit = driverDeinit;
	A.driver.writeSB = driverWriteSB;
	A.driver.writeSC = driverWriteSC;
	A.tick.context = &A;
	A.tick.name = "GB-Link (emulated)";
	A.tick.callback = tickEvent;
	A.tick.priority = 0x31;
	A.masterDone.context = &A;
	A.masterDone.name = "GB-Link (emulated) follower";
	A.masterDone.callback = masterDoneEvent;
	A.masterDone.priority = 0x32;
	GBSIOSetDriver(&gb->sio, &A.driver);
	mTimingSchedule(&gb->timing, &A.tick, TICK_CYCLES);
	A.attached = true;
}

void gblGbEmuDetach(struct GB* gb) {
	if (!A.attached || gb != A.gb)
		return;
	mTimingDeschedule(&gb->timing, &A.tick);
	mTimingDeschedule(&gb->timing, &A.masterDone);
	GBSIOSetDriver(&gb->sio, NULL);
	A.attached = false;
	A.gb = NULL;
}

/* after a reset or a loaded state, mGBA's timing has forgotten our events */
void gblGbEmuReschedule(void) {
	if (!A.attached)
		return;
	if (!mTimingIsScheduled(&A.gb->timing, &A.tick))
		mTimingSchedule(&A.gb->timing, &A.tick, TICK_CYCLES);
	if (A.gb->sio.driver != &A.driver)
		GBSIOSetDriver(&A.gb->sio, &A.driver);
}

void gblGbEmuClear(void) {
	initLock();
	mutexLock(&A.lock);
	A.itemCount = A.itemHead = 0;
	A.outUsed = 0;
	A.have = A.need = 0;
	mutexUnlock(&A.lock);
}

