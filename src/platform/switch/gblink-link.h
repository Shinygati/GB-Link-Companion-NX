/* SPDX-License-Identifier: GPL-3.0-only
 * One GB-Link connection (on the console's USB), and the GBA helper program running on the GBA.
 */
#ifndef GBLINK_LINK_H
#define GBLINK_LINK_H

#include "gblink-device.h"
#include "gblink-wire.h"
#include <mgba-util/gui.h>

struct GBLLink {
	struct GBLDevice device;
	struct GBLWire wire;
	struct GUIParams* gui;
	u64 lastDraw;
	const char* waitText; /* shown while waiting for a GBA to multiboot */
	bool open, helper, quiet;
};

/* Opens the adapter. quiet: no progress screens. */
bool gblLinkOpen(struct GBLLink*, struct GUIParams*, bool quiet);
/* Opens the adapter and gets the GBA helper running (multiboot if the GBA is waiting). */
bool gblLinkHelper(struct GBLLink*, struct GUIParams*, bool quiet);
void gblLinkClose(struct GBLLink*);
/* progress screens (and B to cancel) for the link's operations again, after a quiet spell */
void gblLinkShowProgress(struct GBLLink*, struct GUIParams*);
const char* gblLinkError(const struct GBLLink*);
bool gblLinkBroken(const struct GBLLink*);
/* loads a file from romfs into memory */
uint8_t* gblLoadAsset(const char* name, size_t* size);
#endif
