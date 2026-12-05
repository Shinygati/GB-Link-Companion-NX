/* SPDX-License-Identifier: GPL-3.0-only
 * While a cartridge game plays: the GBA as a controller, and its status screens.
 *
 * Everything runs on the main thread between frames (USB stays on one thread, as in
 * switch2-gamevault). The GBA's buttons are read once a frame with the helper's KEYS/POLL
 * exchange, which costs one USB round trip.
 */
#include "gblink-app.h"
#include "gblink-ui.h"

#include <mgba/core/core.h>
#include <mgba-util/gui/font.h>
#include <stdio.h>
#include <string.h>

static struct {
	bool active;     /* polling the GBA */
	bool lost;       /* the GBA stopped answering (switched off, or the cable) */
	bool status;     /* the status screens can work with this game */
	bool busy;       /* a save is being written to the cartridge (another thread has the link) */
	unsigned misses, quiet;
	uint16_t keys;   /* the GBA's buttons, for mGBA */
} play;

void gblPlayStarted(struct mGUIRunner* runner, const uint8_t* header) {
	memset(&play, 0, sizeof(play));
	if ((gblSettings.secondScreen || gblSettings.emeraldSeedFix) &&
	    runner->core->platform(runner->core) == mPLATFORM_GBA) {
		gblStatusStart(runner->core);
		play.status = gblStatusSupported();
		// a Pokemon game the status screens don't know: say why, once, rather than quietly
		// only being a controller
		static const char* const pokemon[] = {"AXV", "AXP", "BPE", "BPR", "BPG"};
		bool isPokemon = false;
		for (size_t i = 0; header && i < sizeof(pokemon) / sizeof(*pokemon); ++i)
			isPokemon |= !memcmp(header + 0xAC, pokemon[i], 3);
		if (!play.status && gblSettings.secondScreen && isPokemon && gblStatusProblem()[0]) {
			char message[400];
			snprintf(message, sizeof(message), "GBA status screens are off for this game: %s\n\nThe GBA still works "
			         "as a controller.", gblStatusProblem());
			gblNotify(&runner->params, message);
		}
	}
	if (!gblSettings.controller && !gblSettings.secondScreen)
		return;
	if (!gblPlayLink.helper || gblLinkBroken(&gblPlayLink))
		return;
	play.active = true;
	// the GBA says its buttons are going to mGBA, and how to get its menu (Pokemon games)
	gblShow(&gblPlayLink.wire, GBL_MSG_CONTROLLER, play.status && gblSettings.secondScreen ? 1 : 0);
}

void gblPlayResumed(struct mGUIRunner* runner) {
	if (!gblSettings.controller && !gblSettings.secondScreen)
		return;
	play.active = gblPlayLink.helper && !gblLinkBroken(&gblPlayLink);
	play.lost = false;
	play.misses = 0;
	if (play.active) {
		if (play.status)
			gblStatusStart(runner->core);
		gblShow(&gblPlayLink.wire, GBL_MSG_CONTROLLER, play.status && gblSettings.secondScreen ? 1 : 0);
	}
}

void gblPlayStopped(struct mGUIRunner* runner) {
	(void) runner;
	if (play.status)
		gblStatusStop();
	memset(&play, 0, sizeof(play)); // nothing carries over to the next game (a Game Boy one, say)
}

void gblPlaySetBusy(bool busy) {
	play.busy = busy;
	play.keys = 0;
}

bool gblPlayGBALost(void) { return play.active && play.lost && !play.busy; }

void gblPlayRejoined(struct mGUIRunner* runner) {
	play.lost = false;
	play.misses = play.quiet = 0;
	gblPlayResumed(runner);
}

/* over the game: what the GBA is doing, when it isn't just a controller */
void gblPlayOverlay(struct mGUIRunner* runner) {
	if (!play.active || !(play.lost || play.busy))
		return;
	struct GUIFont* font = runner->params.font;
	const int h = (int) GUIFontHeight(font);
	GUIFontPrint(font, 8, h, GUI_ALIGN_LEFT, play.busy ? 0xFFCBE07C : 0xFF7C7CF0,
	             play.busy ? "Writing the save to the cartridge..." :
	                         "GBA not answering: switch it on holding START + SELECT");
}

bool gblPlayGBAReady(void) { return play.active && !play.lost && !gblLinkBroken(&gblPlayLink); }

void gblPlayFrame(struct mGUIRunner* runner) {
	if (play.status)
		gblStatusFrame(runner->core);
	if (play.busy)
		return;
	if (!play.active || gblLinkBroken(&gblPlayLink)) {
		play.keys = 0;
		return;
	}
	if (play.lost) {
		// the save code looks for the GBA again (and sends the helper if it was switched off)
		play.keys = 0;
		return;
	}
	const int keys = gblKeys(&gblPlayLink.wire);
	if (keys < 0) {
		play.keys = 0;
		if (++play.misses >= 20)
			play.lost = true;
		return;
	}
	play.misses = 0;
	play.lost = false;
	if (play.status && gblSettings.secondScreen)
		play.keys = gblStatusTick(&gblPlayLink, runner->core, keys);
	else
		play.keys = gblSettings.controller ? (uint16_t) keys : 0;
}

uint16_t gblPlayKeys(struct mGUIRunner* runner, uint16_t keys) {
	(void) runner;
	if (!play.active || !gblSettings.controller)
		return keys;
	return keys | play.keys;
}
