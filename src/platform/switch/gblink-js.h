/* SPDX-License-Identifier: GPL-3.0-only
 * Online GB games (gblink.io: Tetris, Yoshi, Dr. Mario, Pokemon TCG, Pokemon Gen 1-3): their web clients'
 * own scripts run in an embedded JavaScript engine (QuickJS) with a small browser around them. The
 * GB-Link is the one on the Switch's USB (the same bytes WebSerial gives the page), or the GB-Link
 * emulated here for a ROM (gblink-gbemu.c), which speaks the same stream.
 */
#ifndef GBLINK_JS_H
#define GBLINK_JS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum GBLJsLinkKind { GBLJS_LINK_NONE, GBLJS_LINK_STREAM };

struct GBLJsLink {
	int kind;
	void* context;
	/* GBLJS_LINK_STREAM: the GB-Link's serial stream (framed 'G','B',channel,length) */
	bool (*send)(void* context, const void* data, size_t size);
	int (*receive)(void* context, void* out, size_t max, unsigned ms); /* bytes, 0 none, -1 broken */
	uint16_t vid, pid;
};

/* runs base/main (a script in the game's folder) with options (JSON) as gblOptions */
bool gblJsStart(const char* base, const char* main, const struct GBLJsLink*, const char* options);
void gblJsStop(void);
bool gblJsRunning(void);
/* the game's latest view (JSON, see romfs gbonline/README); returns a counter that changes with it */
unsigned gblJsView(char* out, size_t size);
/* a button pressed on the screen: {"id":"...","value":...} */
void gblJsAction(const char* json);

#endif
