/* SPDX-License-Identifier: GPL-3.0-only
 * Installs GB-Link firmware 3.0.0, which comes with the app (romfs:/firmware/gblink.v3.0.0.uf2, the
 * official release from github.com/GB-Link/gblink-firmware, GPL-3.0), over the console's own USB.
 *
 * The GB-Link is told to restart into the RP2040's bootloader (its RebootBootloader command, 0x43),
 * or the player holds its BOOTSEL button while plugging it in. The boot ROM's PICOBOOT interface
 * then takes the firmware: exclusive access, leave XIP, erase, write it 4 KB at a time, reboot.
 * The RP2040's boot ROM can't be overwritten, so a write that stops part way only needs doing again.
 *
 * PICOBOOT (RP2040 datasheet, 2.8.5): a 32-byte command on the bulk OUT endpoint, then its data (in
 * the command's direction), then the device acknowledges with a zero-length packet in the other
 * direction (IN when there's no data). Only commands with no data or data OUT are used here, so
 * every acknowledgement is a zero-length IN packet.
 */
#include "gblink-app.h"
#include "gblink-device.h"
#include "gblink-link.h"
#include "gblink-ui.h"
#include "gblink-usb.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIRMWARE_ASSET "firmware/gblink.v3.0.0.uf2"
#define FLASH_BASE 0x10000000u
#define FLASH_LIMIT (FLASH_BASE + 16u * 1024 * 1024)
#define RP2040_FAMILY 0xE48BFF56u
#define SECTOR 4096u
#define CHUNK 4096u

static uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t) p[3] << 24; }

static void wr32(uint8_t* p, uint32_t v) {
	p[0] = v;
	p[1] = v >> 8;
	p[2] = v >> 16;
	p[3] = v >> 24;
}

/* the UF2's pages as one image from its lowest address (gaps are 0xFF) */
static uint8_t* loadImage(uint32_t* base, uint32_t* length) {
	size_t size = 0;
	uint8_t* uf2 = gblLoadAsset(FIRMWARE_ASSET, &size);
	if (!uf2 || !size || size % 512) {
		free(uf2);
		return NULL;
	}
	uint32_t lo = UINT32_MAX, hi = 0;
	for (size_t i = 0; i < size; i += 512) {
		const uint8_t* b = uf2 + i;
		const uint32_t addr = rd32(b + 12), n = rd32(b + 16);
		if (rd32(b) != 0x0A324655 || rd32(b + 4) != 0x9E5D5157 || rd32(b + 508) != 0x0AB16F30 ||
		    rd32(b + 28) != RP2040_FAMILY || n != 256 || addr % 256 || addr < FLASH_BASE || addr + n > FLASH_LIMIT) {
			free(uf2);
			return NULL;
		}
		lo = addr < lo ? addr : lo;
		hi = addr + n > hi ? addr + n : hi;
	}
	uint8_t* image = malloc(hi - lo);
	if (image) {
		memset(image, 0xFF, hi - lo);
		for (size_t i = 0; i < size; i += 512)
			memcpy(image + (rd32(uf2 + i + 12) - lo), uf2 + i + 32, 256);
		*base = lo;
		*length = hi - lo;
	}
	free(uf2);
	return image;
}

/* ------------------------------------------------------------------------ PICOBOOT */
static uint32_t token;

static bool command(uint8_t id, const uint32_t* args, unsigned argc, uint32_t transfer, const uint8_t* data,
                    unsigned ackMs) {
	uint8_t cmd[32] = {0};
	wr32(cmd, 0x431FD10B);
	wr32(cmd + 4, ++token);
	cmd[8] = id;
	cmd[9] = (uint8_t) (argc * 4);
	wr32(cmd + 12, transfer);
	for (unsigned i = 0; i < argc; ++i)
		wr32(cmd + 16 + i * 4, args[i]);
	if (id == 0x01) // EXCLUSIVE_ACCESS takes one byte
		cmd[9] = 1;
	if (!gblUsbBootSend(cmd, sizeof(cmd), 3000))
		return false;
	if (transfer && !gblUsbBootSend(data, transfer, 5000))
		return false;
	uint8_t ack[64];
	return gblUsbBootReceive(ack, sizeof(ack), ackMs) == 0;
}

static bool flash(struct GUIParams* gui, const uint8_t* image, uint32_t base, uint32_t length, const char** why) {
	*why = "The bootloader didn't take a command.";
	const uint32_t exclusive[] = {1};
	if (!command(0x01, exclusive, 1, 0, NULL, 3000))
		return false;
	if (!command(0x06, NULL, 0, 0, NULL, 3000)) // EXIT_XIP
		return false;
	gblDrawProgress(gui, "Erasing the GB-Link's flash", 0, 0);
	const uint32_t erase[] = {base, (length + SECTOR - 1) / SECTOR * SECTOR};
	if (!command(0x03, erase, 2, 0, NULL, 30000)) {
		*why = "Erasing the GB-Link's flash failed.";
		return false;
	}
	for (uint32_t off = 0; off < length; off += CHUNK) {
		gblDrawProgress(gui, "Writing GB-Link firmware 3.0.0", off, length);
		uint32_t n = length - off > CHUNK ? CHUNK : length - off;
		n = (n + 255) / 256 * 256;
		static uint8_t chunk[CHUNK];
		memset(chunk, 0xFF, sizeof(chunk));
		memcpy(chunk, image + off, length - off < n ? length - off : n);
		const uint32_t write[] = {base + off, n};
		if (!command(0x05, write, 2, n, chunk, 5000)) {
			*why = "Writing the GB-Link's flash failed.";
			return false;
		}
	}
	gblDrawProgress(gui, "Writing GB-Link firmware 3.0.0", length, length);
	// REBOOT into the new firmware (pc 0, sp 0: a normal boot), in half a second
	const uint32_t reboot[] = {0, 0, 500};
	command(0x02, reboot, 3, 0, NULL, 2000);
	return true;
}

/* ------------------------------------------------------------------------ the steps */
static bool waitFor(struct GUIParams* gui, bool (*present)(void), const char* label, unsigned ms) {
	for (unsigned waited = 0; waited < ms && appletMainLoop(); waited += 250) {
		if (present())
			return true;
		gblDrawProgress(gui, label, 0, 0);
		if (gblBack(gblPollKeys(gui)))
			return false;
		svcSleepThread(250000000ull);
	}
	return present();
}

static bool gblinkPresent(void) { return gblUsbPresent(); }

/* the GB-Link (any firmware) restarts into its bootloader */
static void restartIntoBootloader(void) {
	struct GBLUsb* usb = calloc(1, sizeof(*usb));
	struct GBLWire wire;
	if (usb && gblUsbPresent() && gblUsbOpen(usb, &wire)) {
		const uint8_t reboot[] = {'G', 'B', 0, 1, 0, 0x43}; // RebootBootloader
		wire.io.send(wire.io.context, reboot, sizeof(reboot));
		gblUsbClose(usb);
	}
	free(usb);
	gblUsbRelease();
}

void gblFirmwareUpdate(struct GUIParams* gui) {
	uint32_t base = 0, length = 0;
	uint8_t* image = loadImage(&base, &length);
	if (!image) {
		gblNotify(gui, "The GB-Link firmware that comes with the app is missing or damaged.");
		return;
	}
	if (!gblConfirm(gui, "Install GB-Link firmware 3.0.0 on the GB-Link plugged into the Switch? Keep it plugged in "
	                "until it's done. It takes under a minute.")) {
		free(image);
		return;
	}
	char error[160] = "";
	while (appletMainLoop()) {
		gblDrawProgress(gui, "Restarting the GB-Link into its bootloader", 0, 0);
		if (!gblUsbBootFind())
			restartIntoBootloader();
		if (!waitFor(gui, gblUsbBootFind, "Waiting for the GB-Link's bootloader (B cancels)", 15000)) {
			if (gblAsk(gui, "The GB-Link didn't restart into its bootloader. Unplug it, then hold the BOOTSEL button on "
			           "it while you plug it back in, and try again.", "Try again", "Cancel") != 0)
				break;
			continue;
		}
		const char* why = NULL;
		if (!gblUsbBootOpen(error, sizeof(error))) {
			why = error;
		} else if (flash(gui, image, base, length, &why)) {
			gblUsbBootClose();
			free(image);
			// the new firmware starts: check it
			if (!waitFor(gui, gblinkPresent, "Starting GB-Link firmware 3.0.0", 15000)) {
				gblNotify(gui, "The firmware is written, but the GB-Link hasn't come back yet. Unplug it and plug it back "
				          "in, then use Test connection.");
				return;
			}
			char summary[320];
			gblNotify(gui, gblDeviceDiagnose(summary, sizeof(summary)));
			return;
		}
		gblUsbBootClose();
		char message[320];
		snprintf(message, sizeof(message), "%s Nothing is lost: the GB-Link stays in its bootloader until firmware is "
		         "written. Try again?", why);
		if (gblAsk(gui, message, "Try again", "Cancel") != 0)
			break;
	}
	free(image);
}
