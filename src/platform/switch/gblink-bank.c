/* SPDX-License-Identifier: GPL-3.0-only
 * The Pokemon Bank: the PC boxes of Pokemon Emerald, FireRed or LeafGreen on a cartridge (over
 * GB-Link) or in a save file, next to boxes kept on the microSD card. From GB-Link Companion's
 * bank.go, bankedit.go, bankstore.go and bankfiles.go.
 *
 * On the microSD card: /switch/GB-Link/Pokemon Bank/Boxes/Box 01 - BANK 1/Slot 05 - NAME - PID.pk3
 * (decrypted as PKHeX saves them; .pk3 files from PKHeX can be put in). Backups/ keeps a dated
 * copy of the boxes from before each save.
 *
 * Nothing changes until Save: then a note of the change is written first, the cartridge is
 * written and read back, and only then are the bank's folders updated. If it stops part way,
 * the next time that cartridge is opened the bank is matched to what's on it: none are lost.
 */
#include "gblink-app.h"
#include "gblink-g3.h"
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

#define BANK_DIR GBL_ROOT "/Pokemon Bank"
#define BOXES BANK_DIR "/Boxes"
#define BOXES_NEW BANK_DIR "/Boxes.new"
#define PENDING_DIR BANK_DIR "/Pending"
#define JOURNAL BANK_DIR "/bank-pending.bin"
#define BACKUPS BANK_DIR "/Backups"
enum { BANK_MAX = 100, BANK_START = 10, BACKUPS_KEPT = 30 };

struct BankBox {
	char name[24];
	bool used[G3_SLOTS];
	uint8_t slots[G3_SLOTS][PK3_SIZE];
};
struct Bank {
	int count;
	struct BankBox boxes[BANK_MAX];
};

/* ------------------------------------------------------------------------- files */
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

static void bankInit(struct Bank* b, int boxes) {
	memset(b, 0, sizeof(*b));
	for (int i = 0; i < boxes && i < BANK_MAX; ++i)
		snprintf(b->boxes[i].name, sizeof(b->boxes[i].name), "BANK %d", i + 1);
	b->count = boxes;
}

static bool bankPut(struct Bank* b, const uint8_t* raw) {
	for (;;) {
		for (int i = 0; i < b->count; ++i)
			for (int j = 0; j < G3_SLOTS; ++j)
				if (!b->boxes[i].used[j]) {
					memcpy(b->boxes[i].slots[j], raw, PK3_SIZE);
					b->boxes[i].used[j] = true;
					return true;
				}
		if (b->count >= BANK_MAX)
			return false;
		snprintf(b->boxes[b->count].name, sizeof(b->boxes[0].name), "BANK %d", b->count + 1);
		++b->count;
	}
}

static bool writeBankFolder(const char* root, const struct Bank* b) {
	rmTree(root);
	if (!gblMakeDirs(root))
		return false;
	for (int i = 0; i < b->count; ++i) {
		char name[32], dir[GBL_PATH + 64];
		fileSafe(b->boxes[i].name, name, sizeof(name));
		snprintf(dir, sizeof(dir), "%s/Box %02d - %s", root, i + 1, name);
		if (mkdir(dir, 0777) && errno != EEXIST)
			return false;
		for (int j = 0; j < G3_SLOTS; ++j) {
			if (!b->boxes[i].used[j])
				continue;
			struct Pk3 p;
			pk3Parse(b->boxes[i].slots[j], &p);
			char nick[24], safe[24], path[GBL_PATH + 160];
			if (p.badEgg)
				snprintf(nick, sizeof(nick), "Bad Egg");
			else
				g3Text(p.nick, p.nickLen, nick, sizeof(nick));
			fileSafe(nick, safe, sizeof(safe));
			snprintf(path, sizeof(path), "%s/Slot %02d - %s - %08X.pk3", dir, j + 1, safe, (unsigned) p.pid);
			uint8_t file[PK3_SIZE];
			pk3ToFile(b->boxes[i].slots[j], file);
			FILE* f = fopen(path, "wb");
			const bool ok = f && fwrite(file, 1, PK3_SIZE, f) == PK3_SIZE && gblFlush(f);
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

static bool readBankFolder(const char* root, struct Bank* b, int* skipped) {
	DIR* d = opendir(root);
	if (!d)
		return false;
	memset(b, 0, sizeof(*b));
	*skipped = 0;
	char* names[BANK_MAX * 2];
	int n = 0;
	struct dirent* e;
	while ((e = readdir(d)) && n < BANK_MAX * 2)
		if (e->d_type == DT_DIR && e->d_name[0] != '.')
			names[n++] = strdup(e->d_name);
	closedir(d);
	qsort(names, n, sizeof(*names), compareNames);
	for (int i = 0; i < n; ++i) {
		int num = 0;
		char boxName[64] = "";
		if (sscanf(names[i], "Box %d - %63[^\n]", &num, boxName) < 1)
			snprintf(boxName, sizeof(boxName), "%s", names[i]);
		if (b->count >= BANK_MAX) {
			free(names[i]);
			continue;
		}
		struct BankBox* box = &b->boxes[b->count++];
		snprintf(box->name, sizeof(box->name), "%s", boxName[0] ? boxName : "BANK");
		char dir[GBL_PATH + 80];
		snprintf(dir, sizeof(dir), "%s/%s", root, names[i]);
		free(names[i]);
		DIR* bd = opendir(dir);
		if (!bd)
			continue;
		struct dirent* f;
		char* loose[64];
		int nl = 0;
		while ((f = readdir(bd))) {
			const char* dot = strrchr(f->d_name, '.');
			if (f->d_type == DT_DIR || !dot || strcasecmp(dot, ".pk3"))
				continue;
			char path[GBL_PATH + 200];
			snprintf(path, sizeof(path), "%s/%s", dir, f->d_name);
			size_t size = 0;
			uint8_t* data = gblReadFile(path, &size);
			uint8_t raw[PK3_SIZE];
			const bool ok = data && pk3FromFile(data, size, raw);
			free(data);
			if (!ok) {
				++*skipped;
				continue;
			}
			int slot = 0;
			if (sscanf(f->d_name, "Slot %d", &slot) == 1 && slot >= 1 && slot <= G3_SLOTS && !box->used[slot - 1]) {
				memcpy(box->slots[slot - 1], raw, PK3_SIZE);
				box->used[slot - 1] = true;
			} else if (nl < 64) {
				loose[nl] = malloc(PK3_SIZE);
				if (loose[nl])
					memcpy(loose[nl++], raw, PK3_SIZE);
			}
		}
		closedir(bd);
		for (int k = 0; k < nl; ++k) { // a .pk3 without "Slot NN": the box's first free slot
			bool placed = false;
			for (int j = 0; j < G3_SLOTS && !placed; ++j)
				if (!box->used[j]) {
					memcpy(box->slots[j], loose[k], PK3_SIZE);
					box->used[j] = placed = true;
				}
			if (!placed)
				++*skipped;
			free(loose[k]);
		}
	}
	return true;
}

static void stamp(char* out, size_t size) {
	const time_t now = time(NULL);
	struct tm* t = localtime(&now);
	if (!t || !strftime(out, size, "%Y-%m-%d %H-%M-%S", t))
		snprintf(out, size, "%llx", (unsigned long long) armGetSystemTick());
}

static void pruneBackups(void) {
	DIR* d = opendir(BACKUPS);
	if (!d)
		return;
	char* names[256];
	int n = 0;
	struct dirent* e;
	while ((e = readdir(d)) && n < 256)
		if (e->d_name[0] != '.')
			names[n++] = strdup(e->d_name);
	closedir(d);
	qsort(names, n, sizeof(*names), compareNames);
	for (int i = 0; i < n; ++i) {
		if (i < n - BACKUPS_KEPT) {
			char p[GBL_PATH + 64];
			snprintf(p, sizeof(p), BACKUPS "/%s", names[i]);
			rmTree(p);
		}
		free(names[i]);
	}
}

static bool loadBank(struct Bank* b, int* skipped) {
	*skipped = 0;
	char complete[GBL_PATH];
	snprintf(complete, sizeof(complete), BOXES_NEW "/.complete");
	if (!exists(BOXES) && exists(complete)) // stopped while swapping the new copy in
		rename(BOXES_NEW, BOXES);
	if (!exists(BOXES)) {
		bankInit(b, BANK_START);
		return true;
	}
	if (!readBankFolder(BOXES, b, skipped))
		return false;
	if (!b->count)
		bankInit(b, BANK_START);
	return true;
}

static bool saveBank(const struct Bank* b) {
	gblMakeDirs(BANK_DIR);
	if (!writeBankFolder(BOXES_NEW, b))
		return false;
	if (exists(BOXES)) {
		char when[32], dest[GBL_PATH];
		stamp(when, sizeof(when));
		gblMakeDirs(BACKUPS);
		snprintf(dest, sizeof(dest), BACKUPS "/%s", when);
		if (rename(BOXES, dest))
			rmTree(BOXES);
	}
	const bool ok = rename(BOXES_NEW, BOXES) == 0;
	pruneBackups();
	return ok;
}

/* the note kept while a change is written: what went each way, and the bank as it will be */
struct Journal {
	char code[5], owner[48];
	int deposited, withdrawn;
	uint8_t (*mons)[PK3_SIZE];
};

static bool saveJournal(const struct Journal* j, const struct Bank* future) {
	if (!writeBankFolder(PENDING_DIR, future))
		return false;
	const size_t n = j->deposited + j->withdrawn;
	const size_t size = 4 + 5 + 48 + 8 + n * PK3_SIZE;
	uint8_t* data = malloc(size);
	if (!data)
		return false;
	memcpy(data, "GBJ1", 4);
	memcpy(data + 4, j->code, 5);
	memcpy(data + 9, j->owner, 48);
	memcpy(data + 57, &j->deposited, 4);
	memcpy(data + 61, &j->withdrawn, 4);
	memcpy(data + 65, j->mons, n * PK3_SIZE);
	const bool ok = gblWriteFile(JOURNAL, data, size);
	free(data);
	return ok;
}

static bool loadJournal(struct Journal* j) {
	size_t size = 0;
	uint8_t* data = gblReadFile(JOURNAL, &size);
	if (!data)
		return false;
	bool ok = size >= 65 && !memcmp(data, "GBJ1", 4);
	if (ok) {
		memcpy(j->code, data + 4, 5);
		j->code[4] = '\0';
		memcpy(j->owner, data + 9, 48);
		j->owner[47] = '\0';
		memcpy(&j->deposited, data + 57, 4);
		memcpy(&j->withdrawn, data + 61, 4);
		const size_t n = (size_t) j->deposited + j->withdrawn;
		ok = j->deposited >= 0 && j->withdrawn >= 0 && size == 65 + n * PK3_SIZE;
		j->mons = ok && n ? malloc(n * PK3_SIZE) : NULL;
		if (ok && n && j->mons)
			memcpy(j->mons, data + 65, n * PK3_SIZE);
	}
	free(data);
	return ok;
}

static void clearJournal(void) {
	remove(JOURNAL);
	rmTree(PENDING_DIR);
}

/* ------------------------------------------------------------------------ the session */
enum BankMode { MOVE, MULTI, RELEASE };
struct Ref {
	bool bank;
	int box, slot;
};

static struct {
	bool cartLoaded, fromFile, locked;
	char filePath[GBL_PATH];
	char code[5], owner[48], game[24], trainer[16];
	int rev, tid, saveType, partyCount;
	struct G3Save save;
	uint8_t orig[G3_BOXES][G3_SLOTS][PK3_SIZE], cart[G3_BOXES][G3_SLOTS][PK3_SIZE];
	char cartNames[G3_BOXES][16];
	struct Bank bank, origBank;
	enum BankMode mode;
	int cartBox, bankBox;
	struct Ref cursor;
	bool holding;
	struct Ref held;
	bool marked[2][BANK_MAX][G3_SLOTS];
	char note[192];
} s;

static uint8_t* rawAt(struct Ref r) {
	return r.bank ? (s.bank.boxes[r.box].used[r.slot] ? s.bank.boxes[r.box].slots[r.slot] : NULL) :
	       (pk3Empty(s.cart[r.box][r.slot]) ? NULL : s.cart[r.box][r.slot]);
}

static void place(struct Ref r, const uint8_t* raw) {
	if (r.bank) {
		s.bank.boxes[r.box].used[r.slot] = raw != NULL;
		if (raw)
			memcpy(s.bank.boxes[r.box].slots[r.slot], raw, PK3_SIZE);
		else
			memset(s.bank.boxes[r.box].slots[r.slot], 0, PK3_SIZE);
	} else if (raw) {
		memcpy(s.cart[r.box][r.slot], raw, PK3_SIZE);
	} else {
		memset(s.cart[r.box][r.slot], 0, PK3_SIZE);
	}
}

static const char* fitsCart(const uint8_t* raw) {
	struct Pk3 p;
	if (raw && pk3Parse(raw, &p) && !pk3Valid(&p))
		return "That one can't go on the cartridge: its data is damaged (the game would show a Bad Egg). It can stay in the bank.";
	return NULL;
}

/* swaps the two slots (one may be empty). false if it isn't allowed. */
static bool swapSlots(struct Ref a, struct Ref b) {
	uint8_t x[PK3_SIZE], y[PK3_SIZE];
	const uint8_t* ra = rawAt(a);
	const uint8_t* rb = rawAt(b);
	const char* why = !b.bank ? fitsCart(ra) : NULL;
	if (!why && !a.bank)
		why = fitsCart(rb);
	if (why) {
		snprintf(s.note, sizeof(s.note), "%s", why);
		return false;
	}
	if (ra)
		memcpy(x, ra, PK3_SIZE);
	if (rb)
		memcpy(y, rb, PK3_SIZE);
	place(b, ra ? x : NULL);
	place(a, rb ? y : NULL);
	return true;
}

static int countMarked(void) {
	int n = 0;
	for (int side = 0; side < 2; ++side)
		for (int b = 0; b < BANK_MAX; ++b)
			for (int i = 0; i < G3_SLOTS; ++i)
				n += s.marked[side][b][i];
	return n;
}

static void clearMarks(void) { memset(s.marked, 0, sizeof(s.marked)); }

/* moves every marked Pokemon to free slots from `to` on (adding bank boxes if need be) */
static void moveMarked(struct Ref to) {
	enum { MAX = BANK_MAX * G3_SLOTS + G3_BOXES * G3_SLOTS };
	static struct Ref refs[MAX];
	static uint8_t mons[MAX][PK3_SIZE];
	int n = 0;
	for (int side = 0; side < 2; ++side)
		for (int b = 0; b < (side ? s.bank.count : G3_BOXES); ++b)
			for (int i = 0; i < G3_SLOTS; ++i)
				if (s.marked[side][b][i]) {
					struct Ref r = {side, b, i};
					const uint8_t* raw = rawAt(r);
					if (!raw)
						continue;
					if (!to.bank && fitsCart(raw)) {
						snprintf(s.note, sizeof(s.note), "One of them can't go on the cartridge: its data is damaged "
						         "(a Bad Egg). Leave it out and try again.");
						return;
					}
					refs[n] = r;
					memcpy(mons[n], raw, PK3_SIZE);
					++n;
				}
	if (!n) {
		snprintf(s.note, sizeof(s.note), "Mark some Pokemon with A first.");
		return;
	}
	const struct Bank before = s.bank;
	uint8_t cartBefore[G3_BOXES][G3_SLOTS][PK3_SIZE];
	memcpy(cartBefore, s.cart, sizeof(cartBefore));
	for (int k = 0; k < n; ++k) // their old slots count as free
		place(refs[k], NULL);
	int box = to.box, slot = to.slot, placed = 0;
	while (placed < n) {
		const int boxes = to.bank ? s.bank.count : G3_BOXES;
		if (box >= boxes) {
			if (!to.bank || s.bank.count >= BANK_MAX)
				break;
			snprintf(s.bank.boxes[s.bank.count].name, sizeof(s.bank.boxes[0].name), "BANK %d", s.bank.count + 1);
			++s.bank.count;
		}
		struct Ref r = {to.bank, box, slot};
		if (!rawAt(r))
			place(r, mons[placed++]);
		if (++slot == G3_SLOTS) {
			slot = 0;
			++box;
		}
	}
	if (placed < n) { // no room: as it was
		s.bank = before;
		memcpy(s.cart, cartBefore, sizeof(cartBefore));
		snprintf(s.note, sizeof(s.note), "There isn't room for %d Pokemon from there %s. Start further back, or make some room.",
		         n, to.bank ? "in the bank" : "on the cartridge");
		return;
	}
	clearMarks(); // moved: nothing's chosen any more
	snprintf(s.note, sizeof(s.note), "Moved %d Pokemon.", n);
}

static int releaseMarked(void) {
	int n = 0;
	for (int side = 0; side < 2; ++side)
		for (int b = 0; b < BANK_MAX; ++b)
			for (int i = 0; i < G3_SLOTS; ++i)
				if (s.marked[side][b][i]) {
					struct Ref r = {side, b, i};
					if (rawAt(r)) {
						place(r, NULL);
						++n;
					}
				}
	clearMarks();
	return n;
}

static bool cartChanged(void) { return s.cartLoaded && memcmp(s.orig, s.cart, sizeof(s.orig)); }
static bool bankChanged(void) { return memcmp(&s.bank, &s.origBank, sizeof(s.bank)) != 0; }

/* Pokemon that went from the cartridge to the bank, and the other way */
static int collectMoves(uint8_t (*out)[PK3_SIZE], int* deposited) {
	int n = 0;
	// on the cartridge before, not after: deposited
	for (int pass = 0; pass < 2; ++pass) {
		uint8_t (*from)[G3_SLOTS][PK3_SIZE] = pass ? s.cart : s.orig;
		uint8_t (*to)[G3_SLOTS][PK3_SIZE] = pass ? s.orig : s.cart;
		for (int b = 0; b < G3_BOXES; ++b)
			for (int i = 0; i < G3_SLOTS; ++i) {
				struct Pk3 p;
				if (!pk3Parse(from[b][i], &p))
					continue;
				bool still = false;
				for (int b2 = 0; b2 < G3_BOXES && !still; ++b2)
					for (int i2 = 0; i2 < G3_SLOTS && !still; ++i2) {
						struct Pk3 q;
						still = pk3Parse(to[b2][i2], &q) && pk3Identity(&q) == pk3Identity(&p);
					}
				if (!still)
					memcpy(out[n++], from[b][i], PK3_SIZE);
			}
		if (!pass)
			*deposited = n;
	}
	return n;
}

static bool onSave(const struct G3Save* save, uint64_t id) {
	static uint8_t boxes[G3_BOXES][G3_SLOTS][PK3_SIZE];
	g3Boxes(save, boxes);
	struct Pk3 p;
	for (int b = 0; b < G3_BOXES; ++b)
		for (int i = 0; i < G3_SLOTS; ++i)
			if (pk3Parse(boxes[b][i], &p) && pk3Identity(&p) == id)
				return true;
	uint8_t party[6][PK3_SIZE];
	const int n = g3Party(save, party);
	for (int i = 0; i < n; ++i)
		if (pk3Parse(party[i], &p) && pk3Identity(&p) == id)
			return true;
	return false;
}

/* an interrupted change: match the bank to what the cartridge has now */
static bool finishJournal(const struct G3Save* save, const char* code, const char* owner, char* message, size_t size) {
	struct Journal j = {0};
	if (!loadJournal(&j))
		return false;
	if (strcmp(j.code, code) || strcmp(j.owner, owner)) {
		free(j.mons);
		return false;
	}
	static struct Bank future;
	int skipped;
	if (!readBankFolder(PENDING_DIR, &future, &skipped)) {
		free(j.mons);
		snprintf(message, size, "The bank's unfinished change couldn't be read. Its note is kept in the Pokemon Bank folder.");
		return false;
	}
	int kept = 0, back = 0;
	for (int k = 0; k < j.deposited; ++k) {
		struct Pk3 p;
		if (!pk3Parse(j.mons[k], &p) || !onSave(save, pk3Identity(&p)))
			continue;
		for (int b = 0; b < future.count; ++b) // still on the cartridge: not in the bank
			for (int i = 0; i < G3_SLOTS; ++i) {
				struct Pk3 q;
				if (future.boxes[b].used[i] && pk3Parse(future.boxes[b].slots[i], &q) && pk3Identity(&q) == pk3Identity(&p)) {
					future.boxes[b].used[i] = false;
					memset(future.boxes[b].slots[i], 0, PK3_SIZE);
					++kept;
				}
			}
	}
	for (int k = j.deposited; k < j.deposited + j.withdrawn; ++k) {
		struct Pk3 p;
		if (!pk3Parse(j.mons[k], &p) || onSave(save, pk3Identity(&p)))
			continue;
		if (bankPut(&future, j.mons[k])) // not on the cartridge: back in the bank
			++back;
	}
	free(j.mons);
	if (!saveBank(&future)) {
		snprintf(message, size, "The bank's unfinished change couldn't be saved. Try again.");
		return false;
	}
	clearJournal();
	s.bank = s.origBank = future;
	if (kept || back)
		snprintf(message, size, "The last change didn't reach the cartridge completely. The bank was matched to "
		         "what's on it: %d Pokemon stayed on the cartridge and %d went back in the bank.", kept, back);
	else
		snprintf(message, size, "The last change was written to the cartridge, so the bank has been brought up to date.");
	return true;
}

static void gameNameOf(const char* code, char* out, size_t size) {
	const char* g = !strncmp(code, "BPE", 3) ? "Emerald" : !strncmp(code, "BPR", 3) ? "FireRed" : "LeafGreen";
	snprintf(out, size, "%s", g);
}

static bool openSave(const uint8_t* raw, size_t size, const char* code, int rev, struct GUIParams* gui, struct GBLLink* link) {
	const char* why = NULL;
	if (!g3ParseSave(&s.save, raw, size, code, &why)) {
		gblNotify(gui, why);
		return false;
	}
	snprintf(s.code, sizeof(s.code), "%s", code);
	s.rev = rev;
	g3Owner(&s.save, s.owner, sizeof(s.owner));
	int sid;
	g3Trainer(&s.save, s.trainer, sizeof(s.trainer), &s.tid, &sid);
	gameNameOf(code, s.game, sizeof(s.game));
	char message[256];
	if (finishJournal(&s.save, code, s.owner, message, sizeof(message)))
		gblNotify(gui, message);
	g3Boxes(&s.save, s.orig);
	memcpy(s.cart, s.orig, sizeof(s.cart));
	for (int b = 0; b < G3_BOXES; ++b)
		g3BoxName(&s.save, b, s.cartNames[b], sizeof(s.cartNames[b]));
	uint8_t party[6][PK3_SIZE];
	s.partyCount = g3Party(&s.save, party);
	s.cartLoaded = true;
	s.cartBox = 0;
	clearMarks();
	s.holding = false;
	FILE* f = fopen(BANK_DIR "/last-code.txt", "w");
	if (f) {
		fprintf(f, "%s %d\n", code, rev);
		fclose(f);
	}
	g3Gather(code, rev, link, gui);
	return true;
}

static bool loadCart(struct GUIParams* gui) {
	struct GBLLink link = {0};
	if (!gblNeedHelper(&link, gui))
		return false;
	struct GBLCart cart;
	bool ok = false;
	if (!gblCart(&link.wire, &cart)) {
		gblNotify(gui, gblLinkError(&link));
		goto done;
	}
	char code[5] = {0};
	memcpy(code, cart.header + 0xAC, 4);
	if (!g3Family(code)) {
		gblNotify(gui, "The Pokemon Bank works with Pokemon Emerald, FireRed and LeafGreen cartridges.");
		goto done;
	}
	const size_t size = gblSaveSize(cart.type);
	uint8_t* data = size ? malloc(size) : NULL;
	if (!data || !gblReadSave(&link.wire, cart.type, data)) {
		gblNotify(gui, data ? gblLinkError(&link) : "This cartridge has no save chip.");
		free(data);
		goto done;
	}
	s.fromFile = false;
	s.saveType = cart.type;
	ok = openSave(data, size, code, cart.header[0xBC], gui, &link);
	free(data);
done:
	gblLinkClose(&link);
	return ok;
}

static bool loadFile(struct GUIParams* gui) {
	static const char* const ext[] = {".sav", ".srm", NULL};
	char path[GBL_PATH];
	if (!gblPickFile(gui, "Open an Emerald, FireRed or LeafGreen save", "sdmc:/", ext, path, sizeof(path)))
		return false;
	size_t size = 0;
	uint8_t* data = gblReadFile(path, &size);
	if (!data || size < G3_SAVE) {
		free(data);
		gblNotify(gui, "That isn't a 128 KB Emerald, FireRed or LeafGreen save.");
		return false;
	}
	// which game: Emerald and FireRed/LeafGreen keep their sectors differently; try both
	static const struct GBLMenuItem games[] = {{"Emerald", NULL}, {"FireRed", NULL}, {"LeafGreen", NULL}};
	struct GBLMenu menu = {.title = "Which game is this save from?", .subtitle = path + 5, .items = games, .count = 3};
	const int g = gblRunMenu(gui, &menu);
	if (g < 0) {
		free(data);
		return false;
	}
	const char* code = g == 0 ? "BPEE" : g == 1 ? "BPRE" : "BPGE";
	s.fromFile = true;
	snprintf(s.filePath, sizeof(s.filePath), "%s", path);
	const bool ok = openSave(data, size, code, 0, gui, NULL);
	free(data);
	return ok;
}

/* ----------------------------------------------------------------------------- saving */
static void commit(struct GUIParams* gui) {
	if (!cartChanged() && !bankChanged()) {
		snprintf(s.note, sizeof(s.note), "Nothing has changed since the last save.");
		return;
	}
	if (!cartChanged()) { // only the bank's own boxes changed
		if (saveBank(&s.bank)) {
			s.origBank = s.bank;
			snprintf(s.note, sizeof(s.note), "Saved. (Only the bank's boxes changed: the cartridge didn't need writing.)");
		} else {
			snprintf(s.note, sizeof(s.note), "Couldn't save the bank on the microSD card.");
		}
		return;
	}
	static uint8_t newSave[G3_SAVE];
	g3WithBoxes(&s.save, s.cart, newSave);
	// the note first: from here on, nothing can be lost
	static uint8_t mons[(BANK_MAX + G3_BOXES) * G3_SLOTS][PK3_SIZE];
	struct Journal j = {.mons = mons};
	snprintf(j.code, sizeof(j.code), "%s", s.code);
	snprintf(j.owner, sizeof(j.owner), "%s", s.owner);
	const int total = collectMoves(mons, &j.deposited);
	j.withdrawn = total - j.deposited;
	gblDrawProgress(gui, "Keeping a note of the change on the microSD card...", 0, 0);
	if (!saveJournal(&j, &s.bank)) {
		snprintf(s.note, sizeof(s.note), "Couldn't save on the microSD card, so nothing was written.");
		return;
	}
	char when[32], backup[GBL_PATH + 96], dir[GBL_PATH];
	stamp(when, sizeof(when));
	snprintf(dir, sizeof(dir), GBL_ROOT "/backups/GBA/Pokemon %s", s.game);
	gblMakeDirs(dir);
	snprintf(backup, sizeof(backup), "%s/%s - before Pokemon Bank - %s.sav", dir, s.game, when);
	if (s.fromFile) {
		size_t size = 0;
		uint8_t* now = gblReadFile(s.filePath, &size);
		const bool same = now && size >= G3_SAVE && !memcmp(now, s.save.raw, G3_SAVE);
		if (!same) {
			free(now);
			clearJournal();
			snprintf(s.note, sizeof(s.note), "The save file changed since it was opened. Nothing was written: open it again.");
			s.locked = true;
			return;
		}
		bool ok = gblWriteFile(backup, now, size);
		if (ok) {
			memcpy(now, newSave, G3_SAVE); // keep anything after the 128 KB (an emulator's clock)
			ok = gblWriteFile(s.filePath, now, size);
		}
		free(now);
		if (!ok) {
			snprintf(s.note, sizeof(s.note), "Couldn't write the save file. The bank wasn't changed; open the bank "
			         "again with this save and it finishes the change.");
			s.locked = true;
			return;
		}
	} else {
		struct GBLLink link = {0};
		uint8_t* now = malloc(G3_SAVE);
		bool ok = now != NULL;
		while (ok && appletMainLoop()) {
			struct GBLCart cart;
			if (gblNeedHelper(&link, gui) && gblCart(&link.wire, &cart) && !memcmp(cart.header + 0xAC, s.code, 4) &&
			    gblSaveSize(cart.type) == G3_SAVE && gblReadSave(&link.wire, cart.type, now))
				break;
			if (gblAsk(gui, "Couldn't check the cartridge. Put the same cartridge in and switch the GBA on holding START + SELECT.",
			           "Try again", "Cancel")) {
				clearJournal();
				snprintf(s.note, sizeof(s.note), "Nothing was saved: the cartridge wasn't checked. Your changes are "
				         "still here; save again when you're ready.");
				free(now);
				gblLinkClose(&link);
				return;
			}
			gblLinkClose(&link);
		}
		if (!ok || memcmp(now, s.save.raw, G3_SAVE)) {
			clearJournal();
			snprintf(s.note, sizeof(s.note), "It's a different cartridge, or the game was saved on it since its boxes "
			         "were opened. Nothing was written. Load the cartridge again to start from its save as it is now.");
			s.locked = true;
			free(now);
			gblLinkClose(&link);
			return;
		}
		if (!gblWriteFile(backup, now, G3_SAVE)) {
			clearJournal();
			snprintf(s.note, sizeof(s.note), "Couldn't keep a copy of the cartridge's save first, so nothing was written.");
			free(now);
			gblLinkClose(&link);
			return;
		}
		bool written = false;
		while (appletMainLoop()) {
			if (gblNeedHelper(&link, gui) && gblWriteSave(&link.wire, s.saveType, newSave) &&
			    gblReadSave(&link.wire, s.saveType, now) && !memcmp(now, newSave, G3_SAVE)) {
				written = true;
				break;
			}
			if (gblAsk(gui, "Couldn't save to the cartridge. Check the cartridge and the cable, then try again.",
			           "Try again", "Stop"))
				break;
			gblLinkClose(&link);
		}
		free(now);
		gblLinkClose(&link);
		if (!written) {
			snprintf(s.note, sizeof(s.note), "The boxes weren't written to the cartridge completely, so the bank wasn't "
			         "changed yet. No Pokemon are lost: open the bank again with this cartridge and it finishes the change.");
			s.locked = true;
			return;
		}
	}
	// the cartridge (or file) has them: now the bank
	if (!saveBank(&s.bank)) {
		snprintf(s.note, sizeof(s.note), "Written, but the bank on the microSD card couldn't be saved. No Pokemon are "
		         "lost: open the bank again with this save and it finishes the change.");
		s.locked = true;
		return;
	}
	clearJournal();
	const char* why;
	g3ParseSave(&s.save, newSave, G3_SAVE, s.code, &why);
	g3Boxes(&s.save, s.orig);
	memcpy(s.cart, s.orig, sizeof(s.cart));
	s.origBank = s.bank;
	snprintf(s.note, sizeof(s.note), "Saved: %d Pokemon went to the bank and %d to the %s, checked after writing.",
	         j.deposited, j.withdrawn, s.fromFile ? "save file" : "cartridge");
}

/* ------------------------------------------------------------------------------ drawing */
enum { CELL = 66, GRID_Y = 196, LEFT_X = 40, RIGHT_X = 470, INFO_X = 902 };

static void drawMon(int x, int y, const uint8_t* raw, bool marked, bool cursorHere, bool held) {
	gblRounded(x, y, CELL - 4, CELL - 4, 8, cursorHere ? GBL_ACCENT_BG : marked ? 0x3A2F5A : GBL_PANEL);
	if (cursorHere)
		gblRounded(x - 2, y - 2, CELL, 3, 1, GBL_ACCENT);
	if (marked)
		gblRounded(x + 2, y + 2, 10, 10, 5, GBL_PURPLE);
	if (!raw)
		return;
	struct Pk3 p;
	pk3Parse(raw, &p);
	static uint32_t icon[32 * 32];
	if (held)
		return;
	if (g3Icon(pk3IconIndex(&p), icon)) {
		gblImage(x - 1, y - 4, icon, 32, 32, 2);
	} else {
		char t[8];
		snprintf(t, sizeof(t), "%d", p.species);
		gblText(x + 8, y + 18, GBL_SMALL, GBL_INK, p.egg ? "Egg" : t);
	}
	if (pk3Shiny(&p))
		gblText(x + CELL - 18, y + 36, GBL_SMALL, GBL_WARN, "*");
	if (p.badEgg)
		gblText(x + 4, y + 36, GBL_SMALL, GBL_BAD, "!");
}

static void drawPanel(bool bank) {
	const int x0 = bank ? RIGHT_X : LEFT_X;
	const int box = bank ? s.bankBox : s.cartBox;
	gblCard(x0 - 10, 150, 6 * CELL + 20, 5 * CELL + 64, GBL_PANEL, s.cursor.bank == bank ? GBL_ACCENT : GBL_EDGE);
	char head[64];
	if (bank)
		snprintf(head, sizeof(head), "<  %s  >   %d/%d", s.bank.boxes[box].name, box + 1, s.bank.count);
	else if (s.cartLoaded)
		snprintf(head, sizeof(head), "<  %s  >   %d/14", s.cartNames[box], box + 1);
	else
		snprintf(head, sizeof(head), "No cartridge loaded");
	gblText(x0, 158, GBL_SMALL, s.cursor.bank == bank ? GBL_ACCENT : GBL_INK, head);
	if (!bank && !s.cartLoaded) {
		gblTextWrap(x0, 230, 6 * CELL, GBL_SMALL, GBL_MUTED, "Choose Load from cartridge or Open a save file from "
		            "the bank's menu (press + then B to leave and come back).", 28);
		return;
	}
	for (int i = 0; i < G3_SLOTS; ++i) {
		struct Ref r = {bank, box, i};
		const int x = x0 + (i % 6) * CELL, y = GRID_Y + (i / 6) * CELL;
		const bool here = s.cursor.bank == bank && s.cursor.slot == i;
		const bool held = s.holding && s.held.bank == bank && s.held.box == box && s.held.slot == i;
		drawMon(x, y, rawAt(r), s.marked[bank][box][i], here, held);
	}
}

static void drawInfo(void) {
	gblCard(INFO_X, 150, 338, 500, GBL_PANEL, GBL_EDGE);
	int y = 162;
	static const char* const modes[] = {"Move", "Move Multi", "Release"};
	char line[128];
	snprintf(line, sizeof(line), "Mode: %s", modes[s.mode]);
	gblText(INFO_X + 18, y, GBL_LABEL, GBL_ACCENT, line);
	y += 40;
	if (s.cartLoaded) {
		snprintf(line, sizeof(line), "%s - %s (%05d)", s.game, s.trainer, s.tid);
		gblText(INFO_X + 18, y, GBL_SMALL, GBL_INK, line);
		y += 28;
	}
	const uint8_t* raw = s.holding ? rawAt(s.held) : rawAt(s.cursor);
	struct Pk3 p;
	if (raw && pk3Parse(raw, &p)) {
		static uint32_t icon[32 * 32];
		if (g3Icon(pk3IconIndex(&p), icon))
			gblImage(INFO_X + 250, y - 6, icon, 32, 32, 2);
		char nick[24];
		g3Text(p.nick, p.nickLen, nick, sizeof(nick));
		const int lv = g3.names ? pk3Level(&p, g3.growth[p.species <= SPECIES_EGG ? p.species : 0]) : 0;
		snprintf(line, sizeof(line), "%s%s", p.badEgg ? "Bad Egg" : p.egg ? "Egg" : nick, pk3Shiny(&p) ? " *" : "");
		gblText(INFO_X + 18, y, GBL_LABEL, pk3Shiny(&p) ? GBL_WARN : GBL_INK, line);
		y += 34;
		if (lv)
			snprintf(line, sizeof(line), "%s  Lv %d", g3SpeciesName(p.species), lv);
		else
			snprintf(line, sizeof(line), "%s", g3SpeciesName(p.species));
		gblText(INFO_X + 18, y, GBL_SMALL, GBL_INK, line);
		y += 26;
		snprintf(line, sizeof(line), "%s  %s", g3NatureNames[p.pid % 25], g3AbilityName(&p));
		gblText(INFO_X + 18, y, GBL_SMALL, GBL_MUTED, line);
		y += 26;
		snprintf(line, sizeof(line), "IV %d/%d/%d/%d/%d/%d", p.ivs[0], p.ivs[1], p.ivs[2], p.ivs[4], p.ivs[5], p.ivs[3]);
		gblText(INFO_X + 18, y, GBL_SMALL, GBL_MUTED, line);
		y += 26;
		if (p.item) {
			snprintf(line, sizeof(line), "Holds %s", g3ItemName(p.item));
			gblText(INFO_X + 18, y, GBL_SMALL, GBL_MUTED, line);
			y += 26;
		}
		gblText(INFO_X + 18, y, GBL_SMALL, GBL_MUTED, "X: full summary");
		y += 32;
	} else {
		y += 8;
	}
	gblFill(INFO_X + 18, y, 300, 1, GBL_EDGE);
	y += 12;
	if (s.note[0])
		y = gblTextWrap(INFO_X + 18, y, 300, GBL_SMALL, GBL_WARN, s.note, 26);
	const int marks = countMarked();
	if (marks) {
		snprintf(line, sizeof(line), "%d marked", marks);
		gblText(INFO_X + 18, y + 6, GBL_SMALL, GBL_PURPLE, line);
	}
}

static void drawBank(void) {
	char sub[96];
	snprintf(sub, sizeof(sub), "%s%s", bankChanged() || cartChanged() ? "Unsaved changes - + saves" : "Pokemon Bank",
	         s.locked ? " (locked: load again)" : "");
	const char* hints = s.mode == MOVE ? "A pick up / put down   L/R box   ZL/ZR both boxes   Y mode   - undo" :
	                    s.mode == MULTI ? "A mark   X move marked here   L/R box   Y mode   - undo" :
	                    "A mark   X release marked   L/R box   Y mode   - undo";
	gblScreen("Pokemon Bank", sub, hints, "B  Back");
	drawPanel(false);
	drawPanel(true);
	drawInfo();
}

static void summary(struct GUIParams* gui, const uint8_t* raw) {
	struct Pk3 p;
	if (!raw || !pk3Parse(raw, &p))
		return;
	static char text[4096];
	char nick[24], ot[16];
	g3Text(p.nick, p.nickLen, nick, sizeof(nick));
	g3Text(p.otName, p.otLen, ot, sizeof(ot));
	const int sp = p.species <= SPECIES_EGG ? p.species : 0;
	const int lv = g3.names ? pk3Level(&p, g3.growth[sp]) : 0;
	const char* gender = "";
	if (g3.names && !p.egg) {
		const int r = g3.gender[sp];
		gender = r == 255 ? "" : r == 254 ? " (F)" : r == 0 ? " (M)" : (p.pid & 0xFF) < (unsigned) r ? " (F)" : " (M)";
	}
	static const char* const balls[] = {"", "Master Ball", "Ultra Ball", "Great Ball", "Poke Ball", "Safari Ball", "Net Ball",
	                                    "Dive Ball", "Nest Ball", "Repeat Ball", "Timer Ball", "Luxury Ball", "Premier Ball"};
	static const char* const gamesMet[] = {"", "Sapphire", "Ruby", "Emerald", "FireRed", "LeafGreen", "", "", "", "", "", "",
	                                       "", "", "", "Colosseum / XD"};
	static const char* const langs[] = {"", "Japanese", "English", "French", "Italian", "German", "", "Spanish"};
	static const char* const hpTypes[] = {"Fighting", "Flying", "Poison", "Ground", "Rock", "Bug", "Ghost", "Steel",
	                                      "Fire", "Water", "Grass", "Electric", "Psychic", "Ice", "Dragon", "Dark"};
	int t = 0, pw = 0;
	for (int i = 0; i < 6; ++i) {
		t |= (p.ivs[i] & 1) << i;
		pw |= ((p.ivs[i] >> 1) & 1) << i;
	}
	const int n = snprintf(text, sizeof(text),
	    "%s%s%s\n%s  #%d%s   Level %d\nNature: %s   Ability: %s\nHeld item: %s\n"
	    "OT: %s (%s)   ID %05u / SID %05u\nMet: %s at level %d, in %s%s\nBall: %s   Language: %s   Friendship: %d\n\n"
	    "IVs  HP %d  Atk %d  Def %d  SpA %d  SpD %d  Spe %d\nEVs  HP %d  Atk %d  Def %d  SpA %d  SpD %d  Spe %d\n"
	    "Hidden Power: %s %d\n\nMoves: %s (%d)  %s (%d)  %s (%d)  %s (%d)\n\nPID %08X   Pokerus: %s   Ribbons: %d%s\n",
	    p.badEgg ? "Bad Egg" : p.egg ? "Egg" : nick, pk3Shiny(&p) ? "  SHINY" : "", gender,
	    g3SpeciesName(p.species), p.species, p.egg ? " (egg)" : "", lv,
	    g3NatureNames[p.pid % 25], g3AbilityName(&p), p.item ? g3ItemName(p.item) : "none",
	    ot, p.otFemale ? "female" : "male", (unsigned) (p.otid & 0xFFFF), (unsigned) (p.otid >> 16),
	    g3PlaceName(p.metPlace), p.metLevel, p.metGame < 16 && gamesMet[p.metGame][0] ? gamesMet[p.metGame] : "another game",
	    p.metLevel == 0 ? " (hatched)" : "",
	    p.ball < 13 && balls[p.ball][0] ? balls[p.ball] : "?", p.lang < 8 && langs[p.lang][0] ? langs[p.lang] : "?", p.friendship,
	    p.ivs[0], p.ivs[1], p.ivs[2], p.ivs[4], p.ivs[5], p.ivs[3], p.evs[0], p.evs[1], p.evs[2], p.evs[4], p.evs[5], p.evs[3],
	    hpTypes[t * 15 / 63], pw * 40 / 63 + 30,
	    g3MoveName(p.moves[0]), p.pp[0], g3MoveName(p.moves[1]), p.pp[1], g3MoveName(p.moves[2]), p.pp[2],
	    g3MoveName(p.moves[3]), p.pp[3], (unsigned) p.pid,
	    p.pokerus ? (p.pokerus & 15 ? "infected" : "cured") : "never", pk3RibbonCount(&p), pk3RibbonCount(&p) ? ":" : "");
	// the ribbons, as PKHeX names them
	size_t o = n > 0 && (size_t) n < sizeof(text) ? (size_t) n : strlen(text);
	static const char* const cats[] = {"Cool", "Beauty", "Cute", "Smart", "Tough"};
	static const char* const ranks[] = {"", " Super", " Hyper", " Master"};
	for (int i = 0; i < 5; ++i) {
		const int won = (p.ribbons >> (3 * i)) & 7;
		for (int r = 0; r < won && r < 4 && o + 32 < sizeof(text); ++r)
			o += snprintf(text + o, sizeof(text) - o, " %s%s,", cats[i], ranks[r]);
	}
	static const char* const others[] = {"Champion", "Winning", "Victory", "Artist", "Effort", "Battle Champion",
	                                     "Regional Champion", "National Champion", "Country", "National", "Earth", "World"};
	for (int i = 0; i < 12 && o + 32 < sizeof(text); ++i)
		if ((p.ribbons >> (15 + i)) & 1)
			o += snprintf(text + o, sizeof(text) - o, " %s,", others[i]);
	if (o && text[o - 1] == ',')
		text[o - 1] = '\0';
	gblShowText(gui, "Summary", text);
}

/* ----------------------------------------------------------------------------- input */
static void turn(bool bank, int by) {
	if (bank) {
		s.bankBox = (s.bankBox + by + s.bank.count) % s.bank.count;
		if (s.cursor.bank)
			s.cursor.box = s.bankBox;
	} else if (s.cartLoaded) {
		s.cartBox = (s.cartBox + by + G3_BOXES) % G3_BOXES;
		if (!s.cursor.bank)
			s.cursor.box = s.cartBox;
	}
}

static void pressA(void) {
	if (s.locked) {
		snprintf(s.note, sizeof(s.note), "Load the cartridge or save again before changing anything.");
		return;
	}
	if (!s.cursor.bank && !s.cartLoaded)
		return;
	s.note[0] = '\0';
	if (s.mode == MOVE) {
		if (!s.holding) {
			if (rawAt(s.cursor)) {
				s.held = s.cursor;
				s.holding = true;
			}
			return;
		}
		if (swapSlots(s.held, s.cursor))
			s.holding = false;
		return;
	}
	if (rawAt(s.cursor))
		s.marked[s.cursor.bank][s.cursor.box][s.cursor.slot] ^= 1;
}

static void bankScreen(struct GUIParams* gui) {
	PadState pad;
	padInitializeDefault(&pad);
	padUpdate(&pad);
	s.cursor = (struct Ref) {!s.cartLoaded, s.cartLoaded ? s.cartBox : s.bankBox, 0};
	u64 repeatAt = 0, heldSince = 0;
	bool dirty = true;
	while (appletMainLoop()) {
		padUpdate(&pad);
		u64 down = padGetButtonsDown(&pad);
		const u64 held = padGetButtons(&pad);
		const u64 now = armTicksToNs(armGetSystemTick()) / 1000000;
		const u64 dirs = HidNpadButton_AnyUp | HidNpadButton_AnyDown | HidNpadButton_AnyLeft | HidNpadButton_AnyRight;
		if (down & dirs) {
			heldSince = now;
			repeatAt = now + 350;
		} else if ((held & dirs) && now > repeatAt && heldSince) {
			down |= held & dirs;
			repeatAt = now + 90;
		}
		if (down)
			dirty = true;
		if (down & HidNpadButton_B) {
			if (s.holding) {
				s.holding = false;
			} else if (countMarked()) {
				clearMarks();
			} else if (!(bankChanged() || cartChanged()) ||
			           gblConfirm(gui, "Leave without saving? The changes you made are dropped.")) {
				memcpy(s.cart, s.orig, sizeof(s.cart));
				s.bank = s.origBank;
				if (s.bankBox >= s.bank.count)
					s.bankBox = 0;
				break;
			}
		}
		if (down & HidNpadButton_AnyUp)
			s.cursor.slot = (s.cursor.slot + 24) % 30;
		if (down & HidNpadButton_AnyDown)
			s.cursor.slot = (s.cursor.slot + 6) % 30;
		if (down & HidNpadButton_AnyLeft) {
			if (s.cursor.slot % 6)
				--s.cursor.slot;
			else if (s.cursor.bank && s.cartLoaded) {
				s.cursor.bank = false;
				s.cursor.box = s.cartBox;
				s.cursor.slot += 5;
			}
		}
		if (down & HidNpadButton_AnyRight) {
			if (s.cursor.slot % 6 != 5)
				++s.cursor.slot;
			else if (!s.cursor.bank) {
				s.cursor.bank = true;
				s.cursor.box = s.bankBox;
				s.cursor.slot -= 5;
			}
		}
		if (down & HidNpadButton_L)
			turn(s.cursor.bank, -1);
		if (down & HidNpadButton_R)
			turn(s.cursor.bank, 1);
		if (down & HidNpadButton_ZL) { // both sides together: the boxes line up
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
			clearMarks();
			s.note[0] = '\0';
		}
		if (down & HidNpadButton_A)
			pressA();
		if (down & HidNpadButton_X) {
			if (s.mode == MOVE) {
				summary(gui, rawAt(s.cursor));
			} else if (s.mode == MULTI && !s.locked) {
				struct Ref to = s.cursor;
				moveMarked(to);
			} else if (s.mode == RELEASE && !s.locked && countMarked()) {
				char q[96];
				snprintf(q, sizeof(q), "Release %d Pokemon? Undo (-) brings them back until you save.", countMarked());
				if (gblConfirm(gui, q))
					snprintf(s.note, sizeof(s.note), "Released %d Pokemon.", releaseMarked());
			}
		}
		if (down & HidNpadButton_Minus) {
			if ((bankChanged() || cartChanged()) && gblConfirm(gui, "Undo every change since the last save?")) {
				memcpy(s.cart, s.orig, sizeof(s.cart));
				s.bank = s.origBank;
				if (s.bankBox >= s.bank.count)
					s.bankBox = s.bank.count - 1;
				if (s.cursor.bank)
					s.cursor.box = s.bankBox;
				clearMarks();
				s.holding = false;
				snprintf(s.note, sizeof(s.note), "Back as it was at the last save.");
			}
		}
		if (down & HidNpadButton_Plus) {
			s.holding = false;
			commit(gui);
		}
		if (dirty) {
			drawBank();
			dirty = false;
		}
		gblPresent(gui);
	}
}

void gblBankMenu(struct GUIParams* gui) {
	static const struct GBLMenuItem items[] = {
		{"Open the bank", "Look through and tidy the bank (no cartridge needed)"},
		{"Load from cartridge", "Emerald, FireRed or LeafGreen in the GBA"},
		{"Open a save file", "A .sav from a flash cart's SD card or an emulator"},
	};
	gblMakeDirs(BANK_DIR);
	int skipped = 0;
	memset(&s, 0, sizeof(s));
	if (!loadBank(&s.bank, &skipped)) {
		gblNotify(gui, "Couldn't read the Pokemon Bank's folders on the microSD card.");
		return;
	}
	s.origBank = s.bank;
	if (skipped)
		snprintf(s.note, sizeof(s.note), "%d file(s) in the bank's folders couldn't be used.", skipped);
	// names and icons kept from before (the last game read)
	FILE* f = fopen(BANK_DIR "/last-code.txt", "r");
	if (f) {
		char code[8] = "";
		int rev = 0;
		if (fscanf(f, "%7s %d", code, &rev) >= 1)
			g3Gather(code, rev, NULL, NULL);
		fclose(f);
	}
	struct GBLMenu menu = {.title = "Pokemon Bank", .subtitle = "Emerald, FireRed, LeafGreen", .items = items, .count = 3,
	                       .hint = "In the boxes: A picks up and puts down, L/R turn the box, ZL/ZR turn both sides, "
	                               "Y changes mode (Move, Move Multi, Release), X shows a summary, + saves, - undoes. "
	                               "Saving writes the cartridge first, checks it, then the bank."};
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
