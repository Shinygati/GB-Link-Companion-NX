/* SPDX-License-Identifier: GPL-3.0-only
 * The GB-Link on the Switch's own USB: Switch 1 in gblink-usb.c, Switch 2 in gblink-usb2.c.
 */
#ifndef GBLINK_USB_H
#define GBLINK_USB_H

#ifndef __SWITCH2__
#include <switch.h>
#include "gblink-wire.h"

struct GBLUsb {
	UsbHsClientIfSession control, data;
	UsbHsClientEpSession rx, tx, commandTx;
	bool hostOpen, controlOpen, dataOpen, rxOpen, txOpen, commandOpen, sameCommand;
	uint8_t* inBuffer;
	uint8_t* outBuffer;
	u32 inSize, inId;
	uint8_t left[0x1000 + 8]; /* a read the caller hasn't taken all of */
	size_t leftAt, leftUsed;
	bool pending, web, broken;
	u16 vid, pid, bcd; /* bcd: the firmware version (0x0300 is 3.0.0) */
	const char* stage;
	Result result;
};

/* opens the first GB-Link on USB and fills in the wire's I/O */
bool gblUsbOpen(struct GBLUsb*, struct GBLWire*);
void gblUsbClose(struct GBLUsb*);
/* is a GB-Link plugged in? */
bool gblUsbPresent(void);
const char* gblUsbError(const struct GBLUsb*);
#else
/* Switch 2: the same calls over the Switch 2's usb:hs (gblink-usb2.c) */
#include <switch.h>
#include "gblink-wire.h"

struct GBLUsb {
	uint8_t left[64 + 8]; /* a read the caller hasn't taken all of */
	size_t leftAt, leftUsed;
	bool web, broken;
	u16 vid, pid, bcd;
	const char* stage;
	Result result;
};

bool gblUsbOpen(struct GBLUsb*, struct GBLWire*);
void gblUsbClose(struct GBLUsb*);
bool gblUsbPresent(void);
const char* gblUsbError(const struct GBLUsb*);
#endif

/* Both: let the GB-Link go (before it restarts into its bootloader) */
void gblUsbRelease(void);
/* the RP2040 bootloader a GB-Link restarts into, for a firmware update: its PICOBOOT interface */
bool gblUsbBootFind(void);
bool gblUsbBootOpen(char* error, size_t size);
bool gblUsbBootSend(const void* data, size_t size, unsigned ms);
/* bytes read (0: a zero-length packet), -1 failed or timed out */
int gblUsbBootReceive(void* data, size_t max, unsigned ms);
void gblUsbBootClose(void);

#endif
