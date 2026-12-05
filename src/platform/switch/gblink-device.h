/* SPDX-License-Identifier: GPL-3.0-only
 * The GB-Link plugged into the console's own USB (the USB-C port, or a USB port on the dock):
 * gblink-usb.c on the Switch 1, gblink-usb2.c on the Switch 2.
 */
#ifndef GBLINK_DEVICE_H
#define GBLINK_DEVICE_H

#include <switch.h>
#include "gblink-wire.h"

struct GBLUsb;

struct GBLDevice {
	bool open;
	struct GBLUsb* usb;
	uint16_t vid, pid; /* the GB-Link's USB ids (1209:B011 is firmware 3 and newer) */
	bool outdated; /* found, but not running GB-Link firmware 3.0.0 */
	char detail[320];
};

/* the one GB-Link firmware this app runs with: 3.0.0 (USB 1209:B011, bcdDevice 0x0300), which it
 * can install itself (gblink-update.c) */
#define GBL_FIRMWARE_VID 0x1209
#define GBL_FIRMWARE_PID 0xB011
#define GBL_FIRMWARE_BCD 0x0300
bool gblDeviceFirmwareOk(uint16_t vid, uint16_t pid, uint16_t bcd);
void gblDeviceFirmwareName(uint16_t vid, uint16_t pid, uint16_t bcd, char* out, size_t size);

/* Finds the GB-Link, opens it and fills in the wire's I/O. Call from one thread at a time. */
bool gblDeviceOpen(struct GBLDevice*, struct GBLWire*);
void gblDeviceClose(struct GBLDevice*);
/* the GB-Link stopped answering (unplugged) */
bool gblDeviceBroken(const struct GBLDevice*);
/* the last error, for the player */
const char* gblDeviceError(const struct GBLDevice*);
/* finds the GB-Link, and says what it found */
const char* gblDeviceDiagnose(char* summary, size_t size);
#endif
