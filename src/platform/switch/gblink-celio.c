/* SPDX-License-Identifier: GPL-3.0-only
 * Celio online link (celi0.link): GBA games linking over the link cable (multiplayer mode) with
 * players anywhere, through the Celio server. It's made around the Pokemon games. The game runs in mGBA (a ROM, or
 * the GBA cartridge's game with its save over the GB-Link) and the Switch does the linking itself (it needs the
 * internet); this starts or joins a session and shows how it's going.
 */
#include "gblink-app.h"
#include "gblink-celio-types.h"
#include "gblink-ui.h"
#include "gblink-celio-net.h"

#include <stdio.h>
#include <string.h>

enum { PANEL_LEFT = 802 };

/* ------------------------------------------------------------------------ the games */
struct CelioGame {
	const char* name;
	const char* description;
	unsigned mode, variant;
	unsigned maxPlayers;
	const char* howTo; /* once linked */
};

static const struct CelioGame games[] = {
	{"Pokemon Ruby, Sapphire, Emerald, FireRed, LeafGreen", "Trades, battles and record mixing", GBL_CELIO_MODE_GBA_LINK,
	 0, 4, "Go upstairs in a Pokemon Center and talk to the clerk for trades or battles."},
	{"Advance Wars", "Link Mode battles (and custom maps)", GBL_CELIO_MODE_ADVANCE_WARS, 1, 4,
	 "Now open Link Mode in Advance Wars. Go through the setup menus carefully to avoid desyncs; sending a custom "
	 "map can take several minutes."},
	{"Advance Wars 2", "Link Mode battles (and custom maps)", GBL_CELIO_MODE_ADVANCE_WARS, 2, 4,
	 "Now open Link Mode in Advance Wars 2. Go through the setup menus carefully to avoid desyncs; sending a "
	 "custom map can take several minutes."},
	{"Other GBA games", "Any game that links by cable in multiplayer mode (may not work)", GBL_CELIO_MODE_GBA_LINK, 0, 4,
	 "Start the game's link mode, the way you would with a link cable."},
};
static const struct CelioGame* game = &games[0];

/* ------------------------------------------------------------------------ the session number */
/* a number pad: returns false on B */
static bool enterNumber(struct GUIParams* gui, char* out, size_t size) {
	static const char* const keys[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "Del", "0", "OK"};
	char number[12] = "";
	unsigned at = 0;
	PadState pad;
	padInitializeDefault(&pad);
	padUpdate(&pad);
	while (appletMainLoop()) {
		padUpdate(&pad);
		const u64 down = padGetButtonsDown(&pad);
		if (down & HidNpadButton_B)
			return false;
		if (down & HidNpadButton_AnyLeft)
			at = at % 3 ? at - 1 : at + 2;
		if (down & HidNpadButton_AnyRight)
			at = at % 3 == 2 ? at - 2 : at + 1;
		if (down & HidNpadButton_AnyUp)
			at = (at + 9) % 12;
		if (down & HidNpadButton_AnyDown)
			at = (at + 3) % 12;
		size_t n = strlen(number);
		if (down & HidNpadButton_Y && n)
			number[n - 1] = '\0';
		if (down & HidNpadButton_Plus && n) {
			snprintf(out, size, "%s", number);
			return true;
		}
		if (down & HidNpadButton_A) {
			if (at == 9 && n)
				number[n - 1] = '\0';
			else if (at == 11 && n) {
				snprintf(out, size, "%s", number);
				return true;
			} else if (at != 9 && at != 11 && n + 1 < sizeof(number) - 3)
				strcat(number, keys[at]);
		}

		gblScreen("Join a session", "The number another player's screen shows", "D-pad  Move     A  Press     Y  Delete     +  Join",
		          "B  Back");
		// the number so far
		gblCard(340, 170, 600, 96, GBL_PANEL, GBL_ACCENT);
		const char* shown = number[0] ? number : "----";
		gblText(640 - gblTextWidth(GBL_TITLE, shown) / 2, 186, GBL_TITLE, number[0] ? GBL_INK : GBL_EDGE, shown);
		// the keys
		for (unsigned i = 0; i < 12; ++i) {
			const int x = 430 + (int) (i % 3) * 145, y = 290 + (int) (i / 3) * 88;
			const bool on = i == at;
			gblCard(x, y, 130, 76, on ? GBL_ACCENT_BG : GBL_PANEL, on ? GBL_ACCENT : GBL_EDGE);
			const enum GBLFont font = i == 9 || i == 11 ? GBL_LABEL : GBL_TITLE;
			const int ty = font == GBL_TITLE ? y + 6 : y + 20;
			gblText(x + 65 - gblTextWidth(font, keys[i]) / 2, ty, font, on ? GBL_ACCENT : GBL_INK, keys[i]);
		}
		gblPresent(gui);
	}
	return false;
}

/* ------------------------------------------------------------------------ the session screen */
static const char* linkStatusText(uint16_t s) {
	switch (s) {
	case 0xFF01: return "Waiting for the game";
	case 0xFF02: return "Setting up the players";
	case 0xFF03: return "Shaking hands";
	case 0xFF04: return "Handshake done";
	case 0xFF05: return "Linked!";
	case 0xFF06: return "Reconnecting...";
	case 0xFF07: return "Link closed";
	case 0xFF08: return "GB-Link ready";
	case 0xFF0A: return "Session started";
	default: return s ? "Working..." : "-";
	}
}

static bool romMode; /* the game runs in mGBA (a ROM, or the cartridge's game): always now */
static bool cartMode; /* with romMode: the GBA cartridge's save, read over the GB-Link (Switch 1) */
static bool gameStarted; /* the game has been started in this session (it starts by itself the first time) */

static void drawSession(const GBLCelioStatus* st, bool created, unsigned players) {
	char id[32];
	snprintf(id, sizeof(id), "%.*s", (int) sizeof(st->id), st->id);
	const bool over = st->state == GBL_CELIO_FAILED || st->state == GBL_CELIO_ENDED;
	gblScreen("Online link", game->name, romMode && !over && st->id[0] && gameStarted ? "A  Start the game again" : NULL,
	          over ? "B  Back" : "B  Leave the session");

	// the session number
	gblCard(62, 158, 716, 200, GBL_PANEL, GBL_EDGE);
	gblText(90, 176, GBL_SMALL, GBL_MUTED, "Session");
	if (id[0]) {
		gblText(90, 206, GBL_TITLE, GBL_ACCENT, id);
		gblTextWrap(90, 290, 660, GBL_SMALL, GBL_INK,
		            created ? "Give this number to the other players: they choose Join a session." :
		                      "You're in this session.", 26);
	} else {
		gblText(90, 214, GBL_LABEL, GBL_MUTED, st->state == GBL_CELIO_FAILED ? "-" : "Getting a session...");
	}

	// the steps
	static const char* const steps[] = {"Celio server", "Session", "Other players", "GB-Link link mode", "Linked"};
	static const char* const romSteps[] = {"Celio server", "Session", "Other players", "Link mode", "Linked"};
	unsigned reached = 0;
	switch (st->state) {
	case GBL_CELIO_CONNECTING: reached = 0; break;
	case GBL_CELIO_WAITING: reached = 2; break;
	case GBL_CELIO_LINKING: reached = 3; break;
	case GBL_CELIO_READY: reached = st->linkStatus == 0xFF05 ? 5 : 4; break;
	default: reached = 0; break;
	}
	const bool bad = st->state == GBL_CELIO_FAILED || st->state == GBL_CELIO_ENDED;
	for (unsigned i = 0; i < 5; ++i) {
		const int y = 382 + (int) i * 54;
		const bool done = i < reached, now = i == reached && !bad;
		const uint32_t colour = done ? GBL_GOOD : now ? GBL_ACCENT : GBL_EDGE;
		gblRounded(70, y + 6, 26, 26, 13, colour);
		if (!done)
			gblRounded(74, y + 10, 18, 18, 9, GBL_BG);
		char label[64];
		if (i == 2 && players)
			snprintf(label, sizeof(label), "%s (%u players)", steps[i], players);
		else
			snprintf(label, sizeof(label), "%s", romMode ? romSteps[i] : steps[i]);
		gblText(112, y, GBL_LABEL, done ? GBL_INK : now ? GBL_ACCENT : GBL_MUTED, label);
		if (i < 4)
			gblFill(82, y + 34, 2, 20, done ? GBL_GOOD : GBL_EDGE);
	}

	// what's happening
	gblCard(PANEL_LEFT, 158, 416, 492, GBL_PANEL, GBL_EDGE);
	gblText(PANEL_LEFT + 26, 176, GBL_SMALL, GBL_MUTED, bad ? "Stopped" : "Now");
	char message[64];
	snprintf(message, sizeof(message), "%.*s", (int) sizeof(st->message), st->message);
	if (st->state == GBL_CELIO_READY)
		snprintf(message, sizeof(message), "Linked: start the link in the game");
	int y = gblTextWrap(PANEL_LEFT + 26, 206, 365, GBL_LABEL, bad ? GBL_BAD : GBL_ACCENT,
	                    message[0] ? message : "Starting...", 32);
	y += 14;
	gblFill(PANEL_LEFT + 26, y, 365, 1, GBL_EDGE);
	y += 16;
	gblText(PANEL_LEFT + 26, y, GBL_SMALL, GBL_MUTED, romMode ? "Link" : "GB-Link");
	gblText(PANEL_LEFT + 146, y, GBL_SMALL, GBL_INK, linkStatusText(st->linkStatus));
	y += 46;
	y = gblTextWrap(PANEL_LEFT + 26, y, 365, GBL_SMALL, GBL_MUTED,
	            st->state == GBL_CELIO_READY ?
	                game->howTo :
	                romMode ? (cartMode ? "The game starts by itself here in mGBA once everyone's in, with the "
	                                      "cartridge's save. Keep the GBA on, linked to the GB-Link." :
	                                      "The game starts by itself here in mGBA once everyone's in.") :
	                "The GBA runs the game itself: switch it on normally, with the link cable in the GB-Link.",
	            26);
	if (!bad)
		gblTextWrap(PANEL_LEFT + 26, y + 12, 365, GBL_SMALL, GBL_MUTED, "Leave this screen open while you link; B ends "
		            "the session.", 26);
}

/* the ROM way: the Switch runs the session itself and the game in mGBA. With cartMode, the game is
 * the GBA cartridge's: its save comes from the cartridge over the GB-Link and goes back to it. */
static void runRomSession(struct mGUIRunner* runner, int op, unsigned players, const char* id) {
	struct GUIParams* gui = &runner->params;
	char rom[768];
	gblSetRomListMode(cartMode ? GBL_PLAY_GBA : GBL_PLAY_NONE);
	const bool chosen = gblSelectRom(runner, rom, sizeof(rom), NULL);
	gblSetRomListMode(GBL_PLAY_NONE);
	if (!chosen)
		return;
	// the GBA gets its helper now, so the game can start as soon as everyone's in
	if (cartMode && !gblCelioCartReady(gui))
		return;
	gameStarted = false;
	gblCelioNetStart(op, players, id, game->mode, game->variant);
	PadState pad;
	padInitializeDefault(&pad);
	padUpdate(&pad);
	while (appletMainLoop()) {
		GBLCelioStatus st;
		gblCelioNetStatus(&st);
		padUpdate(&pad);
		const u64 down = padGetButtonsDown(&pad);
		const bool over = st.state == GBL_CELIO_FAILED || st.state == GBL_CELIO_ENDED;
		if ((down & HidNpadButton_B) && (over || gblConfirm(gui, "Leave the session?")))
			break;
		// everyone's in: the game starts by itself the first time, with A after that
		const bool start = !over && st.id[0] &&
		                   (gameStarted ? (down & HidNpadButton_A) != 0 : st.state == GBL_CELIO_READY);
		if (start) {
			if (gameStarted)
				gblCelioNetRelink();
			gameStarted = true;
			if (cartMode)
				gblPlayCelioCart(runner, rom);
			else
				gblPlayCelioRom(runner, rom);
			padUpdate(&pad);
			gblCelioNetStatus(&st);
			if (st.state != GBL_CELIO_FAILED && st.state != GBL_CELIO_ENDED &&
			    !gblConfirm(gui, "The game is closed. Stay in the session (to start the game again)?"))
				break;
			padUpdate(&pad);
			continue;
		}
		drawSession(&st, op == GBL_CELIO_CREATE, st.players ? st.players : players);
		gblPresent(gui);
		svcSleepThread(16000000);
	}
	gblCelioNetStop();
}

static struct mGUIRunner* celioRunner;

static void sessionMenu(struct GUIParams* gui) {
	static const struct GBLMenuItem items[] = {
		{"Create a session", "You get a number to give the other players"},
		{"Join a session", "Enter the number another player has"},
	};
	struct GBLMenu menu = {
		.title = "Online link",
		.subtitle = game->name,
		.items = items,
		.count = 2,
		.panelTitle = "Before you start",
		.panelValue = cartMode ? "GBA with the cartridge, and its ROM" : "The game's ROM on the microSD card",
		.panelNote = cartMode ? "You choose the cartridge game's .gba ROM next; switch the GBA on holding START + "
		                        "SELECT. The game runs here in mGBA with the cartridge's save, and saves go back to "
		                        "the cartridge. The Switch links to Celio itself, so it needs the internet." :
		                        "You choose the ROM next. The Switch links to Celio itself (no GB-Link or GBA), so it "
		                        "needs the internet. The other players can use a GBA, celi0.link or this app.",
		.hint = "The game starts by itself once everyone's in the session.",
	};
	while (appletMainLoop()) {
		const int choice = gblRunMenu(gui, &menu);
		if (choice < 0)
			return;
		if (choice == 0) {
			static const struct GBLMenuItem counts[] = {
				{"2 players", "Two GBAs"},
				{"3 players", "Three GBAs"},
				{"4 players", "Four GBAs"},
			};
			struct GBLMenu sizes = {.title = "Create a session", .subtitle = "How many GBAs will link?", .items = counts,
			                        .count = game->maxPlayers - 1};
			const int pick = gblRunMenu(gui, &sizes);
			if (pick >= 0)
				runRomSession(celioRunner, GBL_CELIO_CREATE, 2 + pick, NULL);
		} else {
			char id[16];
			if (enterNumber(gui, id, sizeof(id)))
				runRomSession(celioRunner, GBL_CELIO_JOIN, 0, id);
		}
		GUIInvalidateKeys(gui);
	}
}

static void deviceMenu(struct GUIParams* gui) {
	static const struct GBLMenuItem items[] = {
		{"GBA cartridge", "The cartridge's game in mGBA, with its save from the GBA (GB-Link)"},
		{"ROM here in mGBA", "The game's ROM played on the Switch: no GB-Link or GBA needed"},
	};
	struct GBLMenu menu = {.title = "Online link", .subtitle = game->name, .items = items, .count = 2,
	                       .panelTitle = "How will you play?", .panelValue = "Either way works",
	                       .panelNote = "Players on real GBAs and players on ROMs can be in the same session."};
	while (appletMainLoop()) {
		const int choice = gblRunMenu(gui, &menu);
		if (choice < 0)
			return;
		// the cartridge's game runs in mGBA too, so the GB-Link only carries its save
		cartMode = choice == 0;
		romMode = true;
		sessionMenu(gui);
		cartMode = false;
		GUIInvalidateKeys(gui);
	}
}

void gblCelioMenu(struct mGUIRunner* runner) {
	struct GUIParams* gui = &runner->params;
	celioRunner = runner;
	enum { COUNT = sizeof(games) / sizeof(*games) };
	const unsigned gbCount = gblGbOnlineGames();
	struct GBLMenuItem items[COUNT + 16];
	char descriptions[COUNT + 16][96];
	for (unsigned i = 0; i < COUNT; ++i) {
		snprintf(descriptions[i], sizeof(descriptions[i]), "GBA - %s", games[i].description);
		items[i] = (struct GBLMenuItem) {games[i].name, descriptions[i]};
	}
	for (unsigned i = 0; i < gbCount && i < 16; ++i) {
		snprintf(descriptions[COUNT + i], sizeof(descriptions[0]), "Game Boy - %s", gblGbOnlineDescription(i));
		items[COUNT + i] = (struct GBLMenuItem) {gblGbOnlineName(i), descriptions[COUNT + i]};
	}
	struct GBLMenu menu = {
		.title = "Online link",
		.subtitle = "Link GBA, Game Boy and Game Boy Color games with players anywhere",
		.items = items,
		.count = COUNT + (gbCount < 16 ? gbCount : 16),
		.panelTitle = "Choose the game",
		.panelValue = "Which game will you link?",
		.panelNote = "GBA games link through Celio (celi0.link). Game Boy and Game Boy Color games link through "
		             "gblink.io's game servers. Everyone in a session plays the same game.",
	};
	while (appletMainLoop()) {
		const int choice = gblRunMenu(gui, &menu);
		if (choice < 0)
			return;
		if ((unsigned) choice < COUNT) {
			game = &games[choice];
			deviceMenu(gui);
		} else {
			gblGbOnlineMenu(runner, (unsigned) choice - COUNT);
		}
		GUIInvalidateKeys(gui);
	}
}
