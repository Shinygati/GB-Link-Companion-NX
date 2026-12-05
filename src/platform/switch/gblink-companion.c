/* SPDX-License-Identifier: GPL-3.0-only
 * GB-Link Companion for Switch 2: the menus, and playing with a cartridge's save.
 * Cartridge workflow adapted from Shinygati's GB-Link Companion (PC and Android).
 */
#include "gblink-companion.h"
#include "gblink-app.h"
#include "gblink-celio-net.h"
#include "gblink-celio-emu.h"
#include "gblink-link.h"
#include "gblink-store.h"
#include "gblink-ui.h"

#include <mgba/core/core.h>
#include <mgba/internal/gba/gba.h>
#include <mgba/internal/gba/savedata.h>
#include <mgba-util/gui/menu.h>
#include <mgba-util/vfs.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct GBLStore store;
static enum GBLPlayMode playMode;
static bool celioCart; /* GBL_PLAY_GBA with the Celio session on the link port (Online link with a cartridge) */
static unsigned frames;
static const enum SavedataType saveTypes[] = {SAVEDATA_FORCE_NONE, SAVEDATA_SRAM, SAVEDATA_SRAM512,
	SAVEDATA_FLASH512, SAVEDATA_FLASH1M, SAVEDATA_EEPROM512, SAVEDATA_EEPROM};

struct GBLLink gblPlayLink;
struct GBLSettings gblSettings = {.controller = true, .secondScreen = true, .emeraldSeedFix = false, .autoWrite = true};

/* ------------------------------------------------------------------------ messages */
/* a message box sized to its text, in the smaller type when it's long (file paths), always on the screen */
struct MessageBox {
	int x, y, w, h, textY;
	enum GBLFont font;
	int line;
};

static const char* trimmed(const char* message) {
	static char text[2048];
	snprintf(text, sizeof(text), "%s", message);
	size_t n = strlen(text);
	while (n && (text[n - 1] == '\n' || text[n - 1] == ' '))
		text[--n] = 0;
	return text;
}

static struct MessageBox messageBox(const char* message, int extra) {
	struct MessageBox b = {.x = 200, .w = 880, .font = GBL_LABEL, .line = 36};
	message = trimmed(message);
	const int textWidth = b.w - 80, room = 470 - extra; /* between the rules, less the buttons */
	int textH = gblTextHeight(textWidth, b.font, message, b.line);
	if (textH > room) {
		b.font = GBL_SMALL;
		b.line = 28;
		textH = gblTextHeight(textWidth, b.font, message, b.line);
	}
	if (textH > room)
		textH = room; // what's left over is cut off at the box, never outside it
	b.h = textH + 64 + extra;
	if (b.h < 160)
		b.h = 160;
	b.y = 158 + (492 - b.h) / 2;
	b.textY = b.y + 32;
	return b;
}

static void drawMessage(const struct MessageBox* b, const char* message, int extra) {
	gblCard(b->x, b->y, b->w, b->h, GBL_PANEL, GBL_EDGE);
	// only the lines that fit in the box
	char clip[2048];
	snprintf(clip, sizeof(clip), "%s", trimmed(message));
	const int room = b->h - 64 - extra;
	while (gblTextHeight(b->w - 80, b->font, clip, b->line) > room) {
		char* last = strrchr(clip, '\n');
		if (!last) {
			clip[strlen(clip) * 3 / 4] = 0;
			continue;
		}
		*last = 0;
	}
	gblTextWrap(b->x + 40, b->textY, b->w - 80, b->font, GBL_INK, clip, b->line);
}

void gblNotify(struct GUIParams* gui, const char* message) {
	if (!appletMainLoop())
		return;
	GUIInvalidateKeys(gui);
	const struct MessageBox box = messageBox(message, 0);
	while (appletMainLoop()) {
		gblScreen(GBL_APP_NAME, NULL, NULL, "A  OK");
		drawMessage(&box, message, 0);
		gblPresent(gui);
		const uint32_t keys = gblPollKeys(gui);
		if (keys & ((1 << GUI_INPUT_SELECT) | (1 << GUI_INPUT_BACK) | (1 << GUI_INPUT_CANCEL)))
			break;
	}
	GUIInvalidateKeys(gui);
}

bool gblConfirm(struct GUIParams* gui, const char* message) {
	return gblAsk(gui, message, "Yes", "Back") == 0;
}

int gblAsk(struct GUIParams* gui, const char* message, const char* yes, const char* no) {
	int choice = 0;
	GUIInvalidateKeys(gui);
	while (appletMainLoop()) {
		gblScreen(GBL_APP_NAME, NULL, "Left/Right  Choose     A  Select", "B  Back");
		const struct MessageBox box = messageBox(message, 84);
		drawMessage(&box, message, 84);
		const char* labels[2] = {yes, no};
		const int by = box.y + box.h - 84;
		for (int i = 0; i < 2; ++i) {
			const int x = box.x + 40 + i * 260;
			gblCard(x, by, 230, 60, i == choice ? GBL_ACCENT_BG : GBL_PANEL, i == choice ? GBL_ACCENT : GBL_EDGE);
			gblText(x + (230 - gblTextWidth(GBL_LABEL, labels[i])) / 2, by + 8, GBL_LABEL,
			        i == choice ? GBL_ACCENT : GBL_INK, labels[i]);
		}
		gblPresent(gui);
		const uint32_t keys = gblPollKeys(gui);
		if (gblBack(keys))
			return 1;
		if (keys & ((1 << GUI_INPUT_LEFT) | (1 << GUI_INPUT_RIGHT) | (1 << GUI_INPUT_UP) | (1 << GUI_INPUT_DOWN)))
			choice ^= 1;
		if (keys & (1 << GUI_INPUT_SELECT)) {
			GUIInvalidateKeys(gui);
			return choice;
		}
	}
	return 1;
}

/* Gets the helper running, asking the player to switch the GBA on (and to try again). */
bool gblNeedHelper(struct GBLLink* link, struct GUIParams* gui) {
	while (appletMainLoop()) {
		if (gblLinkHelper(link, gui, false))
			return true;
		char message[512];
		snprintf(message, sizeof(message), "%s\n\nConnect the GBA with a link cable and switch it on while holding "
		         "START + SELECT, then try again.", gblLinkError(link));
		if (!link->open) {
			snprintf(message, sizeof(message), "%s", gblLinkError(link));
		}
		if (gblAsk(gui, message, "Try again", "Cancel") != 0)
			return false;
		gblLinkClose(link);
	}
	return false;
}

/* --------------------------------------------------------------------- settings file */
#define SETTINGS GBL_ROOT "/settings.txt"

static void loadSettings(void) {
	FILE* f = fopen(SETTINGS, "r");
	if (!f)
		return;
	char line[128];
	while (fgets(line, sizeof(line), f)) {
		int v;
		if (sscanf(line, "controller=%d", &v) == 1)
			gblSettings.controller = v;
		else if (sscanf(line, "secondScreen=%d", &v) == 1)
			gblSettings.secondScreen = v;
		else if (sscanf(line, "emeraldSeedFix=%d", &v) == 1)
			gblSettings.emeraldSeedFix = v;
		else if (sscanf(line, "autoWrite=%d", &v) == 1)
			gblSettings.autoWrite = v;
	}
	fclose(f);
}

void gblSaveSettings(void) {
	if (!gblStorage())
		return;
	FILE* f = fopen(SETTINGS, "w");
	if (!f)
		return;
	fprintf(f, "controller=%d\nsecondScreen=%d\nemeraldSeedFix=%d\nautoWrite=%d\n", gblSettings.controller,
	        gblSettings.secondScreen, gblSettings.emeraldSeedFix, gblSettings.autoWrite);
	fclose(f);
}

/* ------------------------------------------------------------------ GBA cartridge saves */
static bool checkpoint(struct mCore* core, bool* changed) {
	if (changed)
		*changed = false;
	void* data = NULL;
	size_t size = core->savedataClone(core, &data);
	if (size != gblSaveSize(store.session.type) || !data) {
		free(data);
		return false;
	}
	struct GBLSession next = store.session;
	sha256CalculateHash(next.save, data, size);
	const bool same = !memcmp(next.save, store.session.save, GBL_HASH);
	bool ok = same || (gblSnapshot(&store, data, size, next.save) && gblSaveSession(&store, next));
	if (changed)
		*changed = !same && ok;
	free(data);
	return ok;
}

static bool verifyCart(struct GBLWire* w, unsigned type, const uint8_t header[GBL_HEADER]) {
	struct GBLCart cart;
	if (!gblCart(w, &cart))
		return false;
	if (cart.type != type || memcmp(cart.header, header, GBL_HEADER)) {
		w->error = "Wrong cartridge or save chip. Insert the matching cartridge.";
		return false;
	}
	return true;
}

/* Pokémon's 128 KB saves: a read that comes back with half a save slot is read again (PC 1.6.0). */
static bool saveLooksTorn(const uint8_t* data, size_t size) {
	if (size != 131072)
		return false;
	// each slot is 14 sectors of 4 KB; a sector's footer has the 0x08012025 signature at 0xFF8
	for (unsigned slot = 0; slot < 2; ++slot) {
		unsigned good = 0, blank = 0;
		for (unsigned s = 0; s < 14; ++s) {
			const uint8_t* sector = data + slot * 0xE000 + s * 0x1000;
			const uint32_t sig = sector[0xFF8] | sector[0xFF9] << 8 | sector[0xFFA] << 16 | (uint32_t) sector[0xFFB] << 24;
			good += sig == 0x08012025;
			blank += sig == 0xFFFFFFFF || sig == 0;
		}
		if (good && good + blank == 14 && blank)
			return true;
	}
	return false;
}

static bool readSaveChecked(struct GBLWire* w, unsigned type, uint8_t* data) {
	for (unsigned attempt = 0; attempt < 3; ++attempt) {
		if (!gblReadSave(w, type, data))
			return false;
		if (!saveLooksTorn(data, gblSaveSize(type)))
			return true;
	}
	return true; // keep what we have: the cart may really hold it
}

static bool begin(struct GUIParams* gui, const uint8_t header[GBL_HEADER]) {
	struct GBLLink* link = &gblPlayLink;
	struct GBLWire* w = &link->wire;
	bool ok = false;
	uint8_t* data = NULL;
	if (!gblNeedHelper(link, gui))
		return false;
	struct GBLCart cart;
	if (!gblCart(w, &cart)) {
		gblNotify(gui, gblLinkError(link));
		return false;
	}
	size_t size = gblSaveSize(cart.type);
	if (!size || memcmp(header, cart.header, GBL_HEADER)) {
		gblNotify(gui, "The cartridge in the GBA isn't this game (or has no save chip). Insert the matching cartridge.");
		return false;
	}
	data = malloc(size);
	if (!data || !readSaveChecked(w, cart.type, data) || !verifyCart(w, cart.type, header)) {
		gblNotify(gui, data ? gblLinkError(link) : "Out of memory.");
		goto done;
	}
	struct GBLSession next = {.type = cart.type};
	memcpy(next.header, header, GBL_HEADER);
	if (!gblSnapshot(&store, data, size, next.base)) {
		gblNotify(gui, "Could not back up the cartridge save to the microSD card.");
		goto done;
	}
	memcpy(next.save, next.base, GBL_HASH);
	ok = gblSaveSession(&store, next);
	if (!ok)
		gblNotify(gui, "Could not create the save session on the microSD card.");
done:
	free(data);
	return ok;
}

static void autoWriteReset(void);

static bool prepareGBA(struct mGUIRunner* runner, const char* path) {
	uint8_t header[GBL_HEADER];
	store = (struct GBLStore) {0};
	struct GUIParams* gui = &runner->params;
	if (runner->core->platform(runner->core) != mPLATFORM_GBA || !gblStoreOpen(&store, path, header)) {
		gblNotify(gui, "Select an uncompressed GBA ROM (.gba) of the game in the cartridge.");
		return false;
	}
	if (gblPending(&store.session)) {
		if (!gblConfirm(gui, "This game has a save on the microSD card that hasn't gone to the cartridge yet. "
		                "Carry on with it?"))
			return false;
	} else if (!begin(gui, header)) {
		if (!store.session.serial || !gblConfirm(gui, "Play with the last save copied to the microSD card instead?"))
			return false;
	}
	size_t size = gblSaveSize(store.session.type);
	uint8_t* data = malloc(size);
	if (!data || !gblReadSnapshot(&store, store.session.save, data, size)) {
		free(data);
		gblNotify(gui, "The save copy on the microSD card failed its check.");
		return false;
	}
	struct VFile* save = VFileMemChunk(data, size);
	free(data);
	if (!save || !runner->core->loadSave(runner->core, save)) {
		if (save)
			save->close(save);
		gblNotify(gui, "mGBA could not load the cartridge save.");
		return false;
	}
	runner->externalSave = true;
	gblReset(runner);
	frames = 0;
	autoWriteReset();
	gblPlayStarted(runner, header);
	return true;
}

bool gblPrepareGame(struct mGUIRunner* runner, const char* path) {
	gblStatusSetRom(path); // a ROM hack's .sym next to it tells the status screens where things are
	switch (playMode) {
	case GBL_PLAY_GBA:
		if (!prepareGBA(runner, path))
			return false;
		// Online link with the cartridge: the save is the cart's, the link is Celio's
		if (celioCart)
			gblCelioNetAttach(runner->core->board);
		return true;
	case GBL_PLAY_GB:
		return gblPrepareGB(runner, path);
	case GBL_PLAY_GBONLINE:
		return gblGbOnlinePrepare(runner);
	case GBL_PLAY_CELIO:
		// the emulated GB-Link goes on mGBA's link port
		if (runner->core->platform(runner->core) == mPLATFORM_GBA)
			gblCelioNetAttach(runner->core->board);
		return true;
	default:
		return true;
	}
}

bool gblCelioCartReady(struct GUIParams* gui) { return gblNeedHelper(&gblPlayLink, gui); }

void gblPlayCelioCart(struct mGUIRunner* runner, const char* path) {
	const enum GBLPlayMode before = playMode;
	playMode = GBL_PLAY_GBA;
	celioCart = true;
	gblSelectRomOnce(path);
	mGUIRunloop(runner);
	celioCart = false;
	playMode = before;
}

void gblPlayCelioRom(struct mGUIRunner* runner, const char* path) {
	const enum GBLPlayMode before = playMode;
	playMode = GBL_PLAY_CELIO;
	gblSelectRomOnce(path);
	mGUIRunloop(runner);
	playMode = before;
}

void gblPlayGbOnlineRom(struct mGUIRunner* runner, const char* path) {
	const enum GBLPlayMode before = playMode;
	playMode = GBL_PLAY_GBONLINE;
	gblSelectRomOnce(path);
	mGUIRunloop(runner);
	playMode = before;
}

void gblReset(struct mGUIRunner* runner) {
	if (!runner->externalSave || playMode != GBL_PLAY_GBA)
		return;
	struct GBA* gba = runner->core->board;
	GBASavedataForceType(&gba->memory.savedata, saveTypes[store.session.type]);
}

/* --------------------------------------------- writing the save as soon as the game saves */
/* Like the PC app: once the game's save has settled (it's written over several frames), it goes
 * to the cartridge in the background while the game keeps running. The GBA's buttons pause for
 * those seconds, because the link is busy. */
enum { CHECK_FRAMES = 30, SETTLE_FRAMES = 120 };

static struct {
	Thread thread;
	volatile bool running, finished;
	bool ok, dirty;
	unsigned settled;
	char error[256];
} autoWrite;

static bool writeBack(struct GBLWire* w);

static void autoWriteMain(void* arg) {
	(void) arg;
	autoWrite.ok = writeBack(&gblPlayLink.wire);
	if (!autoWrite.ok)
		snprintf(autoWrite.error, sizeof(autoWrite.error), "%s", gblLinkError(&gblPlayLink));
	autoWrite.finished = true;
}

static bool autoWriteStart(void) {
	memset(&autoWrite.thread, 0, sizeof(autoWrite.thread));
	autoWrite.finished = false;
	autoWrite.error[0] = '\0';
	// no progress screens from that thread: the game is on screen
	gblPlayLink.wire.io.progress = NULL;
	gblPlaySetBusy(true);
	if (R_FAILED(threadCreate(&autoWrite.thread, autoWriteMain, NULL, NULL, 0x10000, 0x2C, -2)) ||
	    R_FAILED(threadStart(&autoWrite.thread))) {
		threadClose(&autoWrite.thread);
		gblPlaySetBusy(false);
		return false;
	}
	autoWrite.running = true;
	return true;
}

/* collects a finished write; wait: block until it's done */
static void autoWriteCollect(struct mGUIRunner* runner, bool wait) {
	if (!autoWrite.running || (!wait && !autoWrite.finished))
		return;
	threadWaitForExit(&autoWrite.thread);
	threadClose(&autoWrite.thread);
	autoWrite.running = false;
	gblPlaySetBusy(false);
	if (celioCart)
		gblCelioLog("cart: write %s%s", autoWrite.ok ? "done" : "failed: ", autoWrite.ok ? "" : autoWrite.error);
	gblLinkShowProgress(&gblPlayLink, &runner->params);
	gblPlayResumed(runner); // the GBA shows the controller screen again
	if (!autoWrite.ok && !wait) {
		char message[400];
		snprintf(message, sizeof(message), "Couldn't write the save to the cartridge: %s\n\nIt's safe on the microSD "
		         "card, and goes to the cartridge the next time the game saves or when you stop playing.",
		         autoWrite.error);
		gblNotify(&runner->params, message);
	}
}

/* ------------------------------------------- finding the GBA again after it was switched off */
/* The GBA's buttons stop answering when it's switched off. Every couple of seconds the GB-Link
 * looks for it again on another thread: the helper still running, or the GBA's BIOS waiting
 * for a multiboot (switched on holding START + SELECT), which gets the helper again. The
 * cartridge has to be the same one before its save is touched. */
static struct {
	Thread thread;
	volatile bool running, finished;
	bool ok;
	unsigned wait;
	uint8_t* image;
	size_t length;
} rejoin;

static void rejoinMain(void* arg) {
	(void) arg;
	struct GBLWire* w = &gblPlayLink.wire;
	bool ok = gblHelperAlive(w);
	if (!ok && rejoin.image)
		ok = gblMultiboot(w, rejoin.image, rejoin.length, 400) && gblHelperAlive(w);
	if (ok && !verifyCart(w, store.session.type, store.session.header))
		ok = false;
	rejoin.ok = ok;
	rejoin.finished = true;
}

static void rejoinCollect(struct mGUIRunner* runner, bool wait) {
	if (!rejoin.running || (!wait && !rejoin.finished))
		return;
	threadWaitForExit(&rejoin.thread);
	threadClose(&rejoin.thread);
	rejoin.running = false;
	gblLinkShowProgress(&gblPlayLink, &runner->params);
	if (rejoin.ok) {
		gblPlayLink.helper = true;
		if (celioCart)
			gblCelioLog("cart: the GBA is back");
		gblPlayRejoined(runner);
		autoWrite.settled = SETTLE_FRAMES; // a save that waited goes now
	}
}

static void rejoinFrame(struct mGUIRunner* runner) {
	if (rejoin.running) {
		rejoinCollect(runner, false);
		return;
	}
	if (!gblPlayGBALost() || gblLinkBroken(&gblPlayLink) || ++rejoin.wait < 120)
		return;
	rejoin.wait = 0;
	if (!rejoin.image)
		rejoin.image = gblLoadAsset("gblink_companion_mb.gba", &rejoin.length);
	memset(&rejoin.thread, 0, sizeof(rejoin.thread));
	rejoin.finished = rejoin.ok = false;
	gblPlayLink.wire.io.progress = NULL; // the game is on screen
	if (R_FAILED(threadCreate(&rejoin.thread, rejoinMain, NULL, NULL, 0x10000, 0x2C, -2)) ||
	    R_FAILED(threadStart(&rejoin.thread))) {
		threadClose(&rejoin.thread);
		gblLinkShowProgress(&gblPlayLink, &runner->params);
		return;
	}
	rejoin.running = true;
}

/* Online link: the game's save changes a lot while it links (and a GBA kept busy writing can't
 * be a controller), so the cartridge gets it once it has been still for a while, at most once a
 * minute; the rest when the game is closed. */
enum { CELIO_SETTLE_FRAMES = 600, CELIO_WRITE_GAP = 3600 };
static unsigned sinceWrite = CELIO_WRITE_GAP;

static void autoWriteReset(void) {
	autoWrite.dirty = false;
	autoWrite.settled = 0;
	sinceWrite = CELIO_WRITE_GAP;
	rejoin.wait = 0;
}

static void autoWriteFrame(struct mGUIRunner* runner) {
	if (sinceWrite < CELIO_WRITE_GAP)
		++sinceWrite;
	rejoinFrame(runner);
	if (autoWrite.running) {
		autoWriteCollect(runner, false);
		return;
	}
	if (++frames < CHECK_FRAMES)
		return;
	frames = 0;
	bool changed = false;
	checkpoint(runner->core, &changed);
	if (changed) {
		if (celioCart)
			gblCelioLog("cart: the game saved (%02x%02x%02x%02x)", store.session.save[0], store.session.save[1],
			            store.session.save[2], store.session.save[3]);
		autoWrite.dirty = true;
		autoWrite.settled = 0;
		return;
	}
	if (autoWrite.settled < 100000)
		autoWrite.settled += CHECK_FRAMES;
	if (!gblSettings.autoWrite || !autoWrite.dirty)
		return;
	if (autoWrite.settled < (celioCart ? CELIO_SETTLE_FRAMES : SETTLE_FRAMES))
		return;
	if (celioCart && sinceWrite < CELIO_WRITE_GAP)
		return;
	if (!gblPending(&store.session)) {
		autoWrite.dirty = false; // the cartridge already has it
		return;
	}
	// it stays dirty until a write starts: a GBA that's off gets the save once it's back
	if (rejoin.running || !gblPlayLink.helper || !gblPlayGBAReady())
		return;
	if (autoWriteStart()) {
		autoWrite.dirty = false;
		sinceWrite = 0;
		if (celioCart)
			gblCelioLog("cart: writing the save to the cartridge");
	}
}

void gblFrame(struct mGUIRunner* runner) {
	if (playMode == GBL_PLAY_GBONLINE) {
		gblGbOnlineFrame(runner);
		return;
	}
	if (playMode == GBL_PLAY_CELIO || celioCart) {
		gblCelioNetPump();
		if (!celioCart)
			return;
	}
	if (!runner->externalSave)
		return;
	gblPlayFrame(runner);
	if (playMode == GBL_PLAY_GBA) {
		autoWriteFrame(runner);
	} else if (++frames >= 90) {
		frames = 0;
		gblCheckpointGB(runner);
	}
}

uint16_t gblGameKeys(struct mGUIRunner* runner, uint16_t keys) {
	if ((!runner->externalSave && playMode == GBL_PLAY_NONE) || playMode == GBL_PLAY_GBONLINE || playMode == GBL_PLAY_CELIO)
		return keys;
	return gblPlayKeys(runner, keys);
}

static bool writeBack(struct GBLWire* w) {
	const size_t size = gblSaveSize(store.session.type);
	uint8_t* data = malloc(size * 2);
	if (!data) {
		w->error = "Out of memory.";
		return false;
	}
	uint8_t* current = data;
	uint8_t* target = data + size;
	struct GBLSession next = store.session;
	bool ok = false;
	uint8_t currentHash[GBL_HASH];
	if (!gblReadSnapshot(&store, next.save, target, size)) {
		w->error = "The save on the microSD card failed its check.";
		goto done;
	}
	if (!verifyCart(w, next.type, next.header) || !gblReadSave(w, next.type, current))
		goto done;
	if (!gblSnapshot(&store, current, size, currentHash)) {
		w->error = "Could not back up the cartridge's save. Nothing was written.";
		goto done;
	}
	// A write that was interrupted leaves the cartridge half written: any state is fine then (it was
	// just backed up, and the whole save is written again). Otherwise the cartridge must hold the
	// save it was read with, or this one.
	static const uint8_t none[GBL_HASH];
	const bool interrupted = memcmp(next.after, none, GBL_HASH) != 0;
	if (!interrupted && !gblAccepts(&next, currentHash)) {
		w->error = "The cartridge's save changed since it was read. Both copies are on the microSD card.";
		goto done;
	}
	// the whole save, every time: record what the cart will hold, then write it all
	memcpy(next.before, currentHash, GBL_HASH);
	memcpy(next.after, next.save, GBL_HASH);
	if (!gblSaveSession(&store, next)) {
		w->error = "Could not record the write on the microSD card.";
		goto done;
	}
	if (!gblWriteSave(w, next.type, target))
		goto done;
	if (!verifyCart(w, next.type, next.header) || !gblReadSave(w, next.type, current))
		goto done;
	if (memcmp(current, target, size)) {
		w->error = "The cartridge's save didn't match after writing. The save and a backup are kept on the microSD card.";
		goto done;
	}
	memcpy(next.base, next.save, GBL_HASH);
	memset(next.before, 0, GBL_HASH);
	memset(next.after, 0, GBL_HASH);
	ok = gblSaveSession(&store, next);
	if (!ok)
		w->error = "The cartridge is written and checked, but the microSD record couldn't be updated.";
done:
	free(data);
	return ok;
}

static void syncGBA(struct mGUIRunner* runner) {
	struct GUIParams* gui = &runner->params;
	rejoinCollect(runner, true);
	autoWriteCollect(runner, true);
	if (!checkpoint(runner->core, NULL)) {
		gblNotify(gui, "Could not save the latest game data to the microSD card.");
		return;
	}
	if (!gblPending(&store.session)) {
		gblNotify(gui, "The cartridge already has this save.");
		return;
	}
	if (!gblConfirm(gui, "Write this save to the cartridge now?"))
		return;
	while (appletMainLoop()) {
		if (!gblNeedHelper(&gblPlayLink, gui))
			return;
		if (writeBack(&gblPlayLink.wire)) {
			gblNotify(gui, "The save is on the cartridge and checked.");
			gblPlayResumed(runner);
			return;
		}
		char message[384];
		snprintf(message, sizeof(message), "%s\n\nThe save is safe on the microSD card.", gblLinkError(&gblPlayLink));
		if (gblAsk(gui, message, "Try again", "Later") != 0)
			return;
		gblLinkClose(&gblPlayLink);
	}
}

void gblSyncGame(struct mGUIRunner* runner) {
	if (playMode == GBL_PLAY_GBONLINE || playMode == GBL_PLAY_CELIO)
		return;
	if (playMode == GBL_PLAY_GB)
		gblSyncGB(runner);
	else
		syncGBA(runner);
}

void gblFinish(struct mGUIRunner* runner) {
	if (playMode == GBL_PLAY_GBONLINE) {
		gblGbOnlineFinish(runner);
		return;
	}
	if (playMode == GBL_PLAY_CELIO) {
		if (runner->core->platform(runner->core) == mPLATFORM_GBA)
			gblCelioEmuDetach(runner->core->board);
		return;
	}
	if (celioCart && runner->core->platform(runner->core) == mPLATFORM_GBA)
		gblCelioEmuDetach(runner->core->board);
	if (!runner->externalSave)
		return;
	if (playMode == GBL_PLAY_GBA) {
		rejoinCollect(runner, true);
		autoWriteCollect(runner, true);
	}
	gblPlayStopped(runner);
	if (playMode == GBL_PLAY_GB) {
		gblFinishGB(runner);
	} else {
		if (!checkpoint(runner->core, NULL)) {
			gblNotify(&runner->params, "Could not save the latest game data. Earlier copies are kept on the microSD card.");
		} else if (gblPending(&store.session)) {
			syncGBA(runner);
		}
	}
	gblLinkClose(&gblPlayLink);
}

/* ------------------------------------------------------------------------- settings */
static const char* testConnection(struct GUIParams* gui) {
	static char message[320];
	struct GBLLink link = {0};
	uint8_t version[3];
	if (!gblLinkOpen(&link, gui, false)) {
		snprintf(message, sizeof(message), "%s", gblLinkError(&link));
	} else if (!gblFirmware(&link.wire, version)) {
		snprintf(message, sizeof(message), "Found the GB-Link on USB, but it didn't report its firmware (%s).",
		         gblLinkError(&link));
	} else {
		snprintf(message, sizeof(message), "Connected over USB. GB-Link firmware %u.%u.%u.", version[0], version[1],
		         version[2]);
	}
	gblLinkClose(&link);
	return message;
}

static void settingsMenu(struct GUIParams* gui) {
	static char controller[48], screen[48], seed[64], write[64];
	struct GBLMenuItem items[] = {
		{"Test connection", "Find the GB-Link on USB and read its firmware"},
		{controller, "The GBA's buttons control the game while you play"},
		{screen, "Hold SELECT on the GBA for its menu (Pokemon games)"},
		{"Pokemon Enhancements", "Options for Pokemon Ruby, Sapphire, Emerald, FireRed, LeafGreen"},
		{write, "GBA games: when an in-game save goes to the cartridge"},
		{"Install GB-Link firmware 3.0.0", "The firmware this app needs; it comes with the app"},
	};
	struct GBLMenu menu = {.title = "Settings", .subtitle = GBL_APP_NAME, .items = items,
	                       .count = sizeof(items) / sizeof(*items), .panelTitle = "GB-Link on USB"};
	static char status[320] = "Not tested yet";
	while (appletMainLoop()) {
		snprintf(controller, sizeof(controller), "GBA as controller: %s", gblSettings.controller ? "On" : "Off");
		snprintf(screen, sizeof(screen), "GBA status screens: %s", gblSettings.secondScreen ? "On" : "Off");
		snprintf(write, sizeof(write), "Write saves to the cartridge: %s",
		         gblSettings.autoWrite ? "Right away" : "When you stop");
		menu.panelValue = status;
		const int choice = gblRunMenu(gui, &menu);
		if (choice < 0)
			break;
		switch (choice) {
		case 0:
			snprintf(status, sizeof(status), "%s", testConnection(gui));
			break;
		case 1:
			gblSettings.controller = !gblSettings.controller;
			gblSaveSettings();
			break;
		case 2:
			gblSettings.secondScreen = !gblSettings.secondScreen;
			gblSaveSettings();
			break;
		case 3: {
			struct GBLMenuItem pk[] = {
				{seed, "Random starting seed for original Emerald (never ROM hacks)"},
			};
			struct GBLMenu pm = {.title = "Pokemon Enhancements", .subtitle = "Settings", .items = pk, .count = 1};
			while (appletMainLoop()) {
				snprintf(seed, sizeof(seed), "Emerald seed fix: %s", gblSettings.emeraldSeedFix ? "On" : "Off");
				if (gblRunMenu(gui, &pm) < 0)
					break;
				gblSettings.emeraldSeedFix = !gblSettings.emeraldSeedFix;
				gblSaveSettings();
			}
			break;
		}
		case 4:
			gblSettings.autoWrite = !gblSettings.autoWrite;
			gblSaveSettings();
			break;
		case 5:
			gblFirmwareUpdate(gui);
			snprintf(status, sizeof(status), "Not tested yet");
			break;
		}
	}
}

/* --------------------------------------------------------------------------- main menu */
void gblMenu(struct mGUIRunner* runner) {
	static const struct GBLMenuItem items[] = {
		{"Play with your GBA cartridge", "mGBA with the cartridge's save, written back after"},
		{"Play a Game Boy / Color cartridge", "Same for .gb and .gbc games (GBA in GBC mode)"},
		{"Pokemon Bank", "Emerald, FireRed, LeafGreen boxes on the microSD card"},
		{"Game Boy Pokemon Bank", "Red, Blue, Yellow, Gold, Silver, Crystal"},
		{"Online link", "Link GBA, Game Boy and GBC games with players anywhere"},
		{"Cartridge tools", "Back up games and saves, restore a save, flash carts"},
		{"Browse ROMs", "Play from the microSD card with mGBA"},
		{"Settings", "Controller, status screens, saves, connection test"},
	};
	struct GUIParams* gui = &runner->params;
	gblStorage();
	loadSettings();
	struct GBLMenu menu = {.title = GBL_APP_NAME,
	                       .subtitle = GBL_SWITCH1 ? "Switch  /  mGBA  /  GB-Link" : "Switch 2  /  mGBA  /  GB-Link",
	                       .items = items,
	                       .count = sizeof(items) / sizeof(*items), .back = "B  Exit",
	                       .panelTitle = "Connection",
	                       .panelValue = "GB-Link on USB",
	                       .panelNote = GBL_SWITCH1 ?
	                           "Plug the GB-Link into the Switch (USB-C OTG adapter) or the dock. "
	                           "Switch the GBA on holding START + SELECT." :
	                           "Plug the GB-Link into the Switch 2's USB-C port or the dock. "
	                           "Switch the GBA on holding START + SELECT."};
	while (appletMainLoop()) {
		const int choice = gblRunMenu(gui, &menu);
		if (choice < 0)
			break;
		switch (choice) {
		case 0:
		case 1:
			playMode = choice == 0 ? GBL_PLAY_GBA : GBL_PLAY_GB;
			gblSetRomListMode(playMode);
			mGUIRunloop(runner);
			playMode = GBL_PLAY_NONE;
			break;
		case 2:
			gblBankMenu(gui);
			break;
		case 3:
			gblGBBankMenu(gui);
			break;
		case 4:
			gblCelioMenu(runner);
			break;
		case 5:
			gblToolsMenu(gui);
			break;
		case 6:
			playMode = GBL_PLAY_NONE;
			gblSetRomListMode(playMode);
			mGUIRunloop(runner);
			break;
		case 7:
			settingsMenu(gui);
			break;
		}
		GUIInvalidateKeys(gui);
	}
	gblLinkClose(&gblPlayLink);
	gblCloseMenuRenderer();
}
