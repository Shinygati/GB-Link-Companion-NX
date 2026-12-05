/* SPDX-License-Identifier: GPL-3.0-only
 * Switch 2: the GB-Link plugged straight into the console, through usb:hs.
 *
 * The Switch 2's usb:hs is a different service from the Switch 1's (so libnx's usbHs calls fail on
 * it). Its shape here follows the notes of USB Tool for Switch 2 (github.com/ignotusbucius/usbtool-ns2)
 * and nx2-flow's USB drive reader (github.com/Olmectron/nx2-flow); the code is written anew:
 *
 *   control  ConvertCurrentObjectToDomain on our own session
 *   root  0  OpenClientSession: raw 0x28 = a 0x20-byte interface filter, then a u64 0;
 *            a copy of CUR_PROCESS_HANDLE; out: the client object
 *   client 0 GetStateChangeEvent: a handle
 *   client 1 QueryAvailableInterface: out pointer buffer, a 0x128-byte profile (+0 id, +0x18 device
 *            descriptor, +0x2a interface descriptor, +0x36 30 x {present, endpoint descriptor})
 *   client 2 AcquireInterface(u32 id): out the interface object
 *   iface  4 OpenEndpoint({u8 address, 3 pad, u32 max URBs}): out an endpoint object
 *   ep     0 BindBuffer({u32 data size, u32 report size, u64 data}), with a copy of a transfer
 *            memory over the report page. Once per endpoint object.
 *   ep     1 the completion event
 *   ep     2 BatchBufferAsync({u32 offset, u32 0}, in pointer: u32 size per URB): out u32 id
 *   ep     3 Cancel(u32 id)
 *   A finished URB leaves a 0x18-byte report on the report page: +0 a non-zero id (written last),
 *   +4 the result, +0x10 the bytes moved. Zeroing +0 frees the slot.
 *
 * The GB-Link's vendor (WebUSB) interface is the one used: it needs no control transfers (which
 * aren't known on this service), only its bulk endpoints (GB-Link firmware's usbLayer):
 *   OUT 0x01 commands, IN 0x81 status (2 bytes), OUT 0x02 data, IN 0x82 data, 64-byte packets.
 * The filter asks for that interface of a GB-Link (its vendor id) only, so nothing else (a
 * controller, a drive) is ever taken.
 *
 * The session, the interface and its endpoints stay open for the rest of the app once the GB-Link
 * is found: each endpoint object can be bound only once, and closing the client re-enumerates the
 * device. They're let go only when the GB-Link stops answering (unplugged).
 */
#ifdef __SWITCH2__
#include "gblink-usb.h"

#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROFILE_SIZE 0x128
#define PAGE 0x1000u
#define REPORT_SLOT 0x18
#define SLOTS 4
#define PACKET 64

static const u16 vendors[] = {0x1209, 0x2FE3}; /* firmware 3 and later; older firmware */

typedef struct {
	u8 present, pad;
	u16 value;
} Filter16;
typedef struct {
	u8 present, value;
} Filter8;
typedef struct {
	Filter16 vid, pid, bcdMin, bcdMax;
	Filter8 devClass, devSubclass, devProtocol;
	Filter8 ifClass, ifSubclass, ifProtocol;
	u8 tail[4];
	u64 arg;
} OpenClientIn;
_Static_assert(sizeof(OpenClientIn) == 0x28, "usb:hs filter");

struct Ep {
	Service s;
	u8 addr;
	u8* data;
	u32 size;
	u8* ring;
	TransferMemory tm;
	bool tmMade, bound, posted;
	u32 xferId;
	Handle event;
};

static struct {
	Service root, client, iface;
	Handle state;
	bool rootOpen, clientOpen, attached, boot;
	u16 clientVid; /* the vendor id the client asks for */
	u16 bcd;       /* the GB-Link's bcdDevice: its firmware version */
	u16 vid, pid;
	u32 id;
	struct Ep command, dataOut, status, dataIn;
	FILE* log;
} hs = {.state = INVALID_HANDLE};

static void hsLog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void hsLog(const char* fmt, ...) {
	if (!hs.log)
		hs.log = fopen("sdmc:/switch/GB-Link/usb-log.txt", "w");
	if (!hs.log)
		return;
	fprintf(hs.log, "%8llu ", (unsigned long long) (armTicksToNs(armGetSystemTick()) / 1000000));
	va_list args;
	va_start(args, fmt);
	vfprintf(hs.log, fmt, args);
	va_end(args);
	fputc('\n', hs.log);
	fflush(hs.log);
}

static u16 rd16(const u8* p) { u16 v; memcpy(&v, p, 2); return v; }
static u32 rd32(const u8* p) { u32 v; memcpy(&v, p, 4); return v; }
static u64 rd64(const u8* p) { u64 v; memcpy(&v, p, 8); return v; }

static Handle replyHandle(void) {
	HipcResponse r = hipcParseResponse(armGetTls());
	if (r.num_copy_handles + r.num_move_handles != 1)
		return INVALID_HANDLE;
	return r.num_copy_handles ? r.copy_handles[0] : r.move_handles[0];
}

static bool isObject(Service* s) { return serviceIsDomainSubservice(s) && s->session == hs.root.session; }

static uint64_t now(void* context) {
	(void) context;
	return armTicksToNs(armGetSystemTick()) / 1000000;
}

static void sleepMs(void* context, unsigned ms) {
	(void) context;
	svcSleepThread((u64) ms * 1000000);
}

/* ------------------------------------------------------------------- the session */
static void closeClient(void) {
	if (hs.state != INVALID_HANDLE)
		svcCloseHandle(hs.state);
	hs.state = INVALID_HANDLE;
	if (hs.clientOpen)
		serviceClose(&hs.client);
	hs.clientOpen = false;
}

static bool openRoot(Result* rc) {
	if (hs.rootOpen)
		return true;
	*rc = smGetService(&hs.root, "usb:hs");
	hsLog("usb:hs open rc=0x%x", *rc);
	if (R_FAILED(*rc))
		return false;
	*rc = serviceConvertToDomain(&hs.root);
	if (R_FAILED(*rc) || !hs.root.object_id) {
		hsLog("usb:hs domain rc=0x%x", *rc);
		serviceClose(&hs.root);
		if (R_SUCCEEDED(*rc))
			*rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
		return false;
	}
	hs.rootOpen = true;
	return true;
}

/* a client for one vendor id's vendor interface; waits a little for it to be offered */
static bool openClient(u16 vid, Result* rc) {
	closeClient();
	OpenClientIn in = {0};
	in.vid.present = 1, in.vid.value = vid;
	in.ifClass.present = 1, in.ifClass.value = 0xFF;
	*rc = serviceDispatchIn(&hs.root, 0, in, .in_num_handles = 1, .in_handles = {CUR_PROCESS_HANDLE},
	                        .out_num_objects = 1, .out_objects = &hs.client);
	if (R_FAILED(*rc) || !isObject(&hs.client)) {
		hsLog("usb:hs client %04x rc=0x%x", vid, *rc);
		if (R_SUCCEEDED(*rc))
			*rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
		return false;
	}
	hs.clientOpen = true;
	hs.clientVid = vid;
	Result r = serviceDispatch(&hs.client, 0);
	if (R_SUCCEEDED(r))
		hs.state = replyHandle();
	if (hs.state != INVALID_HANDLE && R_SUCCEEDED(svcWaitSynchronizationSingle(hs.state, 300000000ull)))
		svcResetSignal(hs.state);
	return true;
}

/* the offered GB-Link interface's profile; false when none is offered */
static bool query(u8* profile) {
	memset(profile, 0, PROFILE_SIZE);
	Result rc = serviceDispatch(&hs.client, 1,
	                            .buffer_attrs = {SfBufferAttr_Out | SfBufferAttr_HipcPointer | SfBufferAttr_FixedSize},
	                            .buffers = {{profile, PROFILE_SIZE}});
	return R_SUCCEEDED(rc) && rd32(profile);
}

/* finds a device of one of these vendor ids (its vendor interface) and keeps its client open */
static bool findOf(u8* profile, const u16* vids, size_t count, Result* rc) {
	if (!openRoot(rc))
		return false;
	for (size_t v = 0; hs.clientOpen && v < count; ++v)
		if (hs.clientVid == vids[v] && query(profile))
			return true;
	for (size_t v = 0; v < count; ++v) {
		if (!openClient(vids[v], rc))
			return false;
		if (query(profile))
			return true;
	}
	*rc = MAKERESULT(Module_Libnx, LibnxError_NotFound);
	return false;
}

static bool find(u8* profile, Result* rc) { return findOf(profile, vendors, sizeof(vendors) / sizeof(*vendors), rc); }

/* ------------------------------------------------------------------- endpoints */
static bool epOpen(struct Ep* e, u8 addr, u32 size, Result* rc) {
	memset(e, 0, sizeof(*e));
	e->event = INVALID_HANDLE;
	e->addr = addr;
	struct {
		u8 addr, pad[3];
		u32 maxUrb;
	} in = {addr, {0}, SLOTS};
	*rc = serviceDispatchIn(&hs.iface, 4, in, .out_num_objects = 1, .out_objects = &e->s);
	if (R_FAILED(*rc) || !isObject(&e->s)) {
		hsLog("usb:hs open endpoint 0x%02x rc=0x%x", addr, *rc);
		if (R_SUCCEEDED(*rc))
			*rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
		return false;
	}
	e->size = size;
	e->data = memalign(PAGE, size);
	e->ring = memalign(PAGE, PAGE);
	if (!e->data || !e->ring) {
		*rc = MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
		return false;
	}
	memset(e->data, 0, size);
	memset(e->ring, 0, PAGE);
	*rc = tmemCreateFromMemory(&e->tm, e->ring, PAGE, Perm_Rw);
	if (R_FAILED(*rc))
		return false;
	e->tmMade = true;
	struct {
		u32 dataSize, reportSize;
		u64 data;
	} bind = {size, PAGE, (u64) (uintptr_t) e->data};
	*rc = serviceDispatchIn(&e->s, 0, bind, .in_num_handles = 1, .in_handles = {e->tm.handle});
	hsLog("usb:hs bind 0x%02x rc=0x%x", addr, *rc);
	if (R_FAILED(*rc))
		return false;
	e->bound = true;
	*rc = serviceDispatch(&e->s, 1);
	if (R_SUCCEEDED(*rc))
		e->event = replyHandle();
	return e->event != INVALID_HANDLE;
}

static void epClose(struct Ep* e) {
	if (e->posted && serviceIsActive(&e->s)) {
		// a read still waiting: cancel it, and keep its buffers if it won't say it's done
		const u32 id = e->xferId;
		serviceDispatchIn(&e->s, 3, id);
		if (e->event != INVALID_HANDLE && R_SUCCEEDED(svcWaitSynchronizationSingle(e->event, 500000000ull)))
			e->posted = false;
	}
	if (serviceIsActive(&e->s))
		serviceClose(&e->s);
	if (e->tmMade)
		tmemClose(&e->tm);
	if (e->event != INVALID_HANDLE)
		svcCloseHandle(e->event);
	if (!e->posted) {
		free(e->data);
		free(e->ring);
	}
	memset(e, 0, sizeof(*e));
	e->event = INVALID_HANDLE;
}

/* the finished URB's report: 1 found, 0 none yet; *bad is its result */
static int reap(struct Ep* e, Result* bad, u32* moved) {
	volatile u8* ring = e->ring;
	for (u32 i = 0; i < SLOTS; ++i) {
		volatile u32* word = (volatile u32*) (ring + i * REPORT_SLOT);
		if (!*word)
			continue;
		__atomic_thread_fence(__ATOMIC_ACQUIRE);
		u8 raw[REPORT_SLOT];
		for (u32 k = 0; k < REPORT_SLOT; ++k)
			raw[k] = ring[i * REPORT_SLOT + k];
		*bad = rd32(raw + 4);
		*moved = (u32) rd64(raw + 0x10);
		__atomic_thread_fence(__ATOMIC_SEQ_CST);
		*word = 0;
		__atomic_thread_fence(__ATOMIC_SEQ_CST);
		return 1;
	}
	return 0;
}

/* one URB of size bytes from the endpoint's buffer */
static bool epPost(struct Ep* e, u32 size, Result* rc) {
	armDCacheFlush(e->data, size);
	svcResetSignal(e->event);
	u32 sizes[1] = {size};
	struct {
		u32 offset, zero;
	} in = {0, 0};
	u32 id = 0;
	*rc = serviceDispatchInOut(&e->s, 2, in, id, .buffer_attrs = {SfBufferAttr_In | SfBufferAttr_HipcPointer},
	                           .buffers = {{sizes, sizeof(sizes)}});
	if (R_FAILED(*rc)) {
		hsLog("usb:hs post 0x%02x %u rc=0x%x", e->addr, size, *rc);
		return false;
	}
	e->posted = true;
	e->xferId = id;
	return true;
}

static void detach(void) {
	if (!hs.attached)
		return;
	epClose(&hs.command);
	epClose(&hs.dataOut);
	epClose(&hs.status);
	epClose(&hs.dataIn);
	if (serviceIsActive(&hs.iface))
		serviceClose(&hs.iface);
	hs.attached = hs.boot = false;
}

/* the GB-Link stopped answering: let its interface go, and wait for one that's plugged in again */
static void broken(struct GBLUsb* usb) {
	usb->broken = true;
	hsLog("usb: the GB-Link stopped answering (%s 0x%x)", usb->stage ? usb->stage : "-", usb->result);
	detach();
	closeClient();
}

static bool attach(struct GBLUsb* usb) {
	if (hs.attached && !hs.boot)
		return true;
	if (hs.attached) {
		detach();
		closeClient();
	}
	u8 profile[PROFILE_SIZE] __attribute__((aligned(16)));
	Result rc = 0;
	usb->stage = "Find the GB-Link";
	if (!find(profile, &rc)) {
		usb->result = rc;
		return false;
	}
	hs.id = rd32(profile);
	hs.vid = rd16(profile + 0x18 + 8);
	hs.pid = rd16(profile + 0x18 + 10);
	hs.bcd = rd16(profile + 0x18 + 12);
	bool have[4] = {false};
	static const u8 addrs[4] = {0x01, 0x02, 0x81, 0x82};
	for (int i = 0; i < 30; ++i) {
		const u8* e = profile + 0x36 + 8 * i;
		if (!e[0] || e[2] != 5 || (e[4] & 3) != 2)
			continue;
		for (int k = 0; k < 4; ++k)
			have[k] |= e[3] == addrs[k];
	}
	hsLog("usb: GB-Link id=%u %04x:%04x endpoints %d%d%d%d", hs.id, hs.vid, hs.pid, have[0], have[1], have[2], have[3]);
	if (!have[0] || !have[1] || !have[2] || !have[3]) {
		usb->stage = "Find the GB-Link's endpoints (update its firmware)";
		usb->result = MAKERESULT(Module_Libnx, LibnxError_NotFound);
		return false;
	}
	usb->stage = "Claim the GB-Link";
	rc = serviceDispatchIn(&hs.client, 2, hs.id, .out_num_objects = 1, .out_objects = &hs.iface);
	if (R_FAILED(rc) || !isObject(&hs.iface)) {
		usb->result = R_FAILED(rc) ? rc : MAKERESULT(Module_Libnx, LibnxError_BadInput);
		hsLog("usb:hs acquire rc=0x%x", rc);
		return false;
	}
	hs.attached = true;
	usb->stage = "Open the GB-Link's endpoints";
	if (!epOpen(&hs.command, 0x01, PAGE, &rc) || !epOpen(&hs.dataOut, 0x02, PAGE, &rc) ||
	    !epOpen(&hs.status, 0x81, PAGE, &rc) || !epOpen(&hs.dataIn, 0x82, PAGE, &rc)) {
		usb->result = rc;
		detach();
		return false;
	}
	return true;
}

/* ------------------------------------------------------------------- the wire */
static bool sendUsb(void* context, const void* data, size_t size) {
	struct GBLUsb* usb = context;
	const uint8_t* bytes = data;
	if (usb->broken || !hs.attached)
		return false;
	while (size) {
		// GB-Link's vendor interface takes bare payloads: commands on 0x01, data on 0x02
		if (size < 5 || bytes[0] != 'G' || bytes[1] != 'B' || bytes[2] > 1)
			return false;
		size_t n = bytes[3] | (size_t) bytes[4] << 8;
		if (size < 5 + n || n > PAGE)
			return false;
		struct Ep* e = bytes[2] ? &hs.dataOut : &hs.command;
		memcpy(e->data, bytes + 5, n);
		bytes += 5 + n;
		size -= 5 + n;
		if (!n)
			continue;
		usb->stage = "USB send";
		if (!epPost(e, (u32) n, &usb->result)) {
			broken(usb);
			return false;
		}
		Result bad = 0;
		u32 moved = 0;
		const u64 end = armGetSystemTick() + armNsToTicks(2000000000ull);
		int got = 0;
		while (!(got = reap(e, &bad, &moved))) {
			const u64 t = armGetSystemTick();
			if (t >= end || R_FAILED(svcWaitSynchronizationSingle(e->event, armTicksToNs(end - t))))
				break;
			svcResetSignal(e->event);
		}
		if (!got) {
			usb->result = MAKERESULT(Module_Libnx, LibnxError_Timeout);
			broken(usb);
			return false;
		}
		e->posted = false;
		if (bad || moved != n) {
			usb->result = bad ? bad : MAKERESULT(Module_Libnx, LibnxError_IoError);
			broken(usb);
			return false;
		}
	}
	return true;
}

/* takes a finished read of either IN endpoint into usb->left, as the serial framing; 1 took one */
static int collect(struct GBLUsb* usb) {
	struct Ep* eps[2] = {&hs.status, &hs.dataIn};
	for (int i = 0; i < 2; ++i) {
		struct Ep* e = eps[i];
		Result bad = 0;
		u32 moved = 0;
		if (!e->posted || !reap(e, &bad, &moved))
			continue;
		e->posted = false;
		if (bad) {
			usb->stage = "USB receive";
			usb->result = bad;
			return -1;
		}
		if (!moved || moved > PACKET)
			continue;
		armDCacheFlush(e->data, PACKET);
		const uint8_t frame[] = {'G', 'B', (uint8_t) (e == &hs.status ? 2 : 1), (uint8_t) moved, 0};
		memcpy(usb->left, frame, sizeof(frame));
		memcpy(usb->left + 5, e->data, moved);
		usb->leftAt = 0;
		usb->leftUsed = moved + 5;
		return 1;
	}
	return 0;
}

static int receiveUsb(void* context, void* out, size_t max, unsigned ms) {
	struct GBLUsb* usb = context;
	if (usb->broken || !hs.attached)
		return -1;
	const u64 end = armGetSystemTick() + armNsToTicks((u64) ms * 1000000);
	for (;;) {
		// whatever's left of the last read first
		if (usb->leftUsed > usb->leftAt) {
			size_t n = usb->leftUsed - usb->leftAt;
			if (n > max)
				n = max;
			memcpy(out, usb->left + usb->leftAt, n);
			usb->leftAt += n;
			return (int) n;
		}
		// a read always waits on both IN endpoints
		usb->stage = "USB receive";
		if ((!hs.status.posted && !epPost(&hs.status, PACKET, &usb->result)) ||
		    (!hs.dataIn.posted && !epPost(&hs.dataIn, PACKET, &usb->result))) {
			broken(usb);
			return -1;
		}
		const int got = collect(usb);
		if (got < 0) {
			broken(usb);
			return -1;
		}
		if (got)
			continue;
		const u64 t = armGetSystemTick();
		if (t >= end)
			return 0; // the reads stay posted for the next call
		const Handle handles[2] = {hs.status.event, hs.dataIn.event};
		s32 index = 0;
		if (R_SUCCEEDED(svcWaitSynchronization(&index, handles, 2, armTicksToNs(end - t))))
			svcResetSignal(handles[index]);
	}
}

bool gblUsbOpen(struct GBLUsb* usb, struct GBLWire* wire) {
	memset(usb, 0, sizeof(*usb));
	if (!attach(usb))
		return false;
	usb->vid = hs.vid;
	usb->pid = hs.pid;
	usb->bcd = hs.bcd;
	usb->web = true;
	// anything the GB-Link sent while nobody was listening is stale
	while (collect(usb) > 0)
		;
	usb->leftAt = usb->leftUsed = 0;
	*wire = (struct GBLWire) {.io = {usb, sendUsb, receiveUsb, now, sleepMs, NULL}};
	return true;
}

void gblUsbClose(struct GBLUsb* usb) {
	// the interface stays claimed for the next time (see the top)
	const char* stage = usb->stage;
	const Result result = usb->result;
	memset(usb, 0, sizeof(*usb));
	usb->stage = stage;
	usb->result = result;
}

bool gblUsbPresent(void) {
	if (hs.attached && !hs.boot)
		return true;
	u8 profile[PROFILE_SIZE] __attribute__((aligned(16)));
	Result rc = 0;
	return find(profile, &rc);
}

const char* gblUsbError(const struct GBLUsb* usb) {
	static char text[160];
	snprintf(text, sizeof(text), "%s failed (0x%08X).", usb->stage ? usb->stage : "USB", usb->result);
	return text;
}

/* ------------------------------------------------------------- the RP2040's bootloader */
/* A GB-Link restarted into its bootloader is the RP2040's boot ROM (2E8A:0003). Its PICOBOOT
 * interface (vendor class, one bulk OUT and one bulk IN endpoint) takes the firmware. */
void gblUsbRelease(void) {
	detach();
	closeClient();
}

bool gblUsbBootFind(void) {
	if (hs.attached && hs.boot)
		return true;
	u8 profile[PROFILE_SIZE] __attribute__((aligned(16)));
	Result rc = 0;
	static const u16 boot[] = {0x2E8A};
	return findOf(profile, boot, 1, &rc);
}

bool gblUsbBootOpen(char* error, size_t size) {
	if (hs.attached && hs.boot)
		return true;
	gblUsbRelease();
	u8 profile[PROFILE_SIZE] __attribute__((aligned(16)));
	Result rc = 0;
	static const u16 boot[] = {0x2E8A};
	if (!findOf(profile, boot, 1, &rc)) {
		snprintf(error, size, "The GB-Link's bootloader isn't there (0x%08X).", rc);
		return false;
	}
	u8 out = 0, in = 0;
	for (int i = 0; i < 30; ++i) {
		const u8* e = profile + 0x36 + 8 * i;
		if (!e[0] || e[2] != 5 || (e[4] & 3) != 2)
			continue;
		if ((e[3] & 0x80) && !in)
			in = e[3];
		else if (!(e[3] & 0x80) && !out)
			out = e[3];
	}
	hs.id = rd32(profile);
	hsLog("usb: bootloader id=%u %04x:%04x out=0x%02x in=0x%02x", hs.id, rd16(profile + 0x18 + 8),
	      rd16(profile + 0x18 + 10), out, in);
	if (!out || !in) {
		snprintf(error, size, "The bootloader has no PICOBOOT endpoints.");
		return false;
	}
	rc = serviceDispatchIn(&hs.client, 2, hs.id, .out_num_objects = 1, .out_objects = &hs.iface);
	if (R_FAILED(rc) || !isObject(&hs.iface)) {
		snprintf(error, size, "Couldn't claim the bootloader (0x%08X).", rc);
		return false;
	}
	hs.attached = hs.boot = true;
	if (!epOpen(&hs.command, out, PAGE, &rc) || !epOpen(&hs.dataIn, in, PAGE, &rc)) {
		snprintf(error, size, "Couldn't open the bootloader's endpoints (0x%08X).", rc);
		gblUsbRelease();
		return false;
	}
	return true;
}

static bool waitDone(struct Ep* e, unsigned ms, u32* moved) {
	Result bad = 0;
	const u64 end = armGetSystemTick() + armNsToTicks((u64) ms * 1000000);
	while (!reap(e, &bad, moved)) {
		const u64 t = armGetSystemTick();
		if (t >= end || R_FAILED(svcWaitSynchronizationSingle(e->event, armTicksToNs(end - t))))
			return false; // left posted: closing cancels it
		svcResetSignal(e->event);
	}
	e->posted = false;
	return !bad;
}

bool gblUsbBootSend(const void* data, size_t size, unsigned ms) {
	if (!hs.attached || !hs.boot || !size || size > PAGE)
		return false;
	Result rc = 0;
	u32 moved = 0;
	memcpy(hs.command.data, data, size);
	if (!epPost(&hs.command, (u32) size, &rc) || !waitDone(&hs.command, ms, &moved) || moved != size) {
		hsLog("usb: bootloader send %u failed (rc 0x%x, moved %u)", (unsigned) size, rc, moved);
		return false;
	}
	return true;
}

int gblUsbBootReceive(void* data, size_t max, unsigned ms) {
	if (!hs.attached || !hs.boot)
		return -1;
	Result rc = 0;
	u32 moved = 0;
	if (!hs.dataIn.posted && !epPost(&hs.dataIn, PACKET, &rc))
		return -1;
	if (!waitDone(&hs.dataIn, ms, &moved)) {
		hsLog("usb: bootloader receive failed (rc 0x%x)", rc);
		return -1;
	}
	armDCacheFlush(hs.dataIn.data, PACKET);
	if (moved > max)
		moved = (u32) max;
	memcpy(data, hs.dataIn.data, moved);
	return (int) moved;
}

void gblUsbBootClose(void) { gblUsbRelease(); }
#endif
