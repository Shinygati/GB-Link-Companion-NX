/* SPDX-License-Identifier: GPL-3.0-only
 * Online link for Game Boy and Game Boy Color games, through gblink.io's servers: Tetris (and Tetris
 * 2, Blast, DX, Attack, Plus), Yoshi and Yoshi's Cookie, Dr. Mario, Pokemon TCG and Card GB2, and
 * PokemonGB Online's trades and battles. Each game's own web client runs here (gblink-js.c); the
 * Game Boy is a real one on the GB-Link (on the Switch's USB) or a ROM in mGBA with an emulated
 * GB-Link on its link port (gblink-gbemu.c).
 */
#include "gblink-app.h"
#include "gblink-device.h"
#include "gblink-gbemu.h"
#include "gblink-js.h"
#include "gblink-ui.h"
#include "cJSON.h"

#include <mgba/core/core.h>
#include <mgba-util/gui/font.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>

#define SCRIPTS "romfs:/gbonline"

/* ------------------------------------------------------------------------ the games */
enum Kind { K_LOBBY, K_TCG, K_POKEMON };

struct GBGame {
	const char* name;
	const char* description;
	const char* script; /* in romfs:/gbonline */
	enum Kind kind;
	int gen;            /* Pokemon */
	bool romOk;         /* a ROM in mGBA can play it */
	const char* onGameBoy; /* what to do on the Game Boy first */
};

static const struct GBGame games[] = {
	{"Tetris", "Tetris, Tetris 2, Blast, DX, Attack and Plus (Tetrilink)", "tetris/adapter.js", K_LOBBY, 0, true,
	 "Switch the Game Boy on with the game and leave it on its title or main menu."},
	{"Yoshi", "Yoshi and Yoshi's Cookie (Yoshilink)", "yoshi/adapter.js", K_LOBBY, 0, true,
	 "Switch the Game Boy on with the game and leave it on its main menu."},
	{"Dr. Mario", "2-player virus battles", "drmario/adapter.js", K_LOBBY, 0, true,
	 "Switch the Game Boy on with Dr. Mario and leave it on the main menu."},
	{"Pokemon TCG", "Trading Card Game and Card GB2 duels", "tcg/adapter.js", K_TCG, 0, true,
	 "In the game, talk to the Battle Center clerk, pick a deck and wait on \"Press START when ready\"."},
	{"Pokemon Red, Blue, Yellow", "Trades, the trade pool and battles (PokemonGB Online)", "pokemon/adapter.js",
	 K_POKEMON, 1, true, "In the game, go to a Pokemon Center's Cable Club and talk to the clerk."},
	{"Pokemon Gold, Silver, Crystal", "Trades, the trade pool, battles, Time Capsule", "pokemon/adapter.js",
	 K_POKEMON, 2, true, "In the game, go to a Pokemon Center's Cable Club (or the Time Capsule) and talk to "
	                     "the clerk."},
	{"Pokemon Ruby, Sapphire, Emerald, FR, LG", "Trades and the trade pool (PokemonGB Online, real GBA)",
	 "pokemon/adapter.js", K_POKEMON, 3, false,
	 "The GBA gets a trade program over the link: switch it on with the game in it, holding START and SELECT."},
};
enum { GAME_COUNT = sizeof(games) / sizeof(*games) };

unsigned gblGbOnlineGames(void) { return GAME_COUNT; }
const char* gblGbOnlineName(unsigned i) { return i < GAME_COUNT ? games[i].name : ""; }
const char* gblGbOnlineDescription(unsigned i) { return i < GAME_COUNT ? games[i].description : ""; }

/* ------------------------------------------------------------------------ the view the scripts show */
struct Action {
	char id[40], label[72], hint[96], input[8];
	int maxLength;
	bool primary;
};

struct View {
	char title[64], subtitle[112], status[200], detail[480], code[24], codeLabel[16];
	struct {
		char name[40], info[80];
		bool you;
	} players[6];
	int playerCount;
	struct Action actions[16];
	int actionCount;
	bool busy, error, hasProgress;
	char progressLabel[48];
	int done, total;
	char log[4][128];
	int logCount;
};

/* the app's fonts are ASCII: the pages' accents and symbols become their nearest */
static void asciify(char* out, size_t size, const char* in) {
	static const struct {
		const char* from;
		const char* to;
	} map[] = {{"\xC3\xA9", "e"}, {"\xC3\xA8", "e"}, {"\xC3\x89", "E"}, {"\xC3\xA0", "a"}, {"\xC3\xA2", "a"},
	           {"\xC3\xB4", "o"}, {"\xC3\xB6", "o"}, {"\xC3\xBC", "u"}, {"\xC3\xA4", "a"}, {"\xC3\xA7", "c"},
	           {"\xC2\xB7", "-"}, {"\xE2\x9C\x93", "(on)"}, {"\xE2\x80\x94", "-"}, {"\xE2\x80\x93", "-"},
	           {"\xE2\x80\x98", "'"}, {"\xE2\x80\x99", "'"}, {"\xE2\x80\x9C", "\""}, {"\xE2\x80\x9D", "\""},
	           {"\xE2\x80\xA6", "..."}, {"\xC3\x97", "x"}};
	size_t o = 0;
	while (*in && o + 1 < size) {
		const unsigned char c = (unsigned char) *in;
		if (c < 0x80) {
			out[o++] = *in++;
			continue;
		}
		bool done = false;
		for (size_t i = 0; i < sizeof(map) / sizeof(*map) && !done; ++i) {
			const size_t n = strlen(map[i].from);
			if (!strncmp(in, map[i].from, n)) {
				for (const char* t = map[i].to; *t && o + 1 < size; ++t)
					out[o++] = *t;
				in += n;
				done = true;
			}
		}
		if (!done) { // skip the whole character
			++in;
			while (((unsigned char) *in & 0xC0) == 0x80)
				++in;
		}
	}
	out[o] = 0;
}

static void copyStr(char* out, size_t size, const cJSON* o, const char* key) {
	const cJSON* v = cJSON_GetObjectItem(o, key);
	asciify(out, size, cJSON_IsString(v) ? v->valuestring : "");
}

static bool flag(const cJSON* o, const char* key) { return cJSON_IsTrue(cJSON_GetObjectItem(o, key)); }

static void parseView(const char* json, struct View* v) {
	memset(v, 0, sizeof(*v));
	cJSON* o = cJSON_Parse(json);
	if (!o)
		return;
	copyStr(v->title, sizeof(v->title), o, "title");
	copyStr(v->subtitle, sizeof(v->subtitle), o, "subtitle");
	copyStr(v->status, sizeof(v->status), o, "status");
	copyStr(v->detail, sizeof(v->detail), o, "detail");
	copyStr(v->code, sizeof(v->code), o, "code");
	copyStr(v->codeLabel, sizeof(v->codeLabel), o, "codeLabel");
	v->busy = flag(o, "busy");
	v->error = flag(o, "error");
	const cJSON* item;
	cJSON_ArrayForEach(item, cJSON_GetObjectItem(o, "players")) {
		if (v->playerCount >= 6)
			break;
		copyStr(v->players[v->playerCount].name, sizeof(v->players[0].name), item, "name");
		copyStr(v->players[v->playerCount].info, sizeof(v->players[0].info), item, "info");
		v->players[v->playerCount].you = flag(item, "you");
		++v->playerCount;
	}
	cJSON_ArrayForEach(item, cJSON_GetObjectItem(o, "actions")) {
		if (v->actionCount >= 16)
			break;
		struct Action* a = &v->actions[v->actionCount++];
		copyStr(a->id, sizeof(a->id), item, "id");
		copyStr(a->label, sizeof(a->label), item, "label");
		copyStr(a->hint, sizeof(a->hint), item, "hint");
		copyStr(a->input, sizeof(a->input), item, "input");
		const cJSON* m = cJSON_GetObjectItem(item, "maxLength");
		a->maxLength = cJSON_IsNumber(m) ? m->valueint : 8;
		a->primary = flag(item, "primary");
	}
	cJSON_ArrayForEach(item, cJSON_GetObjectItem(o, "log")) {
		if (v->logCount >= 4 || !cJSON_IsString(item))
			break;
		asciify(v->log[v->logCount++], sizeof(v->log[0]), item->valuestring);
	}
	const cJSON* p = cJSON_GetObjectItem(o, "progress");
	if (cJSON_IsObject(p)) {
		v->hasProgress = true;
		copyStr(v->progressLabel, sizeof(v->progressLabel), p, "label");
		const cJSON* d = cJSON_GetObjectItem(p, "done");
		const cJSON* t = cJSON_GetObjectItem(p, "total");
		v->done = cJSON_IsNumber(d) ? d->valueint : 0;
		v->total = cJSON_IsNumber(t) ? t->valueint : 0;
	}
	cJSON_Delete(o);
}

/* the latest view; true when it changed */
static struct View view;
static unsigned viewCount;
static int selected;
static char selectedId[40];

static bool refreshView(void) {
	static char json[16384];
	const unsigned count = gblJsView(json, sizeof(json));
	if (count == viewCount)
		return false;
	viewCount = count;
	parseView(json, &view);
	// keep the same button selected when the buttons change
	selected = 0;
	for (int i = 0; i < view.actionCount; ++i)
		if (!strcmp(view.actions[i].id, selectedId))
			selected = i;
	if (view.actionCount && !selectedId[0])
		for (int i = 0; i < view.actionCount; ++i)
			if (view.actions[i].primary) {
				selected = i;
				break;
			}
	if (view.actionCount)
		snprintf(selectedId, sizeof(selectedId), "%s", view.actions[selected].id);
	return true;
}

static void press(const struct Action* a, const char* value) {
	cJSON* o = cJSON_CreateObject();
	cJSON_AddStringToObject(o, "id", a->id);
	if (value)
		cJSON_AddStringToObject(o, "value", value);
	char* json = cJSON_PrintUnformatted(o);
	if (json) {
		gblJsAction(json);
		free(json);
	}
	cJSON_Delete(o);
}

/* ------------------------------------------------------------------------ entering a code */
/* letters and digits (a lobby code) or digits only (a room number); false on B */
static bool enterCode(struct GUIParams* gui, const char* title, const char* subtitle, bool digits, int maxLength,
                      char* out, size_t size) {
	(void) gui;
	static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
	static const char numbers[] = "1234567890";
	const char* keys = digits ? numbers : letters;
	const int keyCount = (int) strlen(keys) + 2; /* Del, OK */
	const int columns = digits ? 3 : 10;
	char code[16] = "";
	int at = 0;
	if (maxLength <= 0 || maxLength > 12)
		maxLength = 12;
	PadState pad;
	padInitializeDefault(&pad);
	padUpdate(&pad);
	while (appletMainLoop()) {
		padUpdate(&pad);
		const u64 down = padGetButtonsDown(&pad);
		const int n = (int) strlen(code);
		if (down & HidNpadButton_B)
			return false;
		if (down & HidNpadButton_AnyLeft)
			at = at % columns ? at - 1 : (at + columns - 1 < keyCount ? at + columns - 1 : keyCount - 1);
		if (down & HidNpadButton_AnyRight)
			at = (at % columns == columns - 1 || at == keyCount - 1) ? at - at % columns : at + 1;
		if (down & HidNpadButton_AnyUp)
			at = at >= columns ? at - columns : (at + columns * ((keyCount - 1 - at) / columns));
		if (down & HidNpadButton_AnyDown)
			at = at + columns < keyCount ? at + columns : at % columns;
		if ((down & HidNpadButton_Y) && n)
			code[n - 1] = 0;
		bool ok = (down & HidNpadButton_Plus) && n;
		if (down & HidNpadButton_A) {
			if (at == keyCount - 2) {
				if (n)
					code[n - 1] = 0;
			} else if (at == keyCount - 1) {
				ok = n > 0;
			} else if (n < maxLength) {
				code[n] = keys[at];
				code[n + 1] = 0;
			}
		}
		if (ok) {
			snprintf(out, size, "%s", code);
			return true;
		}

		gblScreen(title, subtitle, "D-pad  Move     A  Press     Y  Delete     +  Done", "B  Back");
		gblCard(62, 158, 1156, 96, GBL_PANEL, GBL_EDGE);
		char shown[40];
		snprintf(shown, sizeof(shown), "%s%s", code, n < maxLength ? "_" : "");
		gblText(90, 176, GBL_TITLE, GBL_ACCENT, shown);
		const int keyW = digits ? 140 : 104, keyH = digits ? 84 : 80, gap = 10;
		const int left = digits ? 62 + (1156 - (columns * keyW + (columns - 1) * gap)) / 2 : 62;
		for (int i = 0; i < keyCount; ++i) {
			const int x = left + (i % columns) * (keyW + gap), y = 280 + (i / columns) * (keyH + gap);
			const bool on = i == at;
			char label[8];
			if (i == keyCount - 2)
				snprintf(label, sizeof(label), "Del");
			else if (i == keyCount - 1)
				snprintf(label, sizeof(label), "OK");
			else
				snprintf(label, sizeof(label), "%c", keys[i]);
			gblCard(x, y, keyW, keyH, on ? GBL_ACCENT_BG : GBL_PANEL, on ? GBL_ACCENT : GBL_EDGE);
			gblText(x + (keyW - gblTextWidth(GBL_LABEL, label)) / 2, y + keyH / 2 - 18, GBL_LABEL, on ? GBL_ACCENT : GBL_INK,
			        label);
		}
		gblPresent(gui);
	}
	return false;
}

/* ------------------------------------------------------------------------ the session screen (a real Game Boy) */
static void drawSession(const struct GBGame* g) {
	char subtitle[160];
	snprintf(subtitle, sizeof(subtitle), "%s", view.subtitle[0] ? view.subtitle : g->description);
	gblScreen(view.title[0] ? view.title : g->name, subtitle,
	          view.actionCount ? "D-pad  Move     A  Press" : NULL, "B  Leave");

	// the lobby and the players
	gblCard(62, 158, 704, 236, GBL_PANEL, GBL_EDGE);
	int y = 172;
	if (view.code[0]) {
		gblText(90, y, GBL_SMALL, GBL_MUTED, view.codeLabel[0] ? view.codeLabel : "Lobby");
		gblText(90, y + 26, GBL_TITLE, GBL_ACCENT, view.code);
		y += 96;
	} else {
		gblText(90, y, GBL_SMALL, GBL_MUTED, "Players");
		y += 34;
	}
	if (!view.playerCount)
		gblText(90, y, GBL_LABEL, GBL_MUTED, view.code[0] ? "Nobody yet" : "-");
	for (int i = 0; i < view.playerCount && y < 370; ++i, y += 34) {
		char who[64];
		snprintf(who, sizeof(who), "%s%s", view.players[i].name, view.players[i].you ? "  (you)" : "");
		gblText(90, y, GBL_LABEL, view.players[i].you ? GBL_ACCENT : GBL_INK, who);
		if (view.players[i].info[0])
			gblText(420, y + 6, GBL_SMALL, GBL_MUTED, view.players[i].info);
	}

	// the buttons
	enum { ROWS = 4, ROW_H = 62 };
	int first = 0;
	if (view.actionCount > ROWS && selected >= ROWS - 1)
		first = selected - (ROWS - 1);
	for (int i = first; i < view.actionCount && i < first + ROWS; ++i) {
		const int by = 410 + (i - first) * ROW_H;
		const bool on = i == selected;
		gblCard(62, by, 704, ROW_H - 8, on ? GBL_ACCENT_BG : GBL_PANEL, on ? GBL_ACCENT : GBL_EDGE);
		gblText(86, by + 9, GBL_LABEL, on ? GBL_ACCENT : GBL_INK, view.actions[i].label);
		if (view.actions[i].hint[0])
			gblText(766 - 24 - gblTextWidth(GBL_SMALL, view.actions[i].hint), by + 16, GBL_SMALL, GBL_MUTED,
			        view.actions[i].hint);
	}
	if (view.actionCount > ROWS)
		gblText(86, 410 + ROWS * ROW_H - 4, GBL_SMALL, GBL_MUTED, "More below: D-pad down");

	// what's happening
	gblCard(802, 158, 416, 492, GBL_PANEL, GBL_EDGE);
	gblText(828, 176, GBL_SMALL, GBL_MUTED, view.error ? "Problem" : view.busy ? "Working..." : "Now");
	y = gblTextWrap(828, 206, 365, GBL_LABEL, view.error ? GBL_BAD : GBL_ACCENT, view.status[0] ? view.status : "-", 32);
	if (view.detail[0]) {
		y += 10;
		y = gblTextWrap(828, y, 365, GBL_SMALL, GBL_INK, view.detail, 26);
	}
	if (view.hasProgress && view.total > 0) {
		y += 16;
		gblText(828, y, GBL_SMALL, GBL_MUTED, view.progressLabel);
		y += 30;
		gblRounded(828, y, 365, 10, 5, GBL_EDGE);
		gblRounded(828, y, 365 * (view.done > view.total ? view.total : view.done) / view.total, 10, 5, GBL_ACCENT);
		y += 18;
	}
	if (view.logCount && y < 520) {
		y += 16;
		gblFill(828, y, 365, 1, GBL_EDGE);
		y += 12;
		for (int i = 0; i < view.logCount && y < 620; ++i)
			y = gblTextWrap(828, y, 365, GBL_SMALL, GBL_MUTED, view.log[i], 24) + 4;
	}
}

static bool sessionInput(struct GUIParams* gui, const struct GBGame* g, u64 down) {
	if (down & HidNpadButton_AnyUp && selected > 0)
		--selected;
	if (down & HidNpadButton_AnyDown && selected + 1 < view.actionCount)
		++selected;
	if (view.actionCount)
		snprintf(selectedId, sizeof(selectedId), "%s", view.actions[selected].id);
	if ((down & HidNpadButton_A) && selected < view.actionCount) {
		const struct Action a = view.actions[selected];
		if (a.input[0]) {
			char code[16];
			if (enterCode(gui, a.label, g->name, !strcmp(a.input, "digits"), a.maxLength, code, sizeof(code)))
				press(&a, code);
		} else {
			press(&a, NULL);
		}
	}
	return true;
}

static void runDevice(struct GUIParams* gui, const struct GBGame* g, const char* options) {
	struct GBLDevice device;
	struct GBLWire wire;
	gblDrawProgress(gui, "Connecting to the GB-Link...", 0, 0);
	if (!gblDeviceOpen(&device, &wire)) {
		gblNotify(gui, gblDeviceError(&device));
		return;
	}
	const struct GBLJsLink link = {GBLJS_LINK_STREAM, wire.io.context, wire.io.send, wire.io.receive,
	                               device.vid ? device.vid : 0x1209, device.pid ? device.pid : 0xB011};
	viewCount = 0;
	selectedId[0] = 0;
	if (!gblJsStart(SCRIPTS, g->script, &link, options)) {
		gblNotify(gui, "Couldn't start the online session.");
		gblDeviceClose(&device);
		return;
	}
	PadState pad;
	padInitializeDefault(&pad);
	padUpdate(&pad);
	while (appletMainLoop()) {
		refreshView();
		padUpdate(&pad);
		const u64 down = padGetButtonsDown(&pad);
		if ((down & HidNpadButton_B) && gblConfirm(gui, "Leave? The online session ends.")) {
			padUpdate(&pad);
			break;
		}
		sessionInput(gui, g, down & ~HidNpadButton_B);
		drawSession(g);
		gblPresent(gui);
		svcSleepThread(16000000);
	}
	gblJsStop();
	gblDeviceClose(&device);
}

/* ------------------------------------------------------------------------ a ROM in mGBA */
static struct {
	bool on, started;
	const struct GBGame* game;
	const char* options;
	PadState pad;
	bool padReady;
} rom;

static void runRom(struct mGUIRunner* runner, const struct GBGame* g, const char* options) {
	char path[768];
	gblSetRomListMode(GBL_PLAY_GBONLINE);
	if (!gblSelectRom(runner, path, sizeof(path), NULL))
		return;
	viewCount = 0;
	selectedId[0] = 0;
	rom.on = true;
	rom.started = false;
	rom.game = g;
	rom.options = options;
	rom.padReady = false;
	gblPlayGbOnlineRom(runner, path); // the session starts once the game is loaded (gblGbOnlinePrepare)
	rom.on = false;
	gblJsStop();
	gblGbEmuClear();
	if (!rom.started)
		gblNotify(&runner->params, "The online session didn't start.");
}

bool gblGbOnlinePrepare(struct mGUIRunner* runner) {
	if (runner->core->platform(runner->core) != mPLATFORM_GB) {
		gblNotify(&runner->params, "That's not a Game Boy or Game Boy Color ROM.");
		return false;
	}
	gblGbEmuClear();
	gblGbEmuAttach(runner->core->board);
	if (rom.on && !gblJsRunning()) {
		// the game's there to answer the link from the start
		const struct GBLJsLink link = {GBLJS_LINK_STREAM, NULL, gblGbEmuSend, gblGbEmuReceive, 0x1209, 0xB011};
		rom.started = gblJsStart(SCRIPTS, rom.game->script, &link, rom.options);
	}
	return true;
}

void gblGbOnlineFinish(struct mGUIRunner* runner) {
	if (runner->core && runner->core->platform(runner->core) == mPLATFORM_GB)
		gblGbEmuDetach(runner->core->board);
}

/* once a frame while the game runs: L picks a button of the session, R presses it */
void gblGbOnlineFrame(struct mGUIRunner* runner) {
	(void) runner;
	gblGbEmuReschedule();
	if (!rom.on)
		return;
	if (!rom.padReady) {
		padInitializeDefault(&rom.pad);
		rom.padReady = true;
	}
	refreshView();
	padUpdate(&rom.pad);
	const u64 down = padGetButtonsDown(&rom.pad);
	int usable[16], count = 0;
	for (int i = 0; i < view.actionCount; ++i)
		if (!view.actions[i].input[0])
			usable[count++] = i;
	if (!count)
		return;
	int at = 0;
	for (int i = 0; i < count; ++i)
		if (usable[i] == selected)
			at = i;
	if (down & HidNpadButton_L) {
		at = (at + 1) % count;
		selected = usable[at];
		snprintf(selectedId, sizeof(selectedId), "%s", view.actions[selected].id);
	}
	if (down & HidNpadButton_R)
		press(&view.actions[usable[at]], NULL);
}

/* the session's state beside the game picture */
static int wrapLines(struct GUIFont* font, int x, int y, int width, uint32_t color, const char* text, int maxLines) {
	const int h = (int) GUIFontHeight(font);
	char line[160];
	int lines = 0;
	while (*text && lines < maxLines) {
		size_t fit = 0, lastSpace = 0;
		while (text[fit] && fit + 1 < sizeof(line)) {
			if ((int) GUIFontSpanCountWidth(font, text, fit + 1) > width)
				break;
			if (text[fit] == ' ')
				lastSpace = fit;
			++fit;
		}
		if (text[fit] && lastSpace)
			fit = lastSpace + 1;
		if (!fit)
			fit = 1;
		snprintf(line, sizeof(line), "%.*s", (int) fit, text);
		GUIFontPrint(font, x, y, GUI_ALIGN_LEFT, color, line);
		y += h;
		text += fit;
		++lines;
	}
	return y;
}

void gblGbOnlineOverlay(struct mGUIRunner* runner) {
	gblPlayOverlay(runner); // a cartridge game's GBA, when it needs attention
	if (!rom.on)
		return;
	struct GUIFont* font = runner->params.font;
	const int w = (int) runner->params.width, h = (int) GUIFontHeight(font);
	const int panelW = 236, x0 = w - panelW + 8;
	int y = h;
	const uint32_t white = 0xFFFFFFFF, grey = 0xFFB0B0B0, accent = 0xFFCBE07C, bad = 0xFF7C7CF0;
	GUIFontPrint(font, x0, y, GUI_ALIGN_LEFT, accent, view.title[0] ? view.title : rom.game->name);
	y += h;
	if (view.code[0]) {
		char code[48];
		snprintf(code, sizeof(code), "%s %s", view.codeLabel[0] ? view.codeLabel : "Lobby", view.code);
		GUIFontPrint(font, x0, y, GUI_ALIGN_LEFT, white, code);
		y += h;
	}
	y += h / 3;
	y = wrapLines(font, x0, y, panelW - 16, view.error ? bad : white, view.status, 4);
	if (view.detail[0])
		y = wrapLines(font, x0, y, panelW - 16, grey, view.detail, 6);
	y += h / 3;
	for (int i = 0; i < view.playerCount && i < 4; ++i) {
		char who[128];
		snprintf(who, sizeof(who), "%s%s", view.players[i].you ? "* " : "", view.players[i].name);
		GUIFontPrint(font, x0, y, GUI_ALIGN_LEFT, view.players[i].you ? accent : white, who);
		y += h;
		if (view.players[i].info[0])
			y = wrapLines(font, x0 + 12, y, panelW - 28, grey, view.players[i].info, 2);
	}
	if (view.hasProgress && view.total > 0) {
		char p[64];
		snprintf(p, sizeof(p), "%d%%", view.done * 100 / view.total);
		GUIFontPrint(font, x0, y, GUI_ALIGN_LEFT, grey, p);
		y += h;
	}
	// the buttons: the chosen one, and how to use them
	int count = 0;
	for (int i = 0; i < view.actionCount; ++i)
		if (!view.actions[i].input[0])
			++count;
	if (count && selected < view.actionCount && !view.actions[selected].input[0]) {
		const int bottom = (int) runner->params.height - h * 3;
		y = y > bottom ? y : bottom;
		char b[96];
		snprintf(b, sizeof(b), "R: %s", view.actions[selected].label);
		wrapLines(font, x0, y, panelW - 16, accent, b, 2);
		GUIFontPrint(font, x0, (int) runner->params.height - h, GUI_ALIGN_LEFT, grey,
		             count > 1 ? "L: next choice" : "");
	}
}

bool gblGbOnlineActive(void) { return rom.on; }

/* ------------------------------------------------------------------------ choosing */
static char playerName[24];

static const char* name(void) {
	if (!playerName[0]) {
		AccountUid uid;
		AccountProfile profile;
		AccountProfileBase base;
		if (R_SUCCEEDED(accountInitialize(AccountServiceType_Application))) {
			if (R_SUCCEEDED(accountGetPreselectedUser(&uid)) && R_SUCCEEDED(accountGetProfile(&profile, uid))) {
				if (R_SUCCEEDED(accountProfileGet(&profile, NULL, &base)))
					snprintf(playerName, sizeof(playerName), "%s", base.nickname);
				accountProfileClose(&profile);
			}
			accountExit();
		}
	}
	return playerName;
}

static void addName(cJSON* o) {
	if (name()[0])
		cJSON_AddStringToObject(o, "name", name());
}

static void run(struct mGUIRunner* runner, const struct GBGame* g, bool romMode, cJSON* options) {
	char* json = cJSON_PrintUnformatted(options);
	if (json) {
		if (romMode)
			runRom(runner, g, json);
		else
			runDevice(&runner->params, g, json);
		free(json);
	}
	GUIInvalidateKeys(&runner->params);
}

/* find a match, create a lobby, join one */
static void lobbyMenu(struct mGUIRunner* runner, const struct GBGame* g, bool romMode, const char* cart) {
	struct GUIParams* gui = &runner->params;
	static const struct GBLMenuItem items[] = {
		{"Find a match", "Play a random opponent"},
		{"Create a lobby", "You get a code to give a friend"},
		{"Join a lobby", "Enter the code a friend has"},
	};
	struct GBLMenu menu = {
		.title = g->name,
		.subtitle = romMode ? "A ROM here in mGBA" : "A real Game Boy on the GB-Link",
		.items = items,
		.count = 3,
		.panelTitle = "On the Game Boy",
		.panelValue = romMode ? "You choose the ROM next" : "Link cable in the GB-Link",
		.panelNote = g->onGameBoy,
		.hint = romMode ? "While the game runs, the session shows beside it: L picks a choice, R presses it." :
		                  "The Switch needs the internet.",
	};
	while (appletMainLoop()) {
		const int choice = gblRunMenu(gui, &menu);
		if (choice < 0)
			return;
		cJSON* o = cJSON_CreateObject();
		addName(o);
		if (cart)
			cJSON_AddStringToObject(o, "cart", cart);
		cJSON_AddStringToObject(o, "origin", g->kind == K_TCG ? "https://tcg.gblink.io" :
		                                         strstr(g->script, "tetris") ? "https://tetris.gblink.io" :
		                                         strstr(g->script, "yoshi")  ? "https://yoshi.gblink.io" :
		                                                                       "https://drmario.gblink.io");
		bool go = true;
		if (choice == 0) {
			cJSON_AddStringToObject(o, "mode", "match");
		} else if (choice == 1) {
			cJSON_AddStringToObject(o, "mode", "create");
		} else {
			char code[8];
			go = enterCode(gui, "Join a lobby", "The code your friend's screen shows", false, 4, code, sizeof(code));
			cJSON_AddStringToObject(o, "mode", "join");
			cJSON_AddStringToObject(o, "code", code);
		}
		if (go)
			run(runner, g, romMode, o);
		cJSON_Delete(o);
		GUIInvalidateKeys(gui);
	}
}

static void pokemonMenu(struct mGUIRunner* runner, const struct GBGame* g, bool romMode) {
	struct GUIParams* gui = &runner->params;
	struct GBLMenuItem items[5];
	unsigned count = 0;
	items[count++] = (struct GBLMenuItem) {"Trade with a friend", "Both of you enter the same room number"};
	items[count++] = (struct GBLMenuItem) {"Trade pool", "Trade with the server's pool of Pokemon"};
	if (g->gen != 3)
		items[count++] = (struct GBLMenuItem) {"Battle a friend", "Both of you enter the same room number"};
	if (g->gen == 2) {
		items[count++] = (struct GBLMenuItem) {"Time Capsule trade", "With a friend's Red, Blue or Yellow"};
	}
	struct GBLMenu menu = {
		.title = g->name,
		.subtitle = romMode ? "A ROM here in mGBA" : g->gen == 3 ? "A real GBA on the GB-Link" :
		                                                          "A real Game Boy on the GB-Link",
		.items = items,
		.count = count,
		.panelTitle = "In the game",
		.panelValue = "Cable Club",
		.panelNote = g->onGameBoy,
		.hint = "Your trades go through PokemonGB Online's server, with its own checks of the Pokemon.",
	};
	while (appletMainLoop()) {
		const int choice = gblRunMenu(gui, &menu);
		if (choice < 0)
			return;
		const char* title = items[choice].title;
		const bool pool = !strcmp(title, "Trade pool");
		const bool battle = !strcmp(title, "Battle a friend");
		const bool capsule = !strcmp(title, "Time Capsule trade");
		char room[8] = "";
		if (!pool && !enterCode(gui, "Room number", "Up to 5 digits: the other player enters the same", true, 5, room,
		                        sizeof(room))) {
			GUIInvalidateKeys(gui);
			continue;
		}
		cJSON* o = cJSON_CreateObject();
		char gen[2] = {(char) ('0' + g->gen), 0};
		cJSON_AddStringToObject(o, "gen", gen);
		cJSON_AddStringToObject(o, "trade", pool ? "pool" : battle ? "battle" : "link");
		cJSON_AddStringToObject(o, "room", room);
		cJSON_AddBoolToObject(o, "timeCapsule", capsule);
		cJSON_AddStringToObject(o, "origin", "https://pokemon.gblink.io");
		run(runner, g, romMode, o);
		cJSON_Delete(o);
		GUIInvalidateKeys(gui);
	}
}

static void gameMenu(struct mGUIRunner* runner, const struct GBGame* g, bool romMode) {
	if (g->kind == K_POKEMON) {
		pokemonMenu(runner, g, romMode);
		return;
	}
	if (g->kind == K_TCG) {
		static const struct GBLMenuItem carts[] = {
			{"Pokemon Trading Card Game", "The English or European game"},
			{"Pokemon Card GB2", "GR-dan Sanjou! (Japanese, or its English patch)"},
		};
		struct GBLMenu menu = {.title = g->name, .subtitle = "Which game?", .items = carts, .count = 2,
		                       .panelTitle = "Both players", .panelValue = "Need the same game",
		                       .panelNote = "The Japanese Pokemon Card GB (the first one) isn't supported."};
		while (appletMainLoop()) {
			const int choice = gblRunMenu(&runner->params, &menu);
			if (choice < 0)
				return;
			lobbyMenu(runner, g, romMode, choice ? "gb2" : "tcg");
			GUIInvalidateKeys(&runner->params);
		}
		return;
	}
	lobbyMenu(runner, g, romMode, NULL);
}

void gblGbOnlineMenu(struct mGUIRunner* runner, unsigned index) {
	if (index >= GAME_COUNT)
		return;
	const struct GBGame* g = &games[index];
	struct GUIParams* gui = &runner->params;
	if (!g->romOk) {
		gameMenu(runner, g, false);
		return;
	}
	static const struct GBLMenuItem items[] = {
		{"Real Game Boy", "The cartridge in a Game Boy, linked through the GB-Link"},
		{"ROM here in mGBA", "The game's ROM played on the Switch: no GB-Link or Game Boy needed"},
	};
	struct GBLMenu menu = {.title = g->name, .subtitle = g->description, .items = items, .count = 2,
	                       .panelTitle = "How will you play?", .panelValue = "Either way works",
	                       .panelNote = "Players on real Game Boys, ROMs and the gblink.io pages can all play "
	                                    "each other."};
	while (appletMainLoop()) {
		const int choice = gblRunMenu(gui, &menu);
		if (choice < 0)
			return;
		gameMenu(runner, g, choice == 1);
		GUIInvalidateKeys(gui);
	}
}
