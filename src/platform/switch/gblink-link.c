/* SPDX-License-Identifier: GPL-3.0-only */
#include "gblink-link.h"
#include "gblink-ui.h"
#include "gblink-app.h"

#include <mgba-util/vfs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool progress(void* context, const char* label, uint32_t done, uint32_t total) {
	struct GBLLink* link = context;
	if (!appletMainLoop())
		return false;
	if (link->quiet || !link->gui)
		return true;
	// B cancels anything that's waiting or copying
	if (gblBack(gblPollKeys(link->gui)))
		return false;
	if (link->waitText && !strncmp(label, "Waiting for GBA", 15))
		label = link->waitText;
	const u64 now = armGetSystemTick();
	if (link->lastDraw && armTicksToNs(now - link->lastDraw) < 75000000 && (!total || done != total))
		return true;
	link->lastDraw = now;
	gblDrawProgress(link->gui, label, done, total);
	return true;
}

uint8_t* gblLoadAsset(const char* name, size_t* size) {
	char path[128];
	snprintf(path, sizeof(path), "romfs:/%s", name);
	struct VFile* vf = VFileOpen(path, O_RDONLY);
	if (!vf)
		return NULL;
	const ssize_t length = vf->size(vf);
	uint8_t* data = length > 0 ? malloc(length) : NULL;
	if (data && vf->read(vf, data, length) != length) {
		free(data);
		data = NULL;
	}
	vf->close(vf);
	if (data)
		*size = length;
	return data;
}

bool gblLinkOpen(struct GBLLink* link, struct GUIParams* gui, bool quiet) {
	if (link->open && !gblLinkBroken(link))
		return true;
	gblLinkClose(link);
	link->gui = gui;
	link->quiet = quiet;
	if (!quiet && gui)
		gblDrawProgress(gui, "Connecting to the GB-Link...", 0, 0);
	if (!gblDeviceOpen(&link->device, &link->wire)) {
		// not GB-Link firmware 3.0.0: offer to install it, then try again
		if (!link->device.outdated || quiet || !gui)
			return false;
		char message[400];
		snprintf(message, sizeof(message), "%s\n\nInstall it now?", link->device.detail);
		if (gblAsk(gui, message, "Install", "Not now") != 0)
			return false;
		gblFirmwareUpdate(gui);
		if (!gblDeviceOpen(&link->device, &link->wire))
			return false;
	}
	link->wire.io.progress = progress;
	link->wire.io.progressContext = link;
	link->open = true;
	return true;
}

bool gblLinkHelper(struct GBLLink* link, struct GUIParams* gui, bool quiet) {
	if (link->open && link->helper && !gblLinkBroken(link)) {
		link->gui = gui;
		link->quiet = quiet;
		if (gblHelperAlive(&link->wire))
			return true;
		link->helper = false;
	}
	if (!gblLinkOpen(link, gui, quiet))
		return false;
	size_t length = 0;
	uint8_t* image = gblLoadAsset("gblink_companion_mb.gba", &length);
	if (!image) {
		link->wire.error = "The GBA helper is missing from the app.";
		return false;
	}
	link->helper = gblStart(&link->wire, image, length);
	free(image);
	return link->helper;
}

void gblLinkShowProgress(struct GBLLink* link, struct GUIParams* gui) {
	link->gui = gui;
	link->wire.io.progress = progress;
	link->wire.io.progressContext = link;
}

void gblLinkClose(struct GBLLink* link) {
	if (link->open)
		gblDeviceClose(&link->device);
	link->open = link->helper = false;
	link->wire.used = 0;
}

bool gblLinkBroken(const struct GBLLink* link) {
	return !link->open || gblDeviceBroken(&link->device);
}

const char* gblLinkError(const struct GBLLink* link) {
	if (!link->open || gblDeviceBroken(&link->device))
		return gblDeviceError(&link->device);
	return link->wire.error ? link->wire.error : "GB-Link operation failed.";
}
