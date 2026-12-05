/* SPDX-License-Identifier: GPL-3.0-only
 * Switch 1: the GB-Link plugged straight into the Switch (the USB-C port with an OTG adapter, or the
 * dock's USB ports), through usb:hs, which Atmosphere homebrew can use. The Switch 2's usb:hs is a
 * different service: see gblink-usb2.c.
 */
#ifndef __SWITCH2__
#include "gblink-usb.h"

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BUFFER = 0x1000, MAX_IFS = 16, CDC_CONTROL = 2, CDC_DATA = 10, VENDOR = 0xFF, EP_BULK = 2 };

static const u16 vendors[] = {0x1209, 0x2FE3}; /* firmware 3 and later; older firmware */

static uint64_t now(void* context) {
	(void) context;
	return armTicksToNs(armGetSystemTick()) / 1000000;
}

static void sleepMs(void* context, unsigned ms) {
	(void) context;
	svcSleepThread((u64) ms * 1000000);
}

static void fail(struct GBLUsb* usb, const char* stage, Result rc) {
	usb->stage = stage;
	usb->result = rc;
}

/* 1 done, 0 timed out (the transfer stays posted), -1 failed */
static int waitReport(struct GBLUsb* usb, UsbHsClientEpSession* ep, u32 id, unsigned ms, int* size) {
	Event* e = usbHsEpGetXferEvent(ep);
	Result rc = eventWait(e, (u64) ms * 1000000);
	if (R_FAILED(rc)) {
		if (R_VALUE(rc) == KERNELRESULT(TimedOut))
			return 0;
		usb->result = rc;
		return -1;
	}
	eventClear(e);
	UsbHsXferReport report[4];
	u32 count = 0;
	rc = usbHsEpGetXferReport(ep, report, 4, &count);
	for (u32 i = 0; R_SUCCEEDED(rc) && i < count; ++i) {
		if (report[i].xferId != id)
			continue;
		if (R_FAILED(report[i].res)) {
			usb->result = report[i].res;
			return -1;
		}
		*size = (int) report[i].transferredSize;
		return 1;
	}
	if (R_FAILED(rc)) {
		usb->result = rc;
		return -1;
	}
	return 0;
}

static bool sendUsb(void* context, const void* data, size_t size) {
	struct GBLUsb* usb = context;
	const uint8_t* bytes = data;
	if (usb->broken)
		return false;
	while (size) {
		size_t n;
		UsbHsClientEpSession* ep = &usb->tx;
		const uint8_t* payload = bytes;
		if (usb->web) {
			// GB-Link's WebUSB interface takes bare payloads: commands on endpoint 1, data on the other
			if (size < 5 || bytes[0] != 'G' || bytes[1] != 'B' || bytes[2] > 1)
				return false;
			n = bytes[3] | (size_t) bytes[4] << 8;
			if (size < 5 + n)
				return false;
			ep = bytes[2] ? &usb->tx : &usb->commandTx;
			payload = bytes + 5;
			bytes += 5 + n;
			size -= 5 + n;
		} else {
			n = size > BUFFER ? BUFFER : size;
			bytes += n;
			size -= n;
		}
		memcpy(usb->outBuffer, payload, n);
		u32 id = 0;
		int done = -1;
		usb->stage = "USB send";
		usb->result = usbHsEpPostBufferAsync(ep, usb->outBuffer, (u32) n, 0, &id);
		if (R_FAILED(usb->result) || waitReport(usb, ep, id, 2000, &done) != 1 || done != (int) n) {
			usb->broken = true;
			return false;
		}
	}
	return true;
}

static int receiveUsb(void* context, void* out, size_t max, unsigned ms) {
	struct GBLUsb* usb = context;
	if (usb->broken)
		return -1;
	// whatever's left of the last read first
	if (usb->leftUsed > usb->leftAt) {
		size_t n = usb->leftUsed - usb->leftAt;
		if (n > max)
			n = max;
		memcpy(out, usb->left + usb->leftAt, n);
		usb->leftAt += n;
		return (int) n;
	}
	usb->stage = "USB receive";
	if (!usb->pending) {
		usb->result = usbHsEpPostBufferAsync(&usb->rx, usb->inBuffer, usb->inSize, 0, &usb->inId);
		if (R_FAILED(usb->result)) {
			usb->broken = true;
			return -1;
		}
		usb->pending = true;
	}
	int n = 0;
	const int state = waitReport(usb, &usb->rx, usb->inId, ms, &n);
	if (!state)
		return 0; // the read stays posted for the next call
	usb->pending = false;
	if (state < 0) {
		usb->broken = true;
		return -1;
	}
	if (n <= 0)
		return 0;
	usb->leftAt = usb->leftUsed = 0;
	if (usb->web) {
		// rebuild the serial framing the rest of the app reads
		const uint8_t frame[] = {'G', 'B', 1, (uint8_t) n, (uint8_t) (n >> 8)};
		memcpy(usb->left, frame, sizeof(frame));
		memcpy(usb->left + 5, usb->inBuffer, (size_t) n);
		usb->leftUsed = (size_t) n + 5;
	} else {
		memcpy(usb->left, usb->inBuffer, (size_t) n);
		usb->leftUsed = (size_t) n;
	}
	return receiveUsb(context, out, max, 0);
}

static bool findEndpoints(struct GBLUsb* usb, const UsbHsInterface* data, struct usb_endpoint_descriptor* rx,
                          struct usb_endpoint_descriptor* tx, struct usb_endpoint_descriptor* command) {
	memset(rx, 0, sizeof(*rx));
	memset(tx, 0, sizeof(*tx));
	memset(command, 0, sizeof(*command));
	for (unsigned i = 0; i < 15; ++i) {
		const struct usb_endpoint_descriptor in = data->inf.input_endpoint_descs[i];
		const struct usb_endpoint_descriptor outEp = data->inf.output_endpoint_descs[i];
		if (in.bLength && (in.bmAttributes & 3) == EP_BULK && !rx->bLength)
			*rx = in;
		if (outEp.bLength && (outEp.bmAttributes & 3) == EP_BULK) {
			if (usb->web && outEp.bEndpointAddress == 0x01)
				*command = outEp;
			else if (!tx->bLength)
				*tx = outEp;
		}
	}
	if (usb->web && !command->bLength)
		*command = *tx;
	return rx->bLength && tx->bLength;
}

bool gblUsbOpen(struct GBLUsb* usb, struct GBLWire* wire) {
	memset(usb, 0, sizeof(*usb));
	usb->inBuffer = memalign(BUFFER, BUFFER);
	usb->outBuffer = memalign(BUFFER, BUFFER);
	UsbHsInterface* found = calloc(MAX_IFS, sizeof(UsbHsInterface));
	if (!usb->inBuffer || !usb->outBuffer || !found) {
		free(found);
		fail(usb, "Allocate USB buffers", MAKERESULT(Module_Libnx, LibnxError_OutOfMemory));
		gblUsbClose(usb);
		return false;
	}
	Result rc = usbHsInitialize();
	if (R_FAILED(rc)) {
		free(found);
		fail(usb, "Open USB host", rc);
		gblUsbClose(usb);
		return false;
	}
	usb->hostOpen = true;

	s32 count = 0;
	for (size_t v = 0; v < sizeof(vendors) / sizeof(*vendors) && count <= 0; ++v) {
		UsbHsInterfaceFilter filter = {.Flags = UsbHsInterfaceFilterFlags_idVendor, .idVendor = vendors[v]};
		rc = usbHsQueryAvailableInterfaces(&filter, found, MAX_IFS * sizeof(UsbHsInterface), &count);
		if (R_FAILED(rc))
			count = 0;
	}
	if (count <= 0) {
		free(found);
		fail(usb, "Find the GB-Link", MAKERESULT(Module_Libnx, LibnxError_NotFound));
		gblUsbClose(usb);
		return false;
	}

	// the serial interfaces (CDC control + data), or else the WebUSB one, of the first GB-Link
	int control = -1, data = -1, vendor = -1;
	for (int i = 0; i < count; ++i) {
		if (strcmp(found[i].pathstr, found[0].pathstr))
			continue;
		const u8 c = found[i].inf.interface_desc.bInterfaceClass;
		if (c == CDC_CONTROL && control < 0)
			control = i;
		else if (c == CDC_DATA && data < 0)
			data = i;
		else if (c == VENDOR && vendor < 0)
			vendor = i;
	}
	bool ok = false;
	if (control >= 0 && data >= 0) {
		usb->web = false;
		rc = usbHsAcquireUsbIf(&usb->control, &found[control]);
		usb->controlOpen = R_SUCCEEDED(rc);
		if (usb->controlOpen) {
			rc = usbHsAcquireUsbIf(&usb->data, &found[data]);
			usb->dataOpen = R_SUCCEEDED(rc);
		}
		ok = usb->controlOpen && usb->dataOpen;
		if (!ok)
			fail(usb, "Claim the GB-Link's serial port", rc);
	} else if (vendor >= 0) {
		usb->web = true;
		rc = usbHsAcquireUsbIf(&usb->data, &found[vendor]);
		usb->dataOpen = ok = R_SUCCEEDED(rc);
		if (!ok)
			fail(usb, "Claim the GB-Link", rc);
	} else {
		fail(usb, "Find the GB-Link's interfaces", MAKERESULT(Module_Libnx, LibnxError_NotFound));
	}
	usb->vid = found[0].device_desc.idVendor;
	usb->pid = found[0].device_desc.idProduct;
	usb->bcd = found[0].device_desc.bcdDevice;
	free(found);

	struct usb_endpoint_descriptor rx, tx, command;
	if (ok && !findEndpoints(usb, &usb->data.inf, &rx, &tx, &command)) {
		fail(usb, "Find the GB-Link's endpoints", MAKERESULT(Module_Libnx, LibnxError_NotFound));
		ok = false;
	}
	usb->inSize = usb->web ? 64 : BUFFER;
	if (ok) {
		rc = usbHsIfOpenUsbEp(&usb->data, &usb->rx, 1, BUFFER, &rx);
		usb->rxOpen = R_SUCCEEDED(rc);
		if (usb->rxOpen) {
			rc = usbHsIfOpenUsbEp(&usb->data, &usb->tx, 1, BUFFER, &tx);
			usb->txOpen = R_SUCCEEDED(rc);
		}
		if (usb->txOpen && usb->web && command.bEndpointAddress != tx.bEndpointAddress) {
			rc = usbHsIfOpenUsbEp(&usb->data, &usb->commandTx, 1, BUFFER, &command);
			usb->commandOpen = R_SUCCEEDED(rc);
		} else if (usb->txOpen && usb->web) {
			usb->sameCommand = true;
		}
		ok = usb->rxOpen && usb->txOpen && (!usb->web || usb->commandOpen || usb->sameCommand);
		if (!ok)
			fail(usb, "Open the GB-Link's endpoints", rc);
		if (usb->sameCommand)
			usb->commandTx = usb->tx;
	}
	if (ok && !usb->web) {
		// 115200 8N1, then DTR + RTS: the firmware only sends while the port is open
		const uint8_t coding[] = {0x00, 0xC2, 0x01, 0x00, 0, 0, 8};
		memcpy(usb->outBuffer, coding, sizeof(coding));
		const u8 index = usb->control.inf.inf.interface_desc.bInterfaceNumber;
		u32 size = 0;
		usbHsIfCtrlXfer(&usb->control, 0x21, 0x20, 0, index, sizeof(coding), usb->outBuffer, &size);
		rc = usbHsIfCtrlXfer(&usb->control, 0x21, 0x22, 3, index, 0, usb->outBuffer, &size);
		if (R_FAILED(rc)) {
			fail(usb, "Open the GB-Link's serial port", rc);
			ok = false;
		}
	}
	if (!ok) {
		gblUsbClose(usb);
		return false;
	}
	*wire = (struct GBLWire) {.io = {usb, sendUsb, receiveUsb, now, sleepMs, NULL}};
	return true;
}

void gblUsbClose(struct GBLUsb* usb) {
	if (usb->commandOpen)
		usbHsEpClose(&usb->commandTx);
	if (usb->txOpen)
		usbHsEpClose(&usb->tx);
	if (usb->rxOpen)
		usbHsEpClose(&usb->rx);
	if (usb->dataOpen)
		usbHsIfClose(&usb->data);
	if (usb->controlOpen)
		usbHsIfClose(&usb->control);
	if (usb->hostOpen)
		usbHsExit();
	free(usb->inBuffer);
	free(usb->outBuffer);
	const char* stage = usb->stage;
	const Result result = usb->result;
	memset(usb, 0, sizeof(*usb));
	usb->stage = stage;
	usb->result = result;
}

bool gblUsbPresent(void) {
	if (R_FAILED(usbHsInitialize()))
		return false;
	UsbHsInterface found[4];
	s32 count = 0;
	for (size_t v = 0; v < sizeof(vendors) / sizeof(*vendors) && count <= 0; ++v) {
		UsbHsInterfaceFilter filter = {.Flags = UsbHsInterfaceFilterFlags_idVendor, .idVendor = vendors[v]};
		if (R_FAILED(usbHsQueryAvailableInterfaces(&filter, found, sizeof(found), &count)))
			count = 0;
	}
	usbHsExit();
	return count > 0;
}

const char* gblUsbError(const struct GBLUsb* usb) {
	static char text[160];
	snprintf(text, sizeof(text), "%s failed (0x%08X).", usb->stage ? usb->stage : "USB", usb->result);
	return text;
}
/* ------------------------------------------------------------- the RP2040's bootloader */
/* A GB-Link restarted into its bootloader is the RP2040's boot ROM (2E8A:0003). Its PICOBOOT
 * interface (vendor class, one bulk OUT and one bulk IN endpoint) takes the firmware. */
static struct {
	bool host, iface, out, in;
	UsbHsClientIfSession s;
	UsbHsClientEpSession tx, rx;
	uint8_t* outBuffer;
	uint8_t* inBuffer;
	bool pending;
	u32 inId;
} boot;

void gblUsbRelease(void) {}

static s32 findBoot(UsbHsInterface* found, size_t count) {
	UsbHsInterfaceFilter filter = {.Flags = UsbHsInterfaceFilterFlags_idVendor, .idVendor = 0x2E8A};
	s32 n = 0;
	if (R_FAILED(usbHsQueryAvailableInterfaces(&filter, found, count * sizeof(UsbHsInterface), &n)))
		return 0;
	return n;
}

bool gblUsbBootFind(void) {
	if (boot.iface)
		return true;
	if (R_FAILED(usbHsInitialize()))
		return false;
	UsbHsInterface found[4];
	const s32 n = findBoot(found, 4);
	usbHsExit();
	return n > 0;
}

void gblUsbBootClose(void) {
	if (boot.out)
		usbHsEpClose(&boot.tx);
	if (boot.in)
		usbHsEpClose(&boot.rx);
	if (boot.iface)
		usbHsIfClose(&boot.s);
	if (boot.host)
		usbHsExit();
	free(boot.outBuffer);
	free(boot.inBuffer);
	memset(&boot, 0, sizeof(boot));
}

bool gblUsbBootOpen(char* error, size_t size) {
	if (boot.iface)
		return true;
	boot.outBuffer = memalign(BUFFER, BUFFER);
	boot.inBuffer = memalign(BUFFER, BUFFER);
	Result rc = usbHsInitialize();
	boot.host = R_SUCCEEDED(rc);
	UsbHsInterface found[4];
	s32 n = boot.host ? findBoot(found, 4) : 0;
	int pick = -1;
	for (s32 i = 0; i < n; ++i)
		if (found[i].inf.interface_desc.bInterfaceClass == VENDOR)
			pick = i;
	if (!boot.outBuffer || !boot.inBuffer || pick < 0) {
		snprintf(error, size, "The GB-Link's bootloader isn't there (0x%08X).", rc);
		gblUsbBootClose();
		return false;
	}
	rc = usbHsAcquireUsbIf(&boot.s, &found[pick]);
	boot.iface = R_SUCCEEDED(rc);
	struct usb_endpoint_descriptor in = {0}, out = {0};
	for (unsigned i = 0; boot.iface && i < 15; ++i) {
		const struct usb_endpoint_descriptor a = boot.s.inf.inf.input_endpoint_descs[i];
		const struct usb_endpoint_descriptor b = boot.s.inf.inf.output_endpoint_descs[i];
		if (a.bLength && (a.bmAttributes & 3) == EP_BULK && !in.bLength)
			in = a;
		if (b.bLength && (b.bmAttributes & 3) == EP_BULK && !out.bLength)
			out = b;
	}
	if (boot.iface && in.bLength && out.bLength) {
		boot.out = R_SUCCEEDED(rc = usbHsIfOpenUsbEp(&boot.s, &boot.tx, 1, BUFFER, &out));
		if (boot.out)
			boot.in = R_SUCCEEDED(rc = usbHsIfOpenUsbEp(&boot.s, &boot.rx, 1, BUFFER, &in));
	}
	if (!boot.out || !boot.in) {
		snprintf(error, size, "Couldn't open the GB-Link's bootloader (0x%08X).", rc);
		gblUsbBootClose();
		return false;
	}
	return true;
}

static int bootWait(UsbHsClientEpSession* ep, u32 id, unsigned ms) {
	struct GBLUsb scratch = {0};
	int size = -1;
	const int state = waitReport(&scratch, ep, id, ms, &size);
	return state == 1 ? size : state == 0 ? -2 : -1;
}

bool gblUsbBootSend(const void* data, size_t size, unsigned ms) {
	if (!boot.out || !size || size > BUFFER)
		return false;
	memcpy(boot.outBuffer, data, size);
	u32 id = 0;
	if (R_FAILED(usbHsEpPostBufferAsync(&boot.tx, boot.outBuffer, (u32) size, 0, &id)))
		return false;
	return bootWait(&boot.tx, id, ms) == (int) size;
}

int gblUsbBootReceive(void* data, size_t max, unsigned ms) {
	if (!boot.in)
		return -1;
	if (!boot.pending) {
		if (R_FAILED(usbHsEpPostBufferAsync(&boot.rx, boot.inBuffer, 64, 0, &boot.inId)))
			return -1;
		boot.pending = true;
	}
	const int n = bootWait(&boot.rx, boot.inId, ms);
	if (n == -2)
		return -1; // still posted for next time
	boot.pending = false;
	if (n < 0)
		return -1;
	const size_t take = (size_t) n > max ? max : (size_t) n;
	memcpy(data, boot.inBuffer, take);
	return (int) take;
}
#endif
