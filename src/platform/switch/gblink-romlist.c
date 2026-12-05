/* SPDX-License-Identifier: GPL-3.0-only
 * Choosing a ROM, in the same style as the rest of GB-Link Companion: a list on the left with a
 * cartridge for each game, and the game's details on the right (read from its header).
 */
#include "gblink-app.h"
#include "gblink-ui.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

enum { MAX_ENTRIES = 2048, ROWS = 8, ROW_H = 58, LIST_X = 62, LIST_Y = 158, LIST_W = 716, PANEL_X = 802, PANEL_W = 416 };
enum Kind { K_UP, K_FOLDER, K_GBA, K_GBC, K_GB, K_ARCHIVE };

struct Entry {
	char name[256];
	enum Kind kind;
	long long size;
};

static struct {
	struct Entry* entries;
	unsigned count;
	char dir[512];
	/* the selected entry's details */
	int infoFor;
	char title[20], code[8], system[40], extra[64], save[48];
	int folderItems;
} rl = {.infoFor = -1};

static enum GBLPlayMode mode;

static const char* extOf(const char* name) {
	const char* dot = strrchr(name, '.');
	return dot ? dot + 1 : "";
}

static bool wantedKind(const char* name, enum Kind* kind) {
	const char* e = extOf(name);
	if (!strcasecmp(e, "gba") || !strcasecmp(e, "agb") || !strcasecmp(e, "mb"))
		*kind = K_GBA;
	else if (!strcasecmp(e, "gbc") || !strcasecmp(e, "cgb"))
		*kind = K_GBC;
	else if (!strcasecmp(e, "gb") || !strcasecmp(e, "sgb") || !strcasecmp(e, "dmg"))
		*kind = K_GB;
	else if (!strcasecmp(e, "zip") || !strcasecmp(e, "7z"))
		*kind = K_ARCHIVE;
	else
		return false;
	// the cartridge modes need the uncompressed ROM of that kind of game
	if (mode == GBL_PLAY_GBA)
		return *kind == K_GBA;
	if (mode == GBL_PLAY_GB || mode == GBL_PLAY_GBONLINE)
		return *kind == K_GB || *kind == K_GBC;
	return true;
}

static int compare(const void* a, const void* b) {
	const struct Entry* x = a;
	const struct Entry* y = b;
	const bool fx = x->kind == K_FOLDER, fy = y->kind == K_FOLDER;
	if (fx != fy)
		return fx ? -1 : 1;
	return strcasecmp(x->name, y->name);
}

static bool atRoot(void) { return !strcmp(rl.dir, "sdmc:/") || !strcmp(rl.dir, "/"); }

static void join(char* out, size_t size, const char* dir, const char* name) {
	const size_t n = strlen(dir);
	snprintf(out, size, "%s%s%s", dir, n && dir[n - 1] == '/' ? "" : "/", name);
}

static void load(void) {
	rl.count = 0;
	rl.infoFor = -1;
	if (!atRoot()) {
		rl.entries[rl.count] = (struct Entry) {.name = "..", .kind = K_UP};
		++rl.count;
	}
	const unsigned first = rl.count;
	DIR* d = opendir(rl.dir);
	if (!d)
		return;
	struct dirent* e;
	while ((e = readdir(d)) && rl.count < MAX_ENTRIES) {
		if (e->d_name[0] == '.')
			continue;
		struct Entry* entry = &rl.entries[rl.count];
		if (e->d_type == DT_DIR) {
			if (!strcmp(e->d_name, "Nintendo") || !strcmp(e->d_name, "kaihen"))
				continue; // system folders: never ROMs
			entry->kind = K_FOLDER;
		} else if (!wantedKind(e->d_name, &entry->kind)) {
			continue;
		}
		snprintf(entry->name, sizeof(entry->name), "%s", e->d_name);
		entry->size = -1;
		++rl.count;
	}
	closedir(d);
	qsort(rl.entries + first, rl.count - first, sizeof(*rl.entries), compare);
}

/* "Pokemon - Emerald Version (USA, Europe).gba" -> name "Pokemon - Emerald Version", tags "USA, Europe" */
static void splitName(const char* file, bool strip, char* name, size_t nameSize, char* tags, size_t tagsSize) {
	snprintf(name, nameSize, "%s", file);
	tags[0] = '\0';
	if (!strip)
		return;
	char* dot = strrchr(name, '.');
	if (dot && dot != name)
		*dot = '\0';
	char* paren = strstr(name, " (");
	if (!paren)
		paren = strstr(name, " [");
	if (paren && paren != name) {
		snprintf(tags, tagsSize, "%s", paren + 1);
		*paren = '\0';
		// "(USA, Europe) (Rev 1)" -> "USA, Europe  ·  Rev 1"
		char clean[128];
		size_t o = 0;
		for (const char* p = tags; *p && o + 4 < sizeof(clean); ++p) {
			if (*p == '(' || *p == '[')
				continue;
			if (*p == ')' || *p == ']') {
				while (p[1] == ' ')
					++p;
				if (p[1] && o + 4 < sizeof(clean)) {
					memcpy(clean + o, "  /  ", 5);
					o += 5;
				}
				continue;
			}
			clean[o++] = *p;
		}
		clean[o] = '\0';
		snprintf(tags, tagsSize, "%s", clean);
	}
}

static void sizeText(long long bytes, char* out, size_t size) {
	if (bytes < 0)
		snprintf(out, size, "-");
	else if (bytes >= 1024 * 1024)
		snprintf(out, size, "%lld MB", (bytes + 512 * 1024) / (1024 * 1024));
	else
		snprintf(out, size, "%lld KB", (bytes + 512) / 1024);
}

static void printable(const uint8_t* in, size_t n, char* out, size_t size) {
	size_t o = 0;
	for (size_t i = 0; i < n && o + 1 < size && in[i]; ++i)
		out[o++] = isprint(in[i]) ? (char) in[i] : ' ';
	while (o && out[o - 1] == ' ')
		--o;
	out[o] = '\0';
}

/* reads what the selected entry's header says */
static void loadInfo(unsigned index) {
	if (rl.infoFor == (int) index)
		return;
	rl.infoFor = index;
	rl.title[0] = rl.code[0] = rl.system[0] = rl.extra[0] = rl.save[0] = '\0';
	rl.folderItems = -1;
	struct Entry* e = &rl.entries[index];
	char path[768];
	join(path, sizeof(path), rl.dir, e->name);
	if (e->kind == K_FOLDER) {
		DIR* d = opendir(path);
		if (d) {
			int n = 0;
			struct dirent* de;
			enum Kind k;
			while ((de = readdir(d)) && n < 9999)
				if (de->d_name[0] != '.' && (de->d_type == DT_DIR || wantedKind(de->d_name, &k)))
					++n;
			closedir(d);
			rl.folderItems = n;
		}
		return;
	}
	if (e->kind == K_UP)
		return;
	struct stat st;
	if (!stat(path, &st))
		e->size = st.st_size;
	if (e->kind == K_ARCHIVE) {
		snprintf(rl.system, sizeof(rl.system), "Compressed (%s)", extOf(e->name));
		return;
	}
	uint8_t h[0x150] = {0};
	FILE* f = fopen(path, "rb");
	if (f) {
		fread(h, 1, sizeof(h), f);
		fclose(f);
	}
	if (e->kind == K_GBA) {
		printable(h + 0xA0, 12, rl.title, sizeof(rl.title));
		printable(h + 0xAC, 4, rl.code, sizeof(rl.code));
		snprintf(rl.system, sizeof(rl.system), "Game Boy Advance");
		if (h[0xBC])
			snprintf(rl.extra, sizeof(rl.extra), "Revision %u", h[0xBC]);
	} else {
		const uint8_t cgb = h[0x143];
		printable(h + 0x134, cgb & 0x80 ? 11 : 16, rl.title, sizeof(rl.title));
		if (cgb & 0x80)
			printable(h + 0x13F, 4, rl.code, sizeof(rl.code));
		snprintf(rl.system, sizeof(rl.system), "%s%s", cgb == 0xC0 ? "Game Boy Color only" :
		         cgb & 0x80 ? "Game Boy Color" : "Game Boy", h[0x146] == 3 ? " + Super Game Boy" : "");
		static const char* const ram[] = {"no save", "2 KB save", "8 KB save", "32 KB save", "128 KB save", "64 KB save"};
		const uint8_t type = h[0x147];
		const bool battery = type == 0x03 || type == 0x06 || type == 0x09 || type == 0x0D || type == 0x0F ||
		                     type == 0x10 || type == 0x13 || type == 0x1B || type == 0x1E || type == 0xFF;
		snprintf(rl.extra, sizeof(rl.extra), "%s%s", h[0x149] < 6 ? ram[h[0x149]] : "save",
		         battery ? " (battery)" : type == 0x06 ? " (MBC2)" : "");
		if (!battery && type != 0x06)
			snprintf(rl.extra, sizeof(rl.extra), "No battery save");
	}
	// mGBA's own save, next to the ROM
	char save[768];
	snprintf(save, sizeof(save), "%s", path);
	char* dot = strrchr(save, '.');
	if (dot && (size_t) (dot - save) + 5 < sizeof(save)) {
		strcpy(dot, ".sav");
		snprintf(rl.save, sizeof(rl.save), "%s", !stat(save, &st) ? "Saved game next to the ROM" : "No save file yet");
	}
}

/* ------------------------------------------------------------------------ drawing */
static uint32_t kindColour(enum Kind k) {
	switch (k) {
	case K_GBA: return GBL_PURPLE;
	case K_GBC: return GBL_ACCENT;
	case K_GB: return GBL_GOOD;
	case K_ARCHIVE: return GBL_WARN;
	default: return GBL_BLUE;
	}
}

static const char* kindLabel(enum Kind k) {
	switch (k) {
	case K_GBA: return "GBA";
	case K_GBC: return "GBC";
	case K_GB: return "GB";
	case K_ARCHIVE: return "ZIP";
	case K_FOLDER: return "";
	default: return "";
	}
}

/* a little cartridge (or folder) at x, y in a box of s x s */
static void icon(int x, int y, int s, enum Kind k) {
	const uint32_t c = kindColour(k);
	if (k == K_FOLDER || k == K_UP) {
		const int w = s, h = s * 3 / 4, top = y + (s - h) / 2;
		gblRounded(x, top - s / 8, w * 2 / 5, s / 4, s / 16 + 1, c);
		gblRounded(x, top, w, h, s / 10 + 1, c);
		gblRounded(x + 2, top + s / 7, w - 4, h - s / 7 - 2, s / 12 + 1, GBL_BG);
		if (k == K_UP) {
			const int cx = x + w / 2, cy = top + h / 2 + s / 14;
			for (int i = 0; i < s / 4; ++i)
				gblFill(cx - i, cy - s / 8 + i, 2 * i + 1, 2, c);
		}
		return;
	}
	if (k == K_GBA) { // wide, with the label on the right
		const int w = s, h = s * 2 / 3, top = y + (s - h) / 2;
		gblRounded(x, top, w, h, s / 9 + 1, c);
		gblRounded(x + w / 4, top + h / 5, w * 5 / 8, h * 3 / 5, s / 14 + 1, GBL_BG);
		gblRounded(x + w / 4 + 3, top + h / 5 + 3, w * 5 / 8 - 6, h * 3 / 5 - 6, s / 16 + 1, c & 0x7F7F7F);
		return;
	}
	if (k == K_ARCHIVE) {
		gblRounded(x + s / 6, y, s * 2 / 3, s, s / 10 + 1, c);
		for (int i = 0; i < 4; ++i)
			gblFill(x + s / 2 - 2, y + 3 + i * s / 5, 4, s / 10, GBL_BG);
		return;
	}
	// Game Boy: tall, with the notched corner and a label
	const int w = s * 4 / 5, h = s, left = x + (s - w) / 2;
	gblRounded(left, y, w, h, s / 10 + 1, c);
	gblFill(left + w - s / 7, y, s / 7, s / 7, GBL_PANEL);
	gblRounded(left + w / 6, y + h / 5, w * 2 / 3, h / 2, s / 16 + 1, GBL_BG);
	gblRounded(left + w / 6 + 3, y + h / 5 + 3, w * 2 / 3 - 6, h / 2 - 6, s / 18 + 1, c & 0x7F7F7F);
}

static void ellipsize(char* text, enum GBLFont font, int width) {
	if (gblTextWidth(font, text) <= width)
		return;
	size_t n = strlen(text);
	while (n > 1) {
		text[--n] = '\0';
		char tmp[300];
		snprintf(tmp, sizeof(tmp), "%s...", text);
		if (gblTextWidth(font, tmp) <= width) {
			snprintf(text, 300, "%s", tmp);
			return;
		}
	}
}

static void infoRow(int* y, const char* label, const char* value) {
	if (!value || !value[0])
		return;
	gblText(PANEL_X + 26, *y, GBL_SMALL, GBL_MUTED, label);
	char v[300];
	snprintf(v, sizeof(v), "%s", value);
	ellipsize(v, GBL_SMALL, PANEL_W - 52 - 120);
	gblText(PANEL_X + 146, *y, GBL_SMALL, GBL_INK, v);
	*y += 34;
}

static void paint(const char* titleText, unsigned selected, unsigned first) {
	char shown[300];
	snprintf(shown, sizeof(shown), "%s", rl.dir);
	if (!strncmp(shown, "sdmc:", 5))
		memmove(shown, shown + 5, strlen(shown + 5) + 1);
	gblScreen(titleText, shown, "D-pad  Move     L/R  Page     A  Open     -  Close", atRoot() ? "B  Back" : "B  Up a folder");

	if (!rl.count) {
		gblCard(LIST_X, LIST_Y + 2, LIST_W, 160, GBL_PANEL, GBL_EDGE);
		gblText(LIST_X + 30, LIST_Y + 34, GBL_LABEL, GBL_INK, "No games in this folder");
		gblTextWrap(LIST_X + 30, LIST_Y + 80, LIST_W - 60, GBL_SMALL, GBL_MUTED,
		            mode == GBL_PLAY_GBA ? "Put the cartridge game's .gba ROM on the microSD card." :
		            mode == GBL_PLAY_GB ? "Put the cartridge game's .gb or .gbc ROM on the microSD card." :
		            mode == GBL_PLAY_GBONLINE ? "Put the game's .gb or .gbc ROM on the microSD card." :
		            "Put .gba, .gbc or .gb ROMs (or .zip files of them) on the microSD card.", 28);
		return;
	}
	// the list
	for (unsigned i = first; i < rl.count && i < first + ROWS; ++i) {
		const struct Entry* e = &rl.entries[i];
		const int y = LIST_Y + (int) (i - first) * (ROW_H + 4);
		const bool on = i == selected;
		if (on) {
			gblRounded(LIST_X, y, LIST_W, ROW_H, 12, GBL_ACCENT_BG);
			gblRounded(LIST_X, y + 12, 5, ROW_H - 24, 2, GBL_ACCENT);
		} else {
			gblRounded(LIST_X, y, LIST_W, ROW_H, 12, GBL_PANEL);
		}
		icon(LIST_X + 22, y + 13, 32, e->kind);
		char name[300], tags[160];
		splitName(e->name, e->kind != K_FOLDER && e->kind != K_UP, name, sizeof(name), tags, sizeof(tags));
		if (e->kind == K_UP)
			snprintf(name, sizeof(name), "Up a folder");
		const char* badge = kindLabel(e->kind);
		const int badgeW = badge[0] ? gblTextWidth(GBL_SMALL, badge) + 20 : 0;
		const int nameX = LIST_X + 72, nameW = LIST_W - 72 - 24 - (badgeW ? badgeW + 16 : 0);
		ellipsize(name, GBL_LABEL, nameW);
		gblText(nameX, y + (tags[0] ? 1 : 10), GBL_LABEL, on ? GBL_ACCENT : GBL_INK, name);
		if (tags[0]) {
			ellipsize(tags, GBL_SMALL, nameW);
			gblText(nameX, y + 31, GBL_SMALL, GBL_MUTED, tags);
		}
		if (badgeW) {
			const int bx = LIST_X + LIST_W - 24 - badgeW;
			gblRounded(bx, y + 14, badgeW, 30, 15, GBL_BG);
			gblText(bx + 10, y + 15, GBL_SMALL, kindColour(e->kind), badge);
		}
	}
	// scroll bar
	if (rl.count > ROWS) {
		const int trackH = ROWS * (ROW_H + 4) - 4;
		const int barH = trackH * ROWS / rl.count < 30 ? 30 : trackH * ROWS / rl.count;
		const int barY = LIST_Y + (int) ((long long) (trackH - barH) * first / (rl.count - ROWS));
		gblRounded(LIST_X + LIST_W + 8, LIST_Y, 4, trackH, 2, GBL_PANEL);
		gblRounded(LIST_X + LIST_W + 8, barY, 4, barH, 2, GBL_MUTED);
	}

	// the details card
	const struct Entry* e = &rl.entries[selected];
	loadInfo(selected);
	gblCard(PANEL_X, LIST_Y, PANEL_W, 492, GBL_PANEL, GBL_EDGE);
	gblRounded(PANEL_X + 1, LIST_Y + 1, PANEL_W - 2, 150, 15, GBL_BG);
	icon(PANEL_X + PANEL_W / 2 - 48, LIST_Y + 27, 96, e->kind);
	char name[300], tags[160];
	splitName(e->name, e->kind != K_FOLDER && e->kind != K_UP, name, sizeof(name), tags, sizeof(tags));
	if (e->kind == K_UP)
		snprintf(name, sizeof(name), "Up a folder");
	int y = gblTextWrap(PANEL_X + 26, LIST_Y + 168, PANEL_W - 52, GBL_LABEL, GBL_INK, name, 32);
	if (tags[0])
		y = gblTextWrap(PANEL_X + 26, y + 2, PANEL_W - 52, GBL_SMALL, GBL_MUTED, tags, 26);
	y += 12;
	gblFill(PANEL_X + 26, y, PANEL_W - 52, 1, GBL_EDGE);
	y += 16;
	if (e->kind == K_FOLDER) {
		char n[32];
		if (rl.folderItems >= 0)
			snprintf(n, sizeof(n), "%d item%s", rl.folderItems, rl.folderItems == 1 ? "" : "s");
		infoRow(&y, "Folder", rl.folderItems >= 0 ? n : "-");
	} else if (e->kind == K_UP) {
		infoRow(&y, "Goes to", "the folder above");
	} else {
		char size[24];
		sizeText(e->size, size, sizeof(size));
		infoRow(&y, "System", rl.system);
		infoRow(&y, "Title", rl.title);
		infoRow(&y, "Code", rl.code);
		infoRow(&y, "Size", size);
		infoRow(&y, e->kind == K_GBA ? "Version" : "Save", rl.extra);
		if (mode == GBL_PLAY_NONE)
			infoRow(&y, "Save file", rl.save);
	}
	if ((mode == GBL_PLAY_GBA || mode == GBL_PLAY_GB) && e->kind != K_FOLDER && e->kind != K_UP)
		gblTextWrap(PANEL_X + 26, LIST_Y + 492 - 70, PANEL_W - 52, GBL_SMALL, GBL_ACCENT,
		            "The save comes from the cartridge in the GBA.", 26);
}

/* ------------------------------------------------------------------------ choosing */
void gblSetRomListMode(enum GBLPlayMode m) { mode = m; }

static char once[768];
static int onceState; /* 1: return once, 2: then close */

void gblSelectRomOnce(const char* path) {
	snprintf(once, sizeof(once), "%s", path);
	onceState = 1;
}

bool gblSelectRom(struct mGUIRunner* runner, char* out, size_t size, const char* lastGame) {
	struct GUIParams* gui = &runner->params;
	if (onceState == 1) {
		snprintf(out, size, "%s", once);
		onceState = 2;
		return true;
	}
	if (onceState == 2) {
		onceState = 0;
		return false;
	}
	if (!rl.entries)
		rl.entries = malloc(sizeof(*rl.entries) * MAX_ENTRIES);
	if (!rl.entries)
		return false;
	// start where the last game was, on that game
	char select[256] = "";
	snprintf(rl.dir, sizeof(rl.dir), "sdmc:/");
	if (lastGame && *lastGame) {
		snprintf(rl.dir, sizeof(rl.dir), "%s", lastGame);
		char* slash = strrchr(rl.dir, '/');
		if (slash) {
			snprintf(select, sizeof(select), "%s", slash + 1);
			if (slash > rl.dir && slash[-1] != ':')
				*slash = '\0';
			else
				slash[1] = '\0';
		}
		struct stat st;
		if (stat(rl.dir, &st) || !S_ISDIR(st.st_mode))
			snprintf(rl.dir, sizeof(rl.dir), "sdmc:/");
	}
	const char* titleText = mode == GBL_PLAY_GBA ? "Choose the cartridge's game" :
	                        mode == GBL_PLAY_GB ? "Choose the Game Boy cartridge's game" :
	                        mode == GBL_PLAY_GBONLINE ? "Choose the game to play online" : "Browse ROMs";
	load();
	unsigned selected = 0, first = 0;
	for (unsigned i = 0; select[0] && i < rl.count; ++i)
		if (!strcmp(rl.entries[i].name, select))
			selected = i;

	PadState pad;
	padInitializeDefault(&pad);
	padUpdate(&pad);
	u64 repeatAt = 0, heldSince = 0;
	bool picked = false;
	while (appletMainLoop()) {
		padUpdate(&pad);
		u64 down = padGetButtonsDown(&pad);
		const u64 held = padGetButtons(&pad);
		const u64 now = armTicksToNs(armGetSystemTick()) / 1000000;
		const u64 dirs = HidNpadButton_AnyUp | HidNpadButton_AnyDown | HidNpadButton_L | HidNpadButton_R |
		                 HidNpadButton_AnyLeft | HidNpadButton_AnyRight;
		if (down & dirs) {
			heldSince = now;
			repeatAt = now + 350;
		} else if ((held & dirs) && heldSince && now > repeatAt) {
			down |= held & dirs;
			repeatAt = now + 70;
		}
		if (rl.count) {
			if (down & HidNpadButton_AnyUp)
				selected = selected ? selected - 1 : rl.count - 1;
			if (down & HidNpadButton_AnyDown)
				selected = selected + 1 < rl.count ? selected + 1 : 0;
			if (down & (HidNpadButton_L | HidNpadButton_AnyLeft))
				selected = selected > ROWS ? selected - ROWS : 0;
			if (down & (HidNpadButton_R | HidNpadButton_AnyRight))
				selected = selected + ROWS < rl.count ? selected + ROWS : rl.count - 1;
		}
		if (down & HidNpadButton_Minus)
			break;
		bool up = (down & HidNpadButton_B) != 0;
		if (up && atRoot())
			break;
		if ((down & HidNpadButton_A) && rl.count) {
			const struct Entry* e = &rl.entries[selected];
			if (e->kind == K_UP) {
				up = true;
			} else if (e->kind == K_FOLDER) {
				char next[sizeof(rl.dir)];
				join(next, sizeof(next), rl.dir, e->name);
				snprintf(rl.dir, sizeof(rl.dir), "%s", next);
				load();
				selected = first = 0;
				if (rl.count > 1 && rl.entries[0].kind == K_UP)
					selected = 1;
				continue;
			} else {
				join(out, size, rl.dir, e->name);
				snprintf(gui->currentPath, sizeof(gui->currentPath), "%s", rl.dir);
				picked = true;
				break;
			}
		}
		if (up) {
			char from[256] = "";
			char* slash = strrchr(rl.dir, '/');
			if (slash) {
				snprintf(from, sizeof(from), "%s", slash + 1);
				if (slash > rl.dir && slash[-1] != ':')
					*slash = '\0';
				else
					slash[1] = '\0';
			}
			load();
			selected = first = 0;
			for (unsigned i = 0; i < rl.count; ++i)
				if (!strcmp(rl.entries[i].name, from))
					selected = i;
		}
		if (selected < first)
			first = selected;
		if (selected >= first + ROWS)
			first = selected - ROWS + 1;
		paint(titleText, selected, first);
		gblPresent(gui);
	}
	GUIInvalidateKeys(gui);
	return picked;
}
