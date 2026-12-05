/* SPDX-License-Identifier: GPL-3.0-only
 * Generation 3 Pokemon for the Pokemon Bank (see gblink-g3.h).
 */
#include "gblink-g3.h"
#include "gblink-app.h"
#include "gblink-store.h"
#include "gblink-ui.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

bool gblG3Tables(const char* key, uint32_t out[6]);
const char* gblCharset(uint8_t c);

#define BANK_DIR GBL_ROOT "/Pokemon Bank"
struct G3Data g3;

static uint16_t le16(const uint8_t* b) { return b[0] | b[1] << 8; }
static uint32_t le32(const uint8_t* b) { return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t) b[3] << 24; }
static void put16(uint8_t* b, uint16_t v) {
	b[0] = v;
	b[1] = v >> 8;
}
static void put32(uint8_t* b, uint32_t v) {
	for (int i = 0; i < 4; ++i)
		b[i] = v >> (8 * i);
}

/* --------------------------------------------------------------------------- text */
static char fold(unsigned char c) {
	static const char* const from = "\xC0\xC1\xC2\xC4\xC7\xC8\xC9\xCA\xCB\xCC\xCD\xCE\xCF\xD1\xD2\xD3\xD4\xD6\xD9\xDA\xDB\xDC"
	                                 "\xE0\xE1\xE2\xE4\xE7\xE8\xE9\xEA\xEB\xEC\xED\xEE\xEF\xF1\xF2\xF3\xF4\xF6\xF9\xFA\xFB\xFC";
	static const char* const to = "AAAACEEEEIIIINOOOOUUUUaaaaceeeeiiiinoooouuuu";
	const char* p = strchr(from, c);
	if (p && c)
		return to[p - from];
	return c < 0x80 ? c : '?';
}

void g3Text(const uint8_t* b, int n, char* out, size_t size) {
	size_t o = 0;
	for (int i = 0; i < n && b[i] != 0xFF; ++i) {
		const char* s = gblCharset(b[i]);
		if (!s)
			s = "?";
		for (; *s && o + 1 < size; ++s) {
			const unsigned char c = *s;
			if (c == 0xDF && o + 2 < size) { // sharp s
				out[o++] = 's';
				out[o++] = 's';
			} else {
				out[o++] = fold(c);
			}
		}
	}
	while (o && out[o - 1] == ' ')
		--o;
	out[o] = '\0';
}

static int nameLen(const uint8_t* e, int n) {
	for (int i = 0; i < n; ++i) {
		if (e[i] == 0xFF)
			return i;
		if (!gblCharset(e[i]))
			return -1;
	}
	return -1;
}

/* -------------------------------------------------------------------------- .pk3 */
static const uint8_t ORDER[24][4] = {
	{0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 1, 3}, {0, 3, 1, 2}, {0, 2, 3, 1}, {0, 3, 2, 1},
	{1, 0, 2, 3}, {1, 0, 3, 2}, {2, 0, 1, 3}, {3, 0, 1, 2}, {2, 0, 3, 1}, {3, 0, 2, 1},
	{1, 2, 0, 3}, {1, 3, 0, 2}, {2, 1, 0, 3}, {3, 1, 0, 2}, {2, 3, 0, 1}, {3, 2, 0, 1},
	{1, 2, 3, 0}, {1, 3, 2, 0}, {2, 1, 3, 0}, {3, 1, 2, 0}, {2, 3, 1, 0}, {3, 2, 1, 0},
};

bool pk3Empty(const uint8_t* b) {
	for (int i = 0; i < PK3_SIZE; ++i)
		if (b[i])
			return false;
	return true;
}

bool pk3Parse(const uint8_t* b, struct Pk3* p) {
	memset(p, 0, sizeof(*p));
	if (pk3Empty(b))
		return false;
	memcpy(p->raw, b, PK3_SIZE);
	p->pid = le32(b);
	p->otid = le32(b + 4);
	for (p->nickLen = 0; p->nickLen < 10 && b[8 + p->nickLen] != 0xFF; ++p->nickLen)
		p->nick[p->nickLen] = b[8 + p->nickLen];
	p->lang = b[18];
	const uint8_t flags = b[19];
	for (p->otLen = 0; p->otLen < 7 && b[20 + p->otLen] != 0xFF; ++p->otLen)
		p->otName[p->otLen] = b[20 + p->otLen];
	p->markings = b[27];
	const uint32_t key = p->pid ^ p->otid;
	uint8_t dec[48];
	uint16_t sum = 0;
	for (int i = 0; i < 12; ++i) {
		const uint32_t w = le32(b + 32 + 4 * i) ^ key;
		put32(dec + 4 * i, w);
		sum += (uint16_t) w + (uint16_t) (w >> 16);
	}
	p->badEgg = sum != le16(b + 28) || (flags & 1);
	const uint8_t* o = ORDER[p->pid % 24];
	const uint8_t *g = dec + 12 * o[0], *a = dec + 12 * o[1], *e = dec + 12 * o[2], *m = dec + 12 * o[3];
	p->species = le16(g);
	p->item = le16(g + 2);
	p->exp = le32(g + 4);
	p->ppUps = g[8];
	p->friendship = g[9];
	for (int i = 0; i < 4; ++i) {
		p->moves[i] = le16(a + 2 * i);
		p->pp[i] = a[8 + i];
	}
	for (int i = 0; i < 6; ++i)
		p->evs[i] = e[i];
	p->pokerus = m[0];
	p->metPlace = m[1];
	const uint16_t originInfo = le16(m + 2);
	p->metLevel = originInfo & 0x7F;
	p->metGame = (originInfo >> 7) & 0xF;
	p->ball = (originInfo >> 11) & 0xF;
	p->otFemale = originInfo >> 15;
	const uint32_t iv = le32(m + 4);
	for (int i = 0; i < 6; ++i)
		p->ivs[i] = (iv >> (5 * i)) & 31;
	p->egg = (iv >> 30) & 1;
	p->ability = iv >> 31;
	p->ribbons = le32(m + 8);
	return true;
}

bool pk3Shiny(const struct Pk3* p) {
	return ((p->otid >> 16) ^ (p->otid & 0xFFFF) ^ (p->pid >> 16) ^ (p->pid & 0xFFFF)) < 8;
}

bool pk3Valid(const struct Pk3* p) { return !p->badEgg && p->species >= 1 && p->species <= SPECIES_MAX; }

int pk3IconIndex(const struct Pk3* p) {
	if (p->egg)
		return SPECIES_EGG;
	if (p->species == SPECIES_UNOWN) {
		const uint32_t v = p->pid;
		const int form = (((v >> 24) & 3) << 6 | ((v >> 16) & 3) << 4 | ((v >> 8) & 3) << 2 | (v & 3)) % 28;
		if (form)
			return SPECIES_EGG + form;
	}
	return p->species >= 0 && p->species < ICON_COUNT ? p->species : 0;
}

uint64_t pk3Identity(const struct Pk3* p) { return (uint64_t) p->pid << 32 | p->otid; }

static int expFor(int rate, int n) {
	switch (rate) {
	case 1:
		if (n <= 50)
			return (100 - n) * n * n * n / 50;
		if (n <= 68)
			return (150 - n) * n * n * n / 100;
		if (n <= 98)
			return (1911 - 10 * n) / 3 * n * n * n / 500;
		return (160 - n) * n * n * n / 100;
	case 2:
		if (n <= 15)
			return (24 + (n + 1) / 3) * n * n * n / 50;
		if (n <= 36)
			return (14 + n) * n * n * n / 50;
		return (32 + n / 2) * n * n * n / 50;
	case 3:
		return 6 * n * n * n / 5 - 15 * n * n + 100 * n - 140;
	case 4:
		return 4 * n * n * n / 5;
	case 5:
		return 5 * n * n * n / 4;
	}
	return n * n * n;
}

int pk3Level(const struct Pk3* p, int rate) {
	int lv = 1;
	for (int n = 2; n <= 100; ++n) {
		if ((int64_t) p->exp >= expFor(rate, n))
			lv = n;
		else
			break;
	}
	return lv;
}

int pk3RibbonCount(const struct Pk3* p) {
	int n = 0;
	for (int i = 0; i < 5; ++i)
		n += (p->ribbons >> (3 * i)) & 7;
	for (int bit = 15; bit < 27; ++bit)
		n += (p->ribbons >> bit) & 1;
	return n;
}

void pk3ToFile(const uint8_t* raw, uint8_t out[PK3_SIZE]) {
	struct Pk3 p;
	if (!pk3Parse(raw, &p) || p.badEgg) {
		memcpy(out, raw, PK3_SIZE);
		return;
	}
	memcpy(out, raw, 32);
	const uint32_t key = p.pid ^ p.otid;
	uint8_t dec[48];
	for (int i = 0; i < 12; ++i)
		put32(dec + 4 * i, le32(raw + 32 + 4 * i) ^ key);
	const uint8_t* o = ORDER[p.pid % 24];
	for (int blk = 0; blk < 4; ++blk)
		memcpy(out + 32 + 12 * blk, dec + 12 * o[blk], 12);
}

bool pk3FromFile(const uint8_t* data, size_t size, uint8_t out[PK3_SIZE]) {
	if (size != PK3_SIZE && size != 100)
		return false;
	memcpy(out, data, PK3_SIZE);
	uint16_t sum = 0;
	for (int i = 0; i < 24; ++i)
		sum += le16(out + 32 + 2 * i);
	if (sum != le16(out + 28))
		return true; // not decrypted: as the games keep it
	const uint32_t pid = le32(out), otid = le32(out + 4);
	if (!pid && !otid && !sum)
		return false;
	const uint8_t* o = ORDER[pid % 24];
	uint8_t shuffled[48];
	for (int blk = 0; blk < 4; ++blk)
		memcpy(shuffled + 12 * o[blk], out + 32 + 12 * blk, 12);
	const uint32_t key = pid ^ otid;
	for (int i = 0; i < 12; ++i)
		put32(out + 32 + 4 * i, le32(shuffled + 4 * i) ^ key);
	return true;
}

const char* const g3NatureNames[25] = {"Hardy", "Lonely", "Brave", "Adamant", "Naughty", "Bold", "Docile", "Relaxed",
	"Impish", "Lax", "Timid", "Hasty", "Serious", "Jolly", "Naive", "Modest", "Mild", "Quiet", "Bashful",
	"Rash", "Calm", "Gentle", "Sassy", "Careful", "Quirky"};

/* ---------------------------------------------------------------------------- the save */
enum { SECTOR = 0x1000, SECTOR_DATA = 0xF80, SECTORS = 14, SLOT = SECTORS * SECTOR, SIGNATURE = 0x08012025,
       STORAGE_SIZE = 8 * SECTOR_DATA + 0x7D0, STORAGE_BOXES = 4, STORAGE_NAMES = 4 + 14 * 30 * PK3_SIZE };
static const int sizesE[SECTORS] = {0xF2C, 0xF80, 0xF80, 0xF80, 0xF08, 0xF80, 0xF80, 0xF80, 0xF80, 0xF80, 0xF80, 0xF80, 0xF80, 0x7D0};
static const int sizesF[SECTORS] = {0xF24, 0xF80, 0xF80, 0xF80, 0xEE8, 0xF80, 0xF80, 0xF80, 0xF80, 0xF80, 0xF80, 0xF80, 0xF80, 0x7D0};

bool g3Family(const char* code) {
	return code && strlen(code) == 4 && (!strncmp(code, "BPE", 3) || !strncmp(code, "BPR", 3) || !strncmp(code, "BPG", 3));
}

static uint16_t checksum(const uint8_t* b, int n) {
	uint32_t sum = 0;
	for (int i = 0; i + 4 <= n; i += 4)
		sum += le32(b + i);
	return (uint16_t) (sum >> 16) + (uint16_t) sum;
}

static bool readSlot(struct G3Save* s, int n, uint32_t* counter, int where[SECTORS]) {
	const int* sizes = s->frlg ? sizesF : sizesE;
	int seen = 0;
	for (int i = 0; i < SECTORS; ++i) {
		const int off = n * SLOT + i * SECTOR;
		const uint8_t* sec = s->raw + off;
		const int id = le16(sec + 0xFF4);
		if (le32(sec + 0xFF8) != SIGNATURE || id >= SECTORS || (seen & (1 << id)))
			return false;
		if (checksum(sec, sizes[id]) != le16(sec + 0xFF6))
			return false;
		seen |= 1 << id;
		where[id] = off;
		*counter = le32(sec + 0xFFC);
	}
	return true;
}

bool g3ParseSave(struct G3Save* s, const uint8_t* raw, size_t size, const char* code, const char** why) {
	if (!g3Family(code)) {
		*why = "The Pokemon Bank works with Pokemon Emerald, FireRed and LeafGreen.";
		return false;
	}
	if (size < 2 * SLOT) {
		*why = "The save is too small for this game.";
		return false;
	}
	memset(s, 0, sizeof(*s));
	memcpy(s->raw, raw, size < G3_SAVE ? size : G3_SAVE);
	s->frlg = code[2] != 'E';
	uint32_t c0 = 0, c1 = 0;
	int w0[SECTORS], w1[SECTORS];
	const bool ok0 = readSlot(s, 0, &c0, w0), ok1 = readSlot(s, 1, &c1, w1);
	if (ok0 && ok1) {
		const bool second = (c0 == 0xFFFFFFFF && c1 == 0) || (c1 > c0 && !(c1 == 0xFFFFFFFF && c0 == 0));
		s->slot = second;
		s->counter = second ? c1 : c0;
		memcpy(s->sector, second ? w1 : w0, sizeof(s->sector));
	} else if (ok0 || ok1) {
		s->slot = ok1;
		s->counter = ok1 ? c1 : c0;
		memcpy(s->sector, ok1 ? w1 : w0, sizeof(s->sector));
	} else {
		*why = "There's no good save on it (a new game, a damaged save, or a ROM hack's save laid out differently).";
		return false;
	}
	return true;
}

static void storage(const struct G3Save* s, uint8_t* out) {
	size_t o = 0;
	for (int id = 5; id < SECTORS; ++id) {
		const int n = id == 13 ? STORAGE_SIZE - 8 * SECTOR_DATA : SECTOR_DATA;
		memcpy(out + o, s->raw + s->sector[id], n);
		o += n;
	}
}

void g3Boxes(const struct G3Save* s, uint8_t boxes[G3_BOXES][G3_SLOTS][PK3_SIZE]) {
	static uint8_t st[STORAGE_SIZE];
	storage(s, st);
	for (int b = 0; b < G3_BOXES; ++b)
		for (int i = 0; i < G3_SLOTS; ++i)
			memcpy(boxes[b][i], st + STORAGE_BOXES + (b * G3_SLOTS + i) * PK3_SIZE, PK3_SIZE);
}

void g3BoxName(const struct G3Save* s, int box, char* out, size_t size) {
	static uint8_t st[STORAGE_SIZE];
	storage(s, st);
	g3Text(st + STORAGE_NAMES + box * 9, 9, out, size);
	if (!out[0])
		snprintf(out, size, "BOX %d", box + 1);
}

static const uint8_t* sb1Part(const struct G3Save* s, int offset, int* id) {
	const int* sizes = s->frlg ? sizesF : sizesE;
	for (*id = 1; *id <= 4; ++*id) {
		if (offset < sizes[*id])
			return s->raw + s->sector[*id] + offset;
		offset -= sizes[*id];
	}
	return NULL;
}

int g3Party(const struct G3Save* s, uint8_t party[6][PK3_SIZE]) {
	const int base = s->frlg ? 0x34 : 0x234;
	int id;
	const uint8_t* p = sb1Part(s, base, &id);
	if (!p)
		return 0;
	int n = le32(p);
	n = n > 6 ? 6 : n < 0 ? 0 : n;
	for (int i = 0; i < n; ++i) {
		for (int k = 0; k < PK3_SIZE; ++k) {
			int sid;
			const uint8_t* b = sb1Part(s, base + 4 + 100 * i + k, &sid);
			party[i][k] = b ? *b : 0;
		}
	}
	return n;
}

void g3Trainer(const struct G3Save* s, char* name, size_t size, int* tid, int* sid) {
	const uint8_t* sb2 = s->raw + s->sector[0];
	g3Text(sb2, 7, name, size);
	*tid = le16(sb2 + 0x0A);
	*sid = le16(sb2 + 0x0C);
}

void g3Owner(const struct G3Save* s, char* out, size_t size) {
	char name[16];
	int tid, sid;
	g3Trainer(s, name, sizeof(name), &tid, &sid);
	snprintf(out, size, "%s|%05d|%05d", name, tid, sid);
}

void g3WithBoxes(const struct G3Save* s, uint8_t boxes[G3_BOXES][G3_SLOTS][PK3_SIZE], uint8_t* out) {
	static uint8_t st[STORAGE_SIZE];
	storage(s, st);
	for (int b = 0; b < G3_BOXES; ++b)
		for (int i = 0; i < G3_SLOTS; ++i)
			memcpy(st + STORAGE_BOXES + (b * G3_SLOTS + i) * PK3_SIZE, boxes[b][i], PK3_SIZE);
	const int* sizes = s->frlg ? sizesF : sizesE;
	memcpy(out, s->raw, G3_SAVE);
	const int other = 1 - s->slot;
	for (int i = 0; i < SECTORS; ++i) { // the same order of sectors as the slot in use
		const int from = s->slot * SLOT + i * SECTOR, to = other * SLOT + i * SECTOR;
		memcpy(out + to, s->raw + from, SECTOR);
		uint8_t* sec = out + to;
		const int id = le16(sec + 0xFF4);
		if (id >= 5)
			memcpy(sec, st + (id - 5) * SECTOR_DATA, sizes[id]);
		put16(sec + 0xFF6, checksum(sec, sizes[id]));
		put32(sec + 0xFFC, s->counter + 1);
	}
}

/* ------------------------------------------------------------------ names and icons */
static char** itemNames;
static int itemCount;
static char** placeNames;
static int placeCount;

static char** loadList(const char* asset, int* count) {
	size_t size = 0;
	uint8_t* text = gblLoadAsset(asset, &size);
	if (!text)
		return NULL;
	int lines = 1;
	for (size_t i = 0; i < size; ++i)
		lines += text[i] == '\n';
	char** list = calloc(lines + 1, sizeof(char*));
	char* buf = malloc(size + 1);
	if (!list || !buf) {
		free(list);
		free(buf);
		free(text);
		return NULL;
	}
	// copy, folding the UTF-8 e-acute of "Poke" to a plain e
	size_t o = 0;
	for (size_t i = 0; i < size; ++i) {
		if (text[i] == 0xC3 && i + 1 < size && text[i + 1] == 0xA9) {
			buf[o++] = 'e';
			++i;
		} else if (text[i] != '\r') {
			buf[o++] = text[i];
		}
	}
	buf[o] = '\0';
	free(text);
	int n = 0;
	for (char* p = buf; *p || n == 0;) {
		list[n++] = p;
		char* nl = strchr(p, '\n');
		if (!nl)
			break;
		*nl = '\0';
		p = nl + 1;
		if (!*p)
			break;
	}
	*count = n;
	return list;
}

const char* g3SpeciesName(int s) {
	static char buf[16];
	if (g3.names && s >= 0 && s <= SPECIES_EGG && g3.species[s][0])
		return g3.species[s];
	snprintf(buf, sizeof(buf), "#%d", s);
	return buf;
}

const char* g3MoveName(int m) {
	static char buf[4][16];
	static int which;
	if (!m)
		return "";
	if (g3.haveMoves && m < 355 && g3.moves[m][0])
		return g3.moves[m];
	char* b = buf[which++ & 3];
	snprintf(b, 16, "Move %d", m);
	return b;
}

const char* g3ItemName(int i) {
	static char buf[16];
	if (!i)
		return "";
	if (!itemNames)
		itemNames = loadList("gen3/items_g3_en.txt", &itemCount);
	if (itemNames && i < itemCount && itemNames[i][0] && strcmp(itemNames[i], "???"))
		return itemNames[i];
	snprintf(buf, sizeof(buf), "Item %d", i);
	return buf;
}

const char* g3PlaceName(int m) {
	static char buf[16];
	if (m == 0xFD)
		return "Gift Egg";
	if (m == 0xFE)
		return "In-game Trade";
	if (m == 0xFF)
		return "Fateful Encounter";
	if (!placeNames)
		placeNames = loadList("gen3/places_en.txt", &placeCount);
	if (placeNames && m >= 0 && m < placeCount)
		return placeNames[m];
	snprintf(buf, sizeof(buf), "place %d", m);
	return buf;
}

const char* g3AbilityName(const struct Pk3* p) {
	if (!g3.names || p->species < 0 || p->species > SPECIES_EGG)
		return "";
	int a = g3.abil[p->species][p->ability && g3.abil[p->species][1] ? 1 : 0];
	return a < 78 ? g3.abilities[a] : "";
}

bool g3Icon(int index, uint32_t out[32 * 32]) {
	if (!g3.icons || index < 0 || index >= ICON_COUNT)
		return false;
	const uint8_t* t = g3.iconTiles + index * ICON_BYTES;
	const uint8_t* pal = g3.iconPals + 32 * (g3.iconPalIdx[index] % 6);
	for (int y = 0; y < 32; ++y)
		for (int x = 0; x < 32; ++x) {
			const uint8_t b = t[((y >> 3) * 4 + (x >> 3)) * 32 + (y & 7) * 4 + ((x & 7) >> 1)];
			const int c = x & 1 ? b >> 4 : b & 15;
			if (!c) {
				out[y * 32 + x] = 0;
				continue;
			}
			const uint16_t v = le16(pal + 2 * c);
			const int r = (v & 31) * 255 / 31, g = ((v >> 5) & 31) * 255 / 31, bl = ((v >> 10) & 31) * 255 / 31;
			out[y * 32 + x] = 0xFF000000u | r << 16 | g << 8 | bl;
		}
	return true;
}

/* where the bytes come from: a ROM file, or the cartridge */
struct Reader {
	FILE* file;
	struct GBLLink* link;
	struct GUIParams* gui;
	uint8_t* pages[64];
	uint32_t pageAt[64];
	int npages;
	bool failed;
};

static bool readRom(struct Reader* r, uint32_t addr, uint8_t* out, size_t n) {
	if (addr < 0x08000000 || addr + n > 0x0A000000)
		return false;
	uint32_t off = addr - 0x08000000;
	if (r->file) {
		return fseek(r->file, off, SEEK_SET) == 0 && fread(out, 1, n, r->file) == n;
	}
	if (!r->link || r->failed)
		return false;
	while (n) {
		const uint32_t page = off / 0x8000;
		uint8_t* data = NULL;
		for (int i = 0; i < r->npages; ++i)
			if (r->pageAt[i] == page)
				data = r->pages[i];
		if (!data) {
			const int slot = r->npages < 64 ? r->npages++ : (int) (page % 64);
			if (!r->pages[slot])
				r->pages[slot] = malloc(0x8000);
			if (!r->pages[slot] || !gblReadRomChunk(&r->link->wire, page * 0x8000, 0x8000, r->pages[slot])) {
				r->failed = true;
				return false;
			}
			r->pageAt[slot] = page;
			data = r->pages[slot];
			if (r->gui) {
				char label[96];
				snprintf(label, sizeof(label), "Reading Pokemon names and box icons from the cartridge (%d)", r->npages);
				gblDrawProgress(r->gui, label, 0, 0);
			}
		}
		const uint32_t in = off % 0x8000;
		const size_t take = n < 0x8000 - in ? n : 0x8000 - in;
		memcpy(out, data + in, take);
		out += take;
		off += take;
		n -= take;
	}
	return true;
}

static void freeReader(struct Reader* r) {
	if (r->file)
		fclose(r->file);
	for (int i = 0; i < 64; ++i)
		free(r->pages[i]);
}

static bool readNames(struct Reader* r, const uint32_t t[6]) {
	static uint8_t buf[0x6000];
	const int count = SPECIES_EGG + 1;
	if (!readRom(r, t[0], buf, 11 * count))
		return false;
	for (int s = 0; s < count; ++s)
		g3Text(buf + 11 * s, 11, g3.species[s], sizeof(g3.species[s]));
	if (strcmp(g3.species[1], "BULBASAUR") && strcmp(g3.species[1], "BISASAM"))
		return false;
	if (!readRom(r, t[1], buf, 28 * count))
		return false;
	for (int s = 0; s < count; ++s) {
		const uint8_t* e = buf + 28 * s;
		g3.growth[s] = e[19];
		g3.gender[s] = e[16];
		g3.abil[s][0] = e[22];
		g3.abil[s][1] = e[23];
		memcpy(g3.base[s], e, 6);
	}
	if (!readRom(r, t[2], buf, 13 * 78))
		return false;
	for (int a = 0; a < 78; ++a)
		g3Text(buf + 13 * a, 13, g3.abilities[a], sizeof(g3.abilities[a]));
	// the move names follow the species' names: 355 of 13 bytes, the first one short ("-")
	g3.haveMoves = false;
	if (readRom(r, t[0] + 11 * count, buf, sizeof(buf))) {
		for (size_t p = 0; p + 13 * 355 <= sizeof(buf) && !g3.haveMoves; ++p) {
			const int n = nameLen(buf + p, 13);
			if (n < 1 || n > 2)
				continue;
			bool ok = true;
			for (int i = 1; i < 355 && ok; ++i)
				ok = nameLen(buf + p + 13 * i, 13) >= 2;
			if (ok) {
				for (int i = 1; i < 355; ++i)
					g3Text(buf + p + 13 * i, 13, g3.moves[i], sizeof(g3.moves[i]));
				g3.haveMoves = true;
			}
		}
	}
	return true;
}

static bool readIcons(struct Reader* r, const uint32_t t[6]) {
	uint8_t ptrs[4 * ICON_COUNT];
	if (!readRom(r, t[3], ptrs, sizeof(ptrs)))
		return false;
	for (int i = 0; i < ICON_COUNT; ++i) {
		const uint32_t p = le32(ptrs + 4 * i);
		if (!readRom(r, p, g3.iconTiles + i * ICON_BYTES, ICON_BYTES))
			return false;
	}
	if (!readRom(r, t[4], g3.iconPalIdx, ICON_COUNT))
		return false;
	uint8_t table[48];
	if (!readRom(r, t[5], table, sizeof(table)))
		return false;
	for (int i = 0; i < 6; ++i)
		if (!readRom(r, le32(table + 8 * i), g3.iconPals + 32 * i, 32))
			return false;
	for (int i = 0; i < ICON_COUNT; ++i)
		if (g3.iconPalIdx[i] > 5)
			return false;
	return true;
}

/* the cache: names-<code>.bin and icons.bin in the bank's folder */
static const size_t namesStart = offsetof(struct G3Data, species);
static const size_t namesEnd = offsetof(struct G3Data, iconTiles);

static bool loadNames(const char* code) {
	char path[GBL_PATH];
	snprintf(path, sizeof(path), BANK_DIR "/names-%s.bin", code);
	size_t size = 0;
	uint8_t* data = gblReadFile(path, &size);
	const bool ok = data && size == namesEnd - namesStart + 4 && !memcmp(data, "GBN2", 4);
	if (ok)
		memcpy((uint8_t*) &g3 + namesStart, data + 4, namesEnd - namesStart);
	free(data);
	return ok;
}

static void saveNames(const char* code) {
	char path[GBL_PATH];
	snprintf(path, sizeof(path), BANK_DIR "/names-%s.bin", code);
	const size_t n = namesEnd - namesStart;
	uint8_t* data = malloc(n + 4);
	if (!data)
		return;
	memcpy(data, "GBN2", 4);
	memcpy(data + 4, (uint8_t*) &g3 + namesStart, n);
	gblWriteFile(path, data, n + 4);
	free(data);
}

static bool loadIcons(void) {
	size_t size = 0;
	uint8_t* data = gblReadFile(BANK_DIR "/icons.bin", &size);
	const size_t n = sizeof(g3.iconTiles) + sizeof(g3.iconPalIdx) + sizeof(g3.iconPals);
	const bool ok = data && size == n;
	if (ok) {
		memcpy(g3.iconTiles, data, sizeof(g3.iconTiles));
		memcpy(g3.iconPalIdx, data + sizeof(g3.iconTiles), sizeof(g3.iconPalIdx));
		memcpy(g3.iconPals, data + sizeof(g3.iconTiles) + sizeof(g3.iconPalIdx), sizeof(g3.iconPals));
	}
	free(data);
	return ok;
}

static void saveIcons(void) {
	const size_t n = sizeof(g3.iconTiles) + sizeof(g3.iconPalIdx) + sizeof(g3.iconPals);
	uint8_t* data = malloc(n);
	if (!data)
		return;
	memcpy(data, g3.iconTiles, sizeof(g3.iconTiles));
	memcpy(data + sizeof(g3.iconTiles), g3.iconPalIdx, sizeof(g3.iconPalIdx));
	memcpy(data + sizeof(g3.iconTiles) + sizeof(g3.iconPalIdx), g3.iconPals, sizeof(g3.iconPals));
	gblWriteFile(BANK_DIR "/icons.bin", data, n);
	free(data);
}

/* a ROM of this game (or any of the family, for the icons) on the microSD card */
static int findRoms(const char* dir, int depth, char found[][GBL_PATH], char codes[][8], int max, int n) {
	if (depth > 3 || n >= max)
		return n;
	DIR* d = opendir(dir);
	if (!d)
		return n;
	struct dirent* e;
	while ((e = readdir(d)) && n < max) {
		if (e->d_name[0] == '.' || !strcasecmp(e->d_name, "Nintendo") || !strcasecmp(e->d_name, "atmosphere") ||
		    !strcasecmp(e->d_name, "emummc") || !strcasecmp(e->d_name, "Pokemon Bank") || !strcasecmp(e->d_name, "sessions"))
			continue;
		char path[GBL_PATH];
		snprintf(path, sizeof(path), "%s%s%s", dir, dir[strlen(dir) - 1] == '/' ? "" : "/", e->d_name);
		if (e->d_type == DT_DIR) {
			n = findRoms(path, depth + 1, found, codes, max, n);
			continue;
		}
		const char* dot = strrchr(e->d_name, '.');
		if (!dot || strcasecmp(dot, ".gba"))
			continue;
		FILE* f = fopen(path, "rb");
		uint8_t h[0xC0];
		if (f && fread(h, 1, sizeof(h), f) == sizeof(h)) {
			char code[5] = {h[0xAC], h[0xAD], h[0xAE], h[0xAF], 0};
			if (g3Family(code)) {
				snprintf(found[n], GBL_PATH, "%s", path);
				snprintf(codes[n], 8, "%s%d", code, h[0xBC]);
				++n;
			}
		}
		if (f)
			fclose(f);
	}
	closedir(d);
	return n;
}

void g3Gather(const char* code, int rev, struct GBLLink* link, struct GUIParams* gui) {
	gblMakeDirs(BANK_DIR);
	if (strcmp(g3.code, code)) {
		g3.names = false;
		snprintf(g3.code, sizeof(g3.code), "%s", code);
	}
	if (!g3.names && code[0])
		g3.names = loadNames(code);
	if (!g3.icons)
		g3.icons = loadIcons();
	if (g3.names && g3.icons)
		return;
	char key[8];
	snprintf(key, sizeof(key), "%s%d", code, rev);
	// a ROM on the microSD card
	if (gui)
		gblDrawProgress(gui, "Looking for the game's ROM on the microSD card (for names and box icons)", 0, 0);
	static char found[16][GBL_PATH];
	static char codes[16][8];
	const int n = findRoms("sdmc:/", 0, found, codes, 16, 0);
	for (int i = 0; i < n && (!g3.names || !g3.icons); ++i) {
		uint32_t t[6];
		if (!gblG3Tables(codes[i], t))
			continue;
		struct Reader r = {.file = fopen(found[i], "rb")};
		if (!r.file)
			continue;
		if (!g3.names && !strncmp(codes[i], code, 4) && readNames(&r, t)) {
			g3.names = true;
			saveNames(code);
		}
		if (!g3.icons && readIcons(&r, t)) {
			g3.icons = true;
			saveIcons();
		}
		freeReader(&r);
	}
	// the cartridge (English games: the tables' addresses are known)
	uint32_t t[6];
	if ((!g3.names || !g3.icons) && link && link->helper && gblG3Tables(key, t)) {
		struct Reader r = {.link = link, .gui = gui};
		if (!g3.names && readNames(&r, t)) {
			g3.names = true;
			saveNames(code);
		}
		if (!g3.icons && !r.failed && readIcons(&r, t)) {
			g3.icons = true;
			saveIcons();
		}
		freeReader(&r);
	}
}
