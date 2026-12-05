/* SPDX-License-Identifier: GPL-3.0-only
 * Cartridge tools: back up a game and its save, and write a save to a cartridge.
 * From GB-Link Companion's carttools.go (PC), built on GB-Link Cart Doctor's code.
 */
#include "gblink-app.h"
#include "gblink-gb.h"
#include "gblink-store.h"
#include "gblink-ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BACKUPS GBL_ROOT "/backups"

static void stamp(char* out, size_t size) {
	const time_t now = time(NULL);
	struct tm* t = localtime(&now);
	if (t)
		strftime(out, size, "%Y-%m-%d %H-%M-%S", t);
	else
		snprintf(out, size, "%llx", (unsigned long long) armGetSystemTick());
}

/* a name for files: the game's title and code, with anything odd taken out */
static void cleanName(char* out, size_t size, const char* title, const char* code) {
	char t[32] = {0};
	size_t n = 0;
	for (const char* p = title; *p && n < sizeof(t) - 1; ++p)
		t[n++] = (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-' ? *p : ' ';
	while (n && t[n - 1] == ' ')
		t[--n] = '\0';
	snprintf(out, size, "%s%s%s%s", n ? t : "Game", code && *code ? " (" : "", code ? code : "",
	         code && *code ? ")" : "");
}

static void gbaName(const struct GBLCart* cart, char* out, size_t size) {
	char title[13] = {0}, code[5] = {0};
	memcpy(title, cart->header + 0xA0, 12);
	memcpy(code, cart->header + 0xAC, 4);
	for (int i = 0; i < 12; ++i)
		if (title[i] < 32 || title[i] > 126)
			title[i] = ' ';
	for (int i = 0; i < 4; ++i)
		if (code[i] < 32 || code[i] > 126)
			code[i] = '_';
	cleanName(out, size, title, code);
}

struct RomSink {
	FILE* file;
};

static bool sink(void* context, const void* data, size_t size) {
	struct RomSink* s = context;
	return fwrite(data, 1, size, s->file) == size;
}

static void gbaBackup(struct GUIParams* gui, bool rom, bool save) {
	struct GBLLink link = {0};
	if (!gblNeedHelper(&link, gui))
		return;
	struct GBLCart cart;
	if (!gblCart(&link.wire, &cart)) {
		gblNotify(gui, gblLinkError(&link));
		gblLinkClose(&link);
		return;
	}
	char name[64], when[32], folder[GBL_PATH], path[GBL_PATH + 64];
	gbaName(&cart, name, sizeof(name));
	stamp(when, sizeof(when));
	snprintf(folder, sizeof(folder), BACKUPS "/GBA/%s", name);
	gblMakeDirs(folder);
	char report[640] = "";
	bool ok = true;
	if (save) {
		const size_t size = gblSaveSize(cart.type);
		if (!size) {
			snprintf(report + strlen(report), sizeof(report) - strlen(report), "This cartridge has no save chip.\n");
		} else {
			uint8_t* data = malloc(size);
			gblShow(&link.wire, GBL_MSG_BACKUP_SAVE, 0);
			ok = data && gblReadSave(&link.wire, cart.type, data);
			snprintf(path, sizeof(path), "%s/%s %s.sav", folder, name, when);
			ok = ok && gblWriteFile(path, data, size);
			free(data);
			snprintf(report + strlen(report), sizeof(report) - strlen(report),
			         ok ? "Save backed up:\n%s\n\n" : "The save couldn't be backed up: %s\n\n",
			         ok ? path + 5 : gblLinkError(&link));
		}
	}
	if (ok && rom) {
		snprintf(path, sizeof(path), "%s/%s.gba", folder, name);
		char temp[GBL_PATH + 80];
		snprintf(temp, sizeof(temp), "%s.part", path);
		struct RomSink s = {fopen(temp, "wb")};
		ok = s.file && gblReadRom(&link.wire, &cart, sink, &s);
		if (s.file)
			ok = gblFlush(s.file) && fclose(s.file) == 0 && ok;
		if (ok) {
			remove(path);
			ok = rename(temp, path) == 0;
		} else {
			remove(temp);
		}
		if (ok)
			snprintf(report + strlen(report), sizeof(report) - strlen(report), "Game backed up (%u KB):\n%s\n",
			         (unsigned) (cart.romSize / 1024), path + 5);
		else
			snprintf(report + strlen(report), sizeof(report) - strlen(report),
			         "The game couldn't be backed up: %s\n", gblLinkError(&link));
	}
	gblShow(&link.wire, ok ? GBL_MSG_BACKUP_DONE : GBL_MSG_BACKUP_STOPPED, 0);
	gblLinkClose(&link);
	gblNotify(gui, report);
}

static void gbaRestore(struct GUIParams* gui) {
	static const char* const ext[] = {".sav", ".srm", NULL};
	char path[GBL_PATH];
	if (!gblPickFile(gui, "Save to write to the GBA cartridge", BACKUPS "/GBA", ext, path, sizeof(path)))
		return;
	size_t size = 0;
	uint8_t* data = gblReadFile(path, &size);
	if (!data) {
		gblNotify(gui, "Couldn't read that file.");
		return;
	}
	struct GBLLink link = {0};
	if (!gblNeedHelper(&link, gui)) {
		free(data);
		return;
	}
	struct GBLCart cart;
	if (!gblCart(&link.wire, &cart)) {
		gblNotify(gui, gblLinkError(&link));
		goto done;
	}
	const size_t want = gblSaveSize(cart.type);
	if (!want) {
		gblNotify(gui, "This cartridge has no save chip.");
		goto done;
	}
	if (size < want) {
		gblNotify(gui, "That save is smaller than the cartridge's save chip. Pick a save of this game.");
		goto done;
	}
	char name[64], question[256];
	gbaName(&cart, name, sizeof(name));
	snprintf(question, sizeof(question), "Replace the save on %s with this file? The cartridge's save is backed up first.", name);
	if (!gblConfirm(gui, question))
		goto done;
	uint8_t* old = malloc(want);
	bool ok = old && gblReadSave(&link.wire, cart.type, old);
	if (ok) {
		char when[32], folder[GBL_PATH], backup[GBL_PATH + 64];
		stamp(when, sizeof(when));
		snprintf(folder, sizeof(folder), BACKUPS "/GBA/%s", name);
		gblMakeDirs(folder);
		snprintf(backup, sizeof(backup), "%s/%s %s (before restore).sav", folder, name, when);
		ok = gblWriteFile(backup, old, want);
		if (!ok)
			link.wire.error = "Couldn't back up the cartridge's save, so nothing was written.";
	}
	ok = ok && gblWriteSave(&link.wire, cart.type, data) && gblReadSave(&link.wire, cart.type, old);
	if (ok && memcmp(old, data, want)) {
		ok = false;
		link.wire.error = "The cartridge's save didn't match after writing. Check the cartridge's contacts.";
	}
	free(old);
	gblNotify(gui, ok ? "The save is on the cartridge and checked." : gblLinkError(&link));
done:
	free(data);
	gblLinkClose(&link);
}

void gblToolsMenu(struct GUIParams* gui) {
	static const struct GBLMenuItem items[] = {
		{"Back up a GBA game and save", "The ROM and the save, to /switch/GB-Link/backups"},
		{"Back up a GBA save", "Only the save"},
		{"Write a save to a GBA cartridge", "Restore a .sav (the cartridge's is backed up first)"},
		{"Back up a Game Boy game and save", "GB / GBC cartridge: the GBA switches to GBC mode"},
		{"Back up a Game Boy save", "Only the save of a GB / GBC cartridge"},
		{"Write a save to a Game Boy cartridge", "Restore a .sav to a GB / GBC cartridge"},
	};
	struct GBLMenu menu = {.title = "Cartridge tools", .subtitle = GBL_APP_NAME, .items = items,
	                       .count = sizeof(items) / sizeof(*items),
	                       .hint = "Switch the GBA on holding START + SELECT with the cartridge in it. Backups go to "
	                               "/switch/GB-Link/backups on the microSD card."};
	while (appletMainLoop()) {
		const int choice = gblRunMenu(gui, &menu);
		if (choice < 0)
			break;
		switch (choice) {
		case 0:
			gbaBackup(gui, true, true);
			break;
		case 1:
			gbaBackup(gui, false, true);
			break;
		case 2:
			gbaRestore(gui);
			break;
		case 3:
			gblGBBackup(gui, true, true);
			break;
		case 4:
			gblGBBackup(gui, false, true);
			break;
		case 5:
			gblGBRestore(gui);
			break;
		}
	}
}
