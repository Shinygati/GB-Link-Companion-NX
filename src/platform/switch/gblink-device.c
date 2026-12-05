/* SPDX-License-Identifier: GPL-3.0-only
 * The GB-Link on the console's own USB (see gblink-device.h).
 */
#include "gblink-device.h"
#include "gblink-usb.h"
#include "gblink-ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __SWITCH2__
#define PLUG_IN "Plug it into the Switch 2's USB-C port or a USB port on the dock."
#else
#define PLUG_IN "Plug it into the Switch's USB-C port (with a USB-C OTG adapter) or a USB port on the dock."
#endif

bool gblDeviceOpen(struct GBLDevice* d, struct GBLWire* wire) {
	memset(d, 0, sizeof(*d));
	if (!gblUsbPresent()) {
		snprintf(d->detail, sizeof(d->detail), "No GB-Link found. " PLUG_IN);
		return false;
	}
	d->usb = calloc(1, sizeof(*d->usb));
	if (d->usb && gblUsbOpen(d->usb, wire)) {
		d->vid = d->usb->vid;
		d->pid = d->usb->pid;
		// GB-Link firmware 3.0.0 only: it's what this app is made and tested for
		if (!gblDeviceFirmwareOk(d->vid, d->pid, d->usb->bcd)) {
			char version[24];
			gblDeviceFirmwareName(d->vid, d->pid, d->usb->bcd, version, sizeof(version));
			snprintf(d->detail, sizeof(d->detail), "This GB-Link has firmware %s, and " GBL_APP_NAME " needs GB-Link "
			         "firmware 3.0.0. Install it from Settings -> Install GB-Link firmware 3.0.0 (it comes with the app).",
			         version);
			d->outdated = true;
			gblUsbClose(d->usb);
			free(d->usb);
			d->usb = NULL;
			return false;
		}
		d->open = true;
		return true;
	}
	snprintf(d->detail, sizeof(d->detail), "The GB-Link is plugged in, but it couldn't be opened: %s Unplug it, "
	         "plug it back in and try again.", d->usb ? gblUsbError(d->usb) : "out of memory.");
	free(d->usb);
	d->usb = NULL;
	return false;
}

void gblDeviceClose(struct GBLDevice* d) {
	if (d->usb) {
		gblUsbClose(d->usb);
		free(d->usb);
		d->usb = NULL;
	}
	d->open = false;
}

bool gblDeviceFirmwareOk(uint16_t vid, uint16_t pid, uint16_t bcd) {
	return vid == GBL_FIRMWARE_VID && pid == GBL_FIRMWARE_PID && bcd == GBL_FIRMWARE_BCD;
}

void gblDeviceFirmwareName(uint16_t vid, uint16_t pid, uint16_t bcd, char* out, size_t size) {
	if (vid == GBL_FIRMWARE_VID && pid == GBL_FIRMWARE_PID)
		snprintf(out, size, "%u.%u.%u", bcd >> 8, (bcd >> 4) & 15, bcd & 15);
	else
		snprintf(out, size, "older than 3.0.0");
}

bool gblDeviceBroken(const struct GBLDevice* d) { return !d->open || !d->usb || d->usb->broken; }

const char* gblDeviceError(const struct GBLDevice* d) {
	if (d->detail[0])
		return d->detail;
	if (d->usb && d->usb->broken) {
		static char text[256];
		snprintf(text, sizeof(text), "The GB-Link stopped answering (%s) Check that it's plugged in.", gblUsbError(d->usb));
		return text;
	}
	return "Lost the GB-Link.";
}

const char* gblDeviceDiagnose(char* summary, size_t size) {
	struct GBLDevice d;
	struct GBLWire wire;
	if (gblDeviceOpen(&d, &wire)) {
		uint8_t v[3] = {0};
		if (gblFirmware(&wire, v))
			snprintf(summary, size, "Connected over USB. GB-Link firmware %u.%u.%u.", v[0], v[1], v[2]);
		else
			snprintf(summary, size, "The GB-Link is on USB, but didn't answer: %s", wire.error ? wire.error : "no reply");
		gblDeviceClose(&d);
	} else {
		snprintf(summary, size, "%s", gblDeviceError(&d));
	}
	return summary;
}
