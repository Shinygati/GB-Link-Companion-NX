/* SPDX-License-Identifier: GPL-3.0-only
 * The Game Boy Pokemon Bank: Red, Blue, Yellow, Gold, Silver and Crystal, kept apart from the
 * GBA bank. From GB-Link Companion's gbbank.go and gbbankgui.go.
 *
 * On the microSD card: /switch/GB-Link/Pokemon Bank GB/Boxes/Box 01 - BANK 1/Slot 05 - NAME - ID.pk1
 * (PKHeX's .pk1/.pk2 files). Between generations it works like the Time Capsule: a Pokemon from
 * Gold, Silver or Crystal only goes to Red, Blue or Yellow if it's one of the first 151, isn't an
 * Egg and knows only generation 1 moves. As in the games, Japanese, Korean and international
 * Pokemon stay with games of their own kind.
 */
#include "gblink-app.h"
#include "gblink-g12.h"
#include "gblink-gb.h"
#include "gblink-store.h"
#include "gblink-ui.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define GBANK GBL_ROOT "/Pokemon Bank GB"
#define GBOXES GBANK "/Boxes"
#define GBOXES_NEW GBANK "/Boxes.new"
#define GPENDING GBANK "/Pending"
#define GJOURNAL GBANK "/bank-pending.bin"
#define GBACKUPS GBANK "/Backups"
enum { GBANK_MAX = 100, GBANK_START = 10, GSLOTS = G12_BOX_SLOTS };

struct GBankBox {
	char name[24];
	struct GBMon slots[GSLOTS];
};
struct GBank {
	int count;
	struct GBankBox boxes[GBANK_MAX];
};

static void rmTree(const char* path) {
	DIR* d = opendir(path);
	if (d) {
		struct dirent* e;
		while ((e = readdir(d))) {
			if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
				continue;
			char p[GBL_PATH + 128];
			snprintf(p, sizeof(p), "%s/%s", path, e->d_name);
			if (e->d_type == DT_DIR)
				rmTree(p);
			else
				remove(p);
		}
		closedir(d);
	}
	rmdir(path);
}

static bool exists(const char* path) {
	struct stat st;
	return stat(path, &st) == 0;
}

static void fileSafe(const char* in, char* out, size_t size) {
	size_t o = 0;
	for (; *in && o + 1 < size; ++in)
		out[o++] = (*in < 32 || strchr("<>:\"/\\|?*", *in)) ? '_' : *in;
	while (o && (out[o - 1] == ' ' || out[o - 1] == '.'))
		--o;
	out[o] = '\0';
	if (!o)
		snprintf(out, size, "Pokemon");
}

static void bankInit(struct GBank* b, int n) {
	memset(b, 0, sizeof(*b));
	for (int i = 0; i < n; ++i)
		snprintf(b->boxes[i].name, sizeof(b->boxes[i].name), "BANK %d", i + 1);
	b->count = n;
}

static bool bankPut(struct GBank* b, const struct GBMon* m) {
	for (;;) {
		for (int i = 0; i < b->count; ++i)
			for (int j = 0; j < GSLOTS; ++j)
				if (!gbmPresent(&b->boxes[i].slots[j])) {
					b->boxes[i].slots[j] = *m;
					return true;
				}
		if (b->count >= GBANK_MAX)
			return false;
		snprintf(b->boxes[b->count].name, sizeof(b->boxes[0].name), "BANK %d", b->count + 1);
		++b->count;
	}
}

static bool writeFolder(const char* root, const struct GBank* b) {
	rmTree(root);
	if (!gblMakeDirs(root))
		return false;
	for (int i = 0; i < b->count; ++i) {
		char name[32], dir[GBL_PATH + 64];
		fileSafe(b->boxes[i].name, name, sizeof(name));
		snprintf(dir, sizeof(dir), "%s/Box %02d - %s", root, i + 1, name);
		if (mkdir(dir, 0777) && errno != EEXIST)
			return false;
		for (int j = 0; j < GSLOTS; ++j) {
			const struct GBMon* m = &b->boxes[i].slots[j];
			if (!gbmPresent(m))
				continue;
			char nick[24], safe[24], id[17], path[GBL_PATH + 160];
			gbmNickname(m, nick, sizeof(nick));
			fileSafe(nick, safe, sizeof(safe));
			gbmIdentity(m, id);
			snprintf(path, sizeof(path), "%s/Slot %02d - %s - %.8s.pk%d", dir, j + 1, safe, id, m->gen);
			uint8_t file[G12_SINGLE_MAX];
			gbmFile(m, file);
			FILE* f = fopen(path, "wb");
			const bool ok = f && fwrite(file, 1, m->size, f) == (size_t) m->size && gblFlush(f);
			if (f)
				fclose(f);
			if (!ok)
				return false;
		}
	}
	char complete[GBL_PATH + 16];
	snprintf(complete, sizeof(complete), "%s/.complete", root);
	return gblWriteFile(complete, "ok\n", 3);
}

static int compareNames(const void* a, const void* b) { return strcmp(*(char* const*) a, *(char* const*) b); }

static bool readFolder(const char* root, struct GBank* b, int* skipped) {
	DIR* d = opendir(root);
	if (!d)
		return false;
	memset(b, 0, sizeof(*b));
	*skipped = 0;
	char* names[GBANK_MAX * 2];
	int n = 0;
	struct dirent* e;
	while ((e = readdir(d)) && n < GBANK_MAX * 2)
		if (e->d_type == DT_DIR && e->d_name[0] != '.')
			names[n++] = strdup(e->d_name);
	closedir(d);
	qsort(names, n, sizeof(*names), compareNames);
	for (int i = 0; i < n; ++i) {
		int num = 0;
		char boxName[64] = "";
		if (sscanf(names[i], "Box %d - %63[^\n]", &num, boxName) < 1)
			snprintf(boxName, sizeof(boxName), "%s", names[i]);
		if (b->count >= GBANK_MAX) {
			free(names[i]);
			continue;
		}
		struct GBankBox* box = &b->boxes[b->count++];
		snprintf(box->name, sizeof(box->name), "%s", boxName[0] ? boxName : "BANK");
		char dir[GBL_PATH + 80];
		snprintf(dir, sizeof(dir), "%s/%s", root, names[i]);
		free(names[i]);
		DIR* bd = opendir(dir);
		if (!bd)
			continue;
		struct dirent* f;
		while ((f = readdir(bd))) {
			const char* dot = strrchr(f->d_name, '.');
			if (f->d_type == DT_DIR || !dot || (strcasecmp(dot, ".pk1") && strcasecmp(dot, ".pk2")))
				continue;
			const int gen = dot[3] == '1' ? 1 : 2;
			char path[GBL_PATH + 200];
			snprintf(path, sizeof(path), "%s/%s", dir, f->d_name);
			size_t size = 0;
			uint8_t* data = gblReadFile(path, &size);
			struct GBMon m;
			const bool ok = data && gbmFromFile(data, size, gen, &m);
			free(data);
			if (!ok) {
				++*skipped;
				continue;
			}
			int slot = 0;
			if (sscanf(f->d_name, "Slot %d", &slot) == 1 && slot >= 1 && slot <= GSLOTS && !gbmPresent(&box->slots[slot - 1])) {
				box->slots[slot - 1] = m;
				continue;
			}
			bool placed = false;
			for (int j = 0; j < GSLOTS && !placed; ++j)
				if (!gbmPresent(&box->slots[j])) {
					box->slots[j] = m;
					placed = true;
				}
			if (!placed)
				++*skipped;
		}
		closedir(bd);
	}
	return true;
}

static void stamp(char* out, size_t size) {
	const time_t now = time(NULL);
	struct tm* t = localtime(&now);
	if (!t || !strftime(out, size, "%Y-%m-%d %H-%M-%S", t))
		snprintf(out, size, "%llx", (unsigned long long) armGetSystemTick());
}

static bool loadBank(struct GBank* b, int* skipped) {
	*skipped = 0;
	if (!exists(GBOXES) && exists(GBOXES_NEW "/.complete"))
		rename(GBOXES_NEW, GBOXES);
	if (!exists(GBOXES)) {
		bankInit(b, GBANK_START);
		return true;
	}
	if (!readFolder(GBOXES, b, skipped))
		return false;
	if (!b->count)
		bankInit(b, GBANK_START);
	return true;
}

static bool saveBank(const struct GBank* b) {
	gblMakeDirs(GBANK);
	if (!writeFolder(GBOXES_NEW, b))
		return false;
	if (exists(GBOXES)) {
		char when[32], dest[GBL_PATH];
		stamp(when, sizeof(when));
		gblMakeDirs(GBACKUPS);
		snprintf(dest, sizeof(dest), GBACKUPS "/%s", when);
		if (rename(GBOXES, dest))
			rmTree(GBOXES);
	}
	return rename(GBOXES_NEW, GBOXES) == 0;
}

/* ------------------------------------------------------------------------- the session */
enum Mode { MOVE, MULTI, RELEASE };
struct Ref {
	bool bank;
	int box, slot;
};

static struct {
	bool loaded, fromFile, flashMenu, locked;
	char filePath[GBL_PATH], owner[48], trainer[16], game[32];
	int tid;
	struct GBSave save;
	struct GBMon orig[G12_MAX_BOXES][G12_MAX_SLOTS], cart[G12_MAX_BOXES][G12_MAX_SLOTS];
	char cartNames[G12_MAX_BOXES][24];
	struct GBank bank, origBank;
	enum Mode mode;
	int cartBox, bankBox;
	struct Ref cursor, held;
	bool holding;
	bool marked[2][GBANK_MAX][G12_MAX_SLOTS];
	char note[256];
} s;

static int cartSlots(void) { return s.loaded ? s.save.l.slots : GSLOTS; }
static int cartBoxes(void) { return s.loaded ? s.save.l.boxes : 0; }

static struct GBMon* at(struct Ref r) {
	struct GBMon* m = r.bank ? &s.bank.boxes[r.box].slots[r.slot] : &s.cart[r.box][r.slot];
	return gbmPresent(m) ? m : NULL;
}

/* how m goes to the place r (converted to the save's generation), or why it can't */
static const char* fitFor(struct Ref r, const struct GBMon* m, struct GBMon* out) {
	if (!m)
		return NULL;
	if (r.bank) {
		*out = *m;
		return NULL;
	}
	if (gbmRegion(m) != s.save.region)
		return "As in the games, Japanese, Korean and international Pokemon can't go to each other's games.";
	return gbmAs(m, s.save.gen, out);
}

static bool swapSlots(struct Ref a, struct Ref b) {
	struct GBMon* ma = at(a);
	struct GBMon* mb = at(b);
	struct GBMon x = {0}, y = {0};
	const char* why = fitFor(b, ma, &x);
	if (!why)
		why = fitFor(a, mb, &y);
	if (why) {
		snprintf(s.note, sizeof(s.note), "%s", why);
		return false;
	}
	struct GBMon* pa = a.bank ? &s.bank.boxes[a.box].slots[a.slot] : &s.cart[a.box][a.slot];
	struct GBMon* pb = b.bank ? &s.bank.boxes[b.box].slots[b.slot] : &s.cart[b.box][b.slot];
	*pb = x; // x is all zero when ma was empty
	*pa = y;
	return true;
}

static int countMarked(void) {
	int n = 0;
	for (int side = 0; side < 2; ++side)
		for (int b = 0; b < GBANK_MAX; ++b)
			for (int i = 0; i < G12_MAX_SLOTS; ++i)
				n += s.marked[side][b][i];
	return n;
}

static void moveMarked(struct Ref to) {
	static struct Ref refs[GBANK_MAX * GSLOTS + G12_MAX_BOXES * G12_MAX_SLOTS];
	static struct GBMon mons[GBANK_MAX * GSLOTS + G12_MAX_BOXES * G12_MAX_SLOTS];
	int n = 0;
	for (int side = 0; side < 2; ++side)
		for (int b = 0; b < (side ? s.bank.count : cartBoxes()); ++b)
			for (int i = 0; i < (side ? GSLOTS : cartSlots()); ++i) {
				struct Ref r = {side, b, i};
				struct GBMon* m;
				if (!s.marked[side][b][i] || !(m = at(r)))
					continue;
				const char* why = fitFor(to, m, &mons[n]);
				if (why) {
					snprintf(s.note, sizeof(s.note), "%s", why);
					return;
				}
				refs[n++] = r;
			}
	if (!n) {
		snprintf(s.note, sizeof(s.note), "Mark some Pokemon with A first.");
		return;
	}
	static struct GBank before;
	static struct GBMon cartBefore[G12_MAX_BOXES][G12_MAX_SLOTS];
	before = s.bank;
	memcpy(cartBefore, s.cart, sizeof(cartBefore));
	for (int k = 0; k < n; ++k)
		memset(refs[k].bank ? &s.bank.boxes[refs[k].box].slots[refs[k].slot] : &s.cart[refs[k].box][refs[k].slot], 0,
		       sizeof(struct GBMon));
	int box = to.box, slot = to.slot, placed = 0;
	const int slots = to.bank ? GSLOTS : cartSlots();
	while (placed < n) {
		const int boxes = to.bank ? s.bank.count : cartBoxes();
		if (box >= boxes) {
			if (!to.bank || s.bank.count >= GBANK_MAX)
				break;
			snprintf(s.bank.boxes[s.bank.count].name, sizeof(s.bank.boxes[0].name), "BANK %d", s.bank.count + 1);
			++s.bank.count;
		}
		struct Ref r = {to.bank, box, slot};
		if (!at(r)) {
			*(to.bank ? &s.bank.boxes[box].slots[slot] : &s.cart[box][slot]) = mons[placed++];
		}
		if (++slot == slots) {
			slot = 0;
			++box;
		}
	}
	if (placed < n) {
		s.bank = before;
		memcpy(s.cart, cartBefore, sizeof(cartBefore));
		snprintf(s.note, sizeof(s.note), "There isn't room for %d Pokemon from there. Start further back, or make some room.", n);
		return;
	}
	memset(s.marked, 0, sizeof(s.marked));
	snprintf(s.note, sizeof(s.note), "Moved %d Pokemon.", n);
}

static bool cartChanged(void) { return s.loaded && memcmp(s.orig, s.cart, sizeof(s.orig)); }
static bool bankChanged(void) { return memcmp(&s.bank, &s.origBank, sizeof(s.bank)) != 0; }

static bool onCart(const struct GBSave* save, const struct GBMon* m) {
	char id[17], id2[17];
	gbmIdentity(m, id);
	for (int b = 0; b < save->l.boxes; ++b)
		for (int i = 0; i < save->l.slots; ++i)
			if (gbmPresent(&save->boxes[b][i])) {
				gbmIdentity(&save->boxes[b][i], id2);
				if (!strcmp(id, id2))
					return true;
			}
	struct GBMon party[6];
	g12Party(save, party);
	for (int i = 0; i < 6; ++i)
		if (gbmPresent(&party[i])) {
			gbmIdentity(&party[i], id2);
			if (!strcmp(id, id2))
				return true;
		}
	return false;
}

/* the journal: owner, then the Pokemon that went each way (gen, size, 73 bytes each) */
struct Moves {
	int deposited, withdrawn;
	struct GBMon mons[G12_MAX_BOXES * G12_MAX_SLOTS * 2];
};

static void collectMoves(struct Moves* mv) {
	mv->deposited = mv->withdrawn = 0;
	for (int pass = 0; pass < 2; ++pass) {
		struct GBMon (*from)[G12_MAX_SLOTS] = pass ? s.cart : s.orig;
		struct GBMon (*to)[G12_MAX_SLOTS] = pass ? s.orig : s.cart;
		for (int b = 0; b < cartBoxes(); ++b)
			for (int i = 0; i < cartSlots(); ++i) {
				if (!gbmPresent(&from[b][i]))
					continue;
				char id[17], id2[17];
				gbmIdentity(&from[b][i], id);
				bool still = false;
				for (int b2 = 0; b2 < cartBoxes() && !still; ++b2)
					for (int i2 = 0; i2 < cartSlots() && !still; ++i2)
						if (gbmPresent(&to[b2][i2])) {
							gbmIdentity(&to[b2][i2], id2);
							still = !strcmp(id, id2);
						}
				if (!still)
					mv->mons[mv->deposited + mv->withdrawn] = from[b][i], pass ? ++mv->withdrawn : ++mv->deposited;
			}
	}
}

static bool saveJournal(const struct Moves* mv) {
	if (!writeFolder(GPENDING, &s.bank))
		return false;
	FILE* f = fopen(GJOURNAL ".part", "wb");
	if (!f)
		return false;
	bool ok = fwrite("GBG1", 1, 4, f) == 4 && fwrite(s.owner, 1, 48, f) == 48 && fwrite(&mv->deposited, 4, 1, f) == 1 &&
	          fwrite(&mv->withdrawn, 4, 1, f) == 1 &&
	          fwrite(mv->mons, sizeof(struct GBMon), mv->deposited + mv->withdrawn, f) == (size_t) (mv->deposited + mv->withdrawn);
	ok = gblFlush(f) && ok;
	fclose(f);
	remove(GJOURNAL);
	return ok && rename(GJOURNAL ".part", GJOURNAL) == 0;
}

static void clearJournal(void) {
	remove(GJOURNAL);
	rmTree(GPENDING);
}

static bool finishJournal(char* message, size_t size) {
	FILE* f = fopen(GJOURNAL, "rb");
	if (!f)
		return false;
	char magic[4], owner[48];
	static struct Moves mv;
	bool ok = fread(magic, 1, 4, f) == 4 && !memcmp(magic, "GBG1", 4) && fread(owner, 1, 48, f) == 48 &&
	          fread(&mv.deposited, 4, 1, f) == 1 && fread(&mv.withdrawn, 4, 1, f) == 1 && mv.deposited >= 0 &&
	          mv.withdrawn >= 0 && mv.deposited + mv.withdrawn <= (int) (sizeof(mv.mons) / sizeof(*mv.mons)) &&
	          fread(mv.mons, sizeof(struct GBMon), mv.deposited + mv.withdrawn, f) == (size_t) (mv.deposited + mv.withdrawn);
	fclose(f);
	owner[47] = '\0';
	if (!ok || strcmp(owner, s.owner))
		return false;
	static struct GBank future;
	int skipped;
	if (!readFolder(GPENDING, &future, &skipped))
		return false;
	int kept = 0, back = 0;
	for (int k = 0; k < mv.deposited; ++k) {
		if (!onCart(&s.save, &mv.mons[k]))
			continue;
		char id[17], id2[17];
		gbmIdentity(&mv.mons[k], id);
		for (int b = 0; b < future.count; ++b)
			for (int i = 0; i < GSLOTS; ++i)
				if (gbmPresent(&future.boxes[b].slots[i])) {
					gbmIdentity(&future.boxes[b].slots[i], id2);
					if (!strcmp(id, id2)) {
						memset(&future.boxes[b].slots[i], 0, sizeof(struct GBMon));
						++kept;
					}
				}
	}
	for (int k = mv.deposited; k < mv.deposited + mv.withdrawn; ++k)
		if (!onCart(&s.save, &mv.mons[k]) && bankPut(&future, &mv.mons[k]))
			++back;
	if (!saveBank(&future))
		return false;
	clearJournal();
	s.bank = s.origBank = future;
	if (kept || back)
		snprintf(message, size, "The last change didn't reach the cartridge completely. The bank was matched to what's "
		         "on it: %d Pokemon stayed on the cartridge and %d went back in the bank.", kept, back);
	else
		snprintf(message, size, "The last change was written to the cartridge, so the bank has been brought up to date.");
	return true;
}

static bool openSave(const uint8_t* raw, size_t size, const char* hint, struct GUIParams* gui) {
	const char* why = NULL;
	if (!g12Parse(&s.save, raw, size, hint, &why)) {
		gblNotify(gui, why);
		return false;
	}
	g12Owner(&s.save, s.owner, sizeof(s.owner));
	g12Trainer(&s.save, s.trainer, sizeof(s.trainer), &s.tid);
	snprintf(s.game, sizeof(s.game), "%s%s", g12GameName(s.save.game),
	         s.save.region == G12_JP ? " (JP)" : s.save.region == G12_KO ? " (KO)" : "");
	char message[256];
	if (finishJournal(message, sizeof(message)))
		gblNotify(gui, message);
	memcpy(s.orig, s.save.boxes, sizeof(s.orig));
	memcpy(s.cart, s.orig, sizeof(s.cart));
	for (int b = 0; b < s.save.l.boxes; ++b)
		g12BoxName(&s.save, b, s.cartNames[b], sizeof(s.cartNames[b]));
	s.loaded = true;
	s.cartBox = 0;
	memset(s.marked, 0, sizeof(s.marked));
	s.holding = false;
	return true;
}

static bool loadCart(struct GUIParams* gui) {
	struct GBLLink link = {0};
	struct GBClient c = {.link = &link};
	bool ok = false;
	if (!gbcStart(&c, gui, "Switch on your GBA to read the Game Boy cartridge's boxes", "the Pokemon cartridge")) {
		if (strcmp(c.error, "Cancelled."))
			gblNotify(gui, c.error);
		goto done;
	}
	struct GBHeader h;
	if (!gbcReadHeader(&c, &h)) {
		gblNotify(gui, c.error);
		goto done;
	}
	int gen = 0;
	char hint[3] = "";
	s.flashMenu = !h.ok;
	if (h.ok && !g12GameOfTitle(h.title, &gen, hint)) {
		gblNotify(gui, "The Game Boy Pokemon Bank works with Pokemon Red, Blue, Yellow, Gold, Silver and Crystal.");
		goto done;
	}
	size_t size = 0;
	uint8_t* data = s.flashMenu ? gbcReadSRAMRaw(&c) : gbcDump(&c, true, &size);
	if (s.flashMenu)
		size = data ? 0x8000 : 0;
	if (!data) {
		gblNotify(gui, c.error);
		goto done;
	}
	s.fromFile = false;
	ok = openSave(data, size, hint, gui);
	free(data);
done:
	if (link.open)
		gblConfigureGBA(&link.wire);
	gblLinkClose(&link);
	return ok;
}

static bool loadFile(struct GUIParams* gui) {
	static const char* const ext[] = {".sav", ".srm", NULL};
	char path[GBL_PATH];
	if (!gblPickFile(gui, "Open a Red, Blue, Yellow, Gold, Silver or Crystal save", "sdmc:/", ext, path, sizeof(path)))
		return false;
	size_t size = 0;
	uint8_t* data = gblReadFile(path, &size);
	if (!data) {
		gblNotify(gui, "Couldn't read that file.");
		return false;
	}
	s.fromFile = true;
	snprintf(s.filePath, sizeof(s.filePath), "%s", path);
	const bool ok = openSave(data, size, "", gui);
	free(data);
	return ok;
}

static void commit(struct GUIParams* gui) {
	if (!cartChanged() && !bankChanged()) {
		snprintf(s.note, sizeof(s.note), "Nothing has changed since the last save.");
		return;
	}
	if (!cartChanged()) {
		if (saveBank(&s.bank)) {
			s.origBank = s.bank;
			snprintf(s.note, sizeof(s.note), "Saved. (Only the bank's boxes changed.)");
		} else {
			snprintf(s.note, sizeof(s.note), "Couldn't save the bank on the microSD card.");
		}
		return;
	}
	static uint8_t newSave[G12_SAVE];
	g12WithBoxes(&s.save, s.cart, newSave);
	static struct Moves mv;
	collectMoves(&mv);
	gblDrawProgress(gui, "Keeping a note of the change on the microSD card...", 0, 0);
	if (!saveJournal(&mv)) {
		snprintf(s.note, sizeof(s.note), "Couldn't save on the microSD card, so nothing was written.");
		return;
	}
	char when[32], dir[GBL_PATH], backup[GBL_PATH + 96];
	stamp(when, sizeof(when));
	snprintf(dir, sizeof(dir), GBL_ROOT "/backups/GB/%s", g12GameName(s.save.game));
	gblMakeDirs(dir);
	snprintf(backup, sizeof(backup), "%s/before Pokemon Bank - %s.sav", dir, when);
	if (s.fromFile) {
		size_t size = 0;
		uint8_t* now = gblReadFile(s.filePath, &size);
		if (!now || size < G12_SAVE || memcmp(now, s.save.raw, G12_SAVE)) {
			free(now);
			clearJournal();
			snprintf(s.note, sizeof(s.note), "The save file changed since it was opened. Nothing was written: open it again.");
			s.locked = true;
			return;
		}
		bool ok = gblWriteFile(backup, now, size);
		if (ok) {
			memcpy(now, newSave, G12_SAVE); // mGBA's clock data after the save is kept as it is
			ok = gblWriteFile(s.filePath, now, size);
		}
		free(now);
		if (!ok) {
			snprintf(s.note, sizeof(s.note), "Couldn't write the save file. The bank wasn't changed; open this save again "
			         "and the bank finishes the change.");
			s.locked = true;
			return;
		}
	} else {
		struct GBLLink link = {0};
		struct GBClient c = {.link = &link};
		bool written = false;
		while (appletMainLoop()) {
			uint8_t* now = NULL;
			size_t size = 0;
			bool ok = gbcStart(&c, gui, "Switch on your GBA to save the boxes to the cartridge", "the same Pokemon cartridge");
			if (ok) {
				now = s.flashMenu ? gbcReadSRAMRaw(&c) : gbcDump(&c, true, &size);
				if (s.flashMenu)
					size = now ? 0x8000 : 0;
				ok = now && size >= G12_SAVE;
			}
			if (ok && memcmp(now, s.save.raw, G12_SAVE)) {
				free(now);
				clearJournal();
				snprintf(s.note, sizeof(s.note), "It's a different cartridge, or the game was saved on it since its boxes "
				         "were opened. Nothing was written. Load the cartridge again.");
				s.locked = true;
				if (link.open)
					gblConfigureGBA(&link.wire);
				gblLinkClose(&link);
				return;
			}
			if (ok)
				ok = gblWriteFile(backup, now, size);
			if (ok) {
				// the whole 32 KB (the save memory as the cartridge has it, with the new boxes)
				memcpy(now, newSave, G12_SAVE);
				ok = s.flashMenu ? gbcWriteSRAMRaw(&c, now) : gbcRestore(&c, now, size);
				if (ok && !s.flashMenu) {
					size_t backSize = 0;
					uint8_t* back = gbcDump(&c, true, &backSize);
					ok = back && backSize == size && !memcmp(back, now, size);
					free(back);
				}
			}
			free(now);
			if (ok) {
				written = true;
				break;
			}
			if (!strcmp(c.error, "Cancelled.") ||
			    gblAsk(gui, c.error[0] ? c.error : "Couldn't save to the cartridge.", "Try again", "Stop"))
				break;
		}
		if (link.open)
			gblConfigureGBA(&link.wire);
		gblLinkClose(&link);
		if (!written) {
			snprintf(s.note, sizeof(s.note), "The boxes weren't written to the cartridge completely, so the bank wasn't "
			         "changed yet. No Pokemon are lost: load this cartridge again and the bank finishes the change.");
			s.locked = true;
			return;
		}
	}
	if (!saveBank(&s.bank)) {
		snprintf(s.note, sizeof(s.note), "Written, but the bank couldn't be saved on the microSD card. Load this save "
		         "again and the bank finishes the change.");
		s.locked = true;
		return;
	}
	clearJournal();
	const char* why;
	g12Parse(&s.save, newSave, G12_SAVE, s.save.game, &why);
	memcpy(s.orig, s.save.boxes, sizeof(s.orig));
	memcpy(s.cart, s.orig, sizeof(s.cart));
	s.origBank = s.bank;
	snprintf(s.note, sizeof(s.note), "Saved: %d Pokemon went to the bank and %d to the %s, checked after writing.",
	         mv.deposited, mv.withdrawn, s.fromFile ? "save file" : "cartridge");
}

/* ------------------------------------------------------------------------------ drawing */
enum { CELL_W = 84, CELL_H = 64, GRID_Y = 196, LEFT_X = 40, RIGHT_X = 470, INFO_X = 902 };

static void drawPanel(bool bank) {
	const int x0 = bank ? RIGHT_X : LEFT_X;
	const int box = bank ? s.bankBox : s.cartBox;
	const int slots = bank ? GSLOTS : cartSlots();
	const int cols = slots > 20 ? 6 : 5;
	const int cw = slots > 20 ? 68 : CELL_W, ch = slots > 20 ? 54 : CELL_H;
	gblCard(x0 - 10, 150, 430, 5 * CELL_H + 64, GBL_PANEL, s.cursor.bank == bank ? GBL_ACCENT : GBL_EDGE);
	char head[64];
	if (bank)
		snprintf(head, sizeof(head), "<  %s  >   %d/%d", s.bank.boxes[box].name, box + 1, s.bank.count);
	else if (s.loaded)
		snprintf(head, sizeof(head), "<  %s  >   %d/%d", s.cartNames[box], box + 1, cartBoxes());
	else
		snprintf(head, sizeof(head), "No cartridge loaded");
	gblText(x0, 158, GBL_SMALL, s.cursor.bank == bank ? GBL_ACCENT : GBL_INK, head);
	if (!bank && !s.loaded)
		return;
	for (int i = 0; i < slots; ++i) {
		struct Ref r = {bank, box, i};
		const int x = x0 + (i % cols) * cw, y = GRID_Y + (i / cols) * ch;
		const bool here = s.cursor.bank == bank && s.cursor.slot == i;
		const bool marked = s.marked[bank][box][i];
		const bool held = s.holding && s.held.bank == bank && s.held.box == box && s.held.slot == i;
		gblRounded(x, y, cw - 6, ch - 6, 8, here ? GBL_ACCENT_BG : marked ? 0x3A2F5A : GBL_PANEL);
		if (here)
			gblFill(x, y - 3, cw - 6, 3, GBL_ACCENT);
		const struct GBMon* m = at(r);
		if (!m || held)
			continue;
		char name[16];
		snprintf(name, sizeof(name), "%.8s", gbmEgg(m) ? "Egg" : g12SpeciesName(gbmSpecies(m)));
		gblText(x + 6, y + 6, GBL_SMALL, gbmShiny(m) ? GBL_WARN : GBL_INK, name);
		char lv[12];
		snprintf(lv, sizeof(lv), "Lv%d %s", gbmLevel(m), gbmRegion(m) == G12_JP ? "JP" : gbmRegion(m) == G12_KO ? "KO" : "");
		gblText(x + 6, y + 30, GBL_SMALL, m->gen == 1 ? GBL_BLUE : GBL_MUTED, lv);
	}
}

static void drawInfo(void) {
	gblCard(INFO_X, 150, 338, 500, GBL_PANEL, GBL_EDGE);
	static const char* const modes[] = {"Move", "Move Multi", "Release"};
	char line[128];
	int y = 162;
	snprintf(line, sizeof(line), "Mode: %s", modes[s.mode]);
	gblText(INFO_X + 18, y, GBL_LABEL, GBL_ACCENT, line);
	y += 40;
	if (s.loaded) {
		snprintf(line, sizeof(line), "%s", s.game);
		gblText(INFO_X + 18, y, GBL_SMALL, GBL_INK, line);
		y += 26;
		snprintf(line, sizeof(line), "%s (%05d)", s.trainer, s.tid);
		gblText(INFO_X + 18, y, GBL_SMALL, GBL_MUTED, line);
		y += 30;
	}
	const struct GBMon* m = s.holding ? at(s.held) : at(s.cursor);
	if (m) {
		char nick[24];
		gbmNickname(m, nick, sizeof(nick));
		snprintf(line, sizeof(line), "%s%s", gbmEgg(m) ? "Egg" : nick, gbmShiny(m) ? " *" : "");
		gblText(INFO_X + 18, y, GBL_LABEL, gbmShiny(m) ? GBL_WARN : GBL_INK, line);
		y += 34;
		const char g = gbmGender(m);
		snprintf(line, sizeof(line), "%s  Lv %d%s%s", g12SpeciesName(gbmSpecies(m)), gbmLevel(m), g ? "  " : "",
		         g == 'M' ? "M" : g == 'F' ? "F" : "");
		gblText(INFO_X + 18, y, GBL_SMALL, GBL_INK, line);
		y += 26;
		int dv[5];
		gbmDVs(m, dv);
		snprintf(line, sizeof(line), "DVs %d/%d/%d/%d/%d", dv[0], dv[1], dv[2], dv[3], dv[4]);
		gblText(INFO_X + 18, y, GBL_SMALL, GBL_MUTED, line);
		y += 26;
		snprintf(line, sizeof(line), "Generation %d form (.pk%d)", m->gen, m->gen);
		gblText(INFO_X + 18, y, GBL_SMALL, GBL_MUTED, line);
		y += 26;
		gblText(INFO_X + 18, y, GBL_SMALL, GBL_MUTED, "X: full summary");
		y += 32;
	}
	gblFill(INFO_X + 18, y, 300, 1, GBL_EDGE);
	y += 12;
	if (s.note[0])
		y = gblTextWrap(INFO_X + 18, y, 300, GBL_SMALL, GBL_WARN, s.note, 26);
	if (countMarked()) {
		snprintf(line, sizeof(line), "%d marked", countMarked());
		gblText(INFO_X + 18, y + 6, GBL_SMALL, GBL_PURPLE, line);
	}
}

static void summary(struct GUIParams* gui, const struct GBMon* m) {
	if (!m)
		return;
	static char text[2048];
	char nick[24], ot[24];
	gbmNickname(m, nick, sizeof(nick));
	gbmOT(m, ot, sizeof(ot));
	int dv[5], se[5], moves[4];
	gbmDVs(m, dv);
	gbmStatExp(m, se);
	gbmMoves(m, moves);
	const char g = gbmGender(m);
	int n = snprintf(text, sizeof(text),
	    "%s%s\n%s  #%d   Level %d%s%s\nOT: %s   ID %05d\n\nDVs  HP %d  Atk %d  Def %d  Spe %d  Spc %d\n"
	    "Stat exp  HP %d  Atk %d  Def %d  Spe %d  Spc %d\n\nMoves: %s (%d)  %s (%d)  %s (%d)  %s (%d)\n",
	    gbmEgg(m) ? "Egg" : nick, gbmShiny(m) ? "  SHINY (in Gold, Silver and Crystal's terms)" : "",
	    g12SpeciesName(gbmSpecies(m)), gbmSpecies(m), gbmLevel(m), g ? "  " : "", g == 'M' ? "Male" : g == 'F' ? "Female" : "",
	    ot, gbmTID(m), dv[0], dv[1], dv[2], dv[3], dv[4], se[0], se[1], se[2], se[3], se[4],
	    g12MoveName(moves[0]), gbmPP(m, 0), g12MoveName(moves[1]), gbmPP(m, 1), g12MoveName(moves[2]), gbmPP(m, 2),
	    g12MoveName(moves[3]), gbmPP(m, 3));
	if (m->gen == 2 && n > 0 && (size_t) n < sizeof(text))
		n += snprintf(text + n, sizeof(text) - n, "\nHeld item: %s   Friendship: %d   Pokerus: %s%s\n",
		              gbmHeldItem(m) ? g12ItemName(gbmHeldItem(m)) : "none", gbmFriendship(m),
		              gbmPokerus(m) ? (gbmPokerus(m) & 15 ? "infected" : "cured") : "never",
		              gbmCaughtData(m) ? "   (Crystal caught data)" : "");
	else if (n > 0 && (size_t) n < sizeof(text))
		snprintf(text + n, sizeof(text) - n, "\nCatch rate: %d\n", gbmCatchRate(m));
	gblShowText(gui, "Summary", text);
}

static void turn(bool bank, int by) {
	if (bank) {
		s.bankBox = (s.bankBox + by + s.bank.count) % s.bank.count;
		if (s.cursor.bank)
			s.cursor.box = s.bankBox;
	} else if (s.loaded) {
		s.cartBox = (s.cartBox + by + cartBoxes()) % cartBoxes();
		if (!s.cursor.bank)
			s.cursor.box = s.cartBox;
	}
}

static void bankScreen(struct GUIParams* gui) {
	PadState pad;
	padInitializeDefault(&pad);
	padUpdate(&pad);
	s.cursor = (struct Ref) {!s.loaded, s.loaded ? s.cartBox : s.bankBox, 0};
	u64 repeatAt = 0;
	bool dirty = true;
	while (appletMainLoop()) {
		padUpdate(&pad);
		u64 down = padGetButtonsDown(&pad);
		const u64 held = padGetButtons(&pad);
		const u64 now = armTicksToNs(armGetSystemTick()) / 1000000;
		const u64 dirs = HidNpadButton_AnyUp | HidNpadButton_AnyDown | HidNpadButton_AnyLeft | HidNpadButton_AnyRight;
		if (down & dirs)
			repeatAt = now + 350;
		else if ((held & dirs) && now > repeatAt) {
			down |= held & dirs;
			repeatAt = now + 90;
		}
		if (down)
			dirty = true;
		const int slots = s.cursor.bank ? GSLOTS : cartSlots();
		const int cols = slots > 20 ? 6 : 5;
		if (down & HidNpadButton_B) {
			if (s.holding)
				s.holding = false;
			else if (countMarked())
				memset(s.marked, 0, sizeof(s.marked));
			else if (!(bankChanged() || cartChanged()) || gblConfirm(gui, "Leave without saving? The changes are dropped.")) {
				memcpy(s.cart, s.orig, sizeof(s.cart));
				s.bank = s.origBank;
				if (s.bankBox >= s.bank.count)
					s.bankBox = 0;
				break;
			}
		}
		if (down & HidNpadButton_AnyUp)
			s.cursor.slot = (s.cursor.slot + slots - cols) % slots;
		if (down & HidNpadButton_AnyDown)
			s.cursor.slot = (s.cursor.slot + cols) % slots;
		if (down & HidNpadButton_AnyLeft) {
			if (s.cursor.slot % cols)
				--s.cursor.slot;
			else if (s.cursor.bank && s.loaded) {
				s.cursor = (struct Ref) {false, s.cartBox, s.cursor.slot / cols * (cartSlots() > 20 ? 6 : 5) +
				                                           (cartSlots() > 20 ? 5 : 4)};
				if (s.cursor.slot >= cartSlots())
					s.cursor.slot = cartSlots() - 1;
			}
		}
		if (down & HidNpadButton_AnyRight) {
			if (s.cursor.slot % cols != cols - 1 && s.cursor.slot + 1 < slots)
				++s.cursor.slot;
			else if (!s.cursor.bank) {
				s.cursor = (struct Ref) {true, s.bankBox, (s.cursor.slot / cols) * 5};
				if (s.cursor.slot >= GSLOTS)
					s.cursor.slot = GSLOTS - 5;
			}
		}
		if (down & HidNpadButton_L)
			turn(s.cursor.bank, -1);
		if (down & HidNpadButton_R)
			turn(s.cursor.bank, 1);
		if (down & HidNpadButton_ZL) {
			turn(false, -1);
			turn(true, -1);
		}
		if (down & HidNpadButton_ZR) {
			turn(false, 1);
			turn(true, 1);
		}
		if (down & HidNpadButton_Y) {
			s.mode = (s.mode + 1) % 3;
			s.holding = false;
			memset(s.marked, 0, sizeof(s.marked));
			s.note[0] = '\0';
		}
		if ((down & HidNpadButton_A) && !s.locked && (s.cursor.bank || s.loaded)) {
			s.note[0] = '\0';
			if (s.mode == MOVE) {
				if (!s.holding) {
					if (at(s.cursor)) {
						s.held = s.cursor;
						s.holding = true;
					}
				} else if (swapSlots(s.held, s.cursor)) {
					s.holding = false;
				}
			} else if (at(s.cursor)) {
				s.marked[s.cursor.bank][s.cursor.box][s.cursor.slot] ^= 1;
			}
		}
		if (down & HidNpadButton_X) {
			if (s.mode == MOVE)
				summary(gui, at(s.cursor));
			else if (s.mode == MULTI && !s.locked)
				moveMarked(s.cursor);
			else if (s.mode == RELEASE && !s.locked && countMarked()) {
				char q[96];
				snprintf(q, sizeof(q), "Release %d Pokemon? Undo (-) brings them back until you save.", countMarked());
				if (gblConfirm(gui, q)) {
					int n = 0;
					for (int side = 0; side < 2; ++side)
						for (int b = 0; b < GBANK_MAX; ++b)
							for (int i = 0; i < G12_MAX_SLOTS; ++i)
								if (s.marked[side][b][i]) {
									struct Ref r = {side, b, i};
									if (at(r)) {
										memset(at(r), 0, sizeof(struct GBMon));
										++n;
									}
								}
					memset(s.marked, 0, sizeof(s.marked));
					snprintf(s.note, sizeof(s.note), "Released %d Pokemon.", n);
				}
			}
		}
		if ((down & HidNpadButton_Minus) && (bankChanged() || cartChanged()) &&
		    gblConfirm(gui, "Undo every change since the last save?")) {
			memcpy(s.cart, s.orig, sizeof(s.cart));
			s.bank = s.origBank;
			if (s.bankBox >= s.bank.count)
				s.bankBox = s.bank.count - 1;
			if (s.cursor.bank)
				s.cursor.box = s.bankBox;
			memset(s.marked, 0, sizeof(s.marked));
			s.holding = false;
			snprintf(s.note, sizeof(s.note), "Back as it was at the last save.");
		}
		if (down & HidNpadButton_Plus) {
			s.holding = false;
			commit(gui);
		}
		if (dirty) {
			char sub[96];
			snprintf(sub, sizeof(sub), "%s", bankChanged() || cartChanged() ? "Unsaved changes - + saves" :
			                                                                  "Red, Blue, Yellow, Gold, Silver, Crystal");
			gblScreen("Game Boy Pokemon Bank", sub,
			          s.mode == MOVE ? "A pick up / put down   L/R box   ZL/ZR both   Y mode   X summary   - undo" :
			          s.mode == MULTI ? "A mark   X move marked here   L/R box   Y mode   - undo" :
			                            "A mark   X release marked   L/R box   Y mode   - undo", "B  Back");
			drawPanel(false);
			drawPanel(true);
			drawInfo();
			dirty = false;
		}
		gblPresent(gui);
	}
}

void gblGBBankMenu(struct GUIParams* gui) {
	static const struct GBLMenuItem items[] = {
		{"Open the bank", "Look through and tidy the bank (no cartridge needed)"},
		{"Load from cartridge", "The GBA becomes a Game Boy Color to read it"},
		{"Open a save file", "A .sav from a flash cart's SD card or an emulator"},
	};
	gblMakeDirs(GBANK);
	memset(&s, 0, sizeof(s));
	int skipped = 0;
	if (!loadBank(&s.bank, &skipped)) {
		gblNotify(gui, "Couldn't read the Game Boy Pokemon Bank's folders on the microSD card.");
		return;
	}
	s.origBank = s.bank;
	if (skipped)
		snprintf(s.note, sizeof(s.note), "%d file(s) in the bank's folders couldn't be used.", skipped);
	struct GBLMenu menu = {.title = "Game Boy Pokemon Bank", .subtitle = "Red, Blue, Yellow, Gold, Silver, Crystal",
	                       .items = items, .count = 3,
	                       .hint = "A flash cart showing its own menu (like the EZ-Flash Junior) has its save read "
	                               "straight from its save memory. Moving between generations works like the Time Capsule."};
	while (appletMainLoop()) {
		const int choice = gblRunMenu(gui, &menu);
		if (choice < 0)
			break;
		if (choice == 1 && !loadCart(gui))
			continue;
		if (choice == 2 && !loadFile(gui))
			continue;
		s.locked = false;
		bankScreen(gui);
		GUIInvalidateKeys(gui);
	}
}
