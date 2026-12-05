/* SPDX-License-Identifier: GPL-3.0-only
 * Generation 1 and 2 saves (see gblink-g12.h). Ported from GB-Link Companion's gen12.go (PKHeX).
 */
#include "gblink-g12.h"
#include "gblink-g12-text.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

uint8_t* gblLoadAsset(const char* name, size_t* size);

static const uint8_t national2internal[] = {0x00, 0x99, 0x09, 0x9A, 0xB0, 0xB2, 0xB4, 0xB1, 0xB3, 0x1C, 0x7B, 0x7C, 0x7D, 0x70, 0x71, 0x72, 0x24, 0x96, 0x97, 0xA5, 0xA6, 0x05, 0x23, 0x6C, 0x2D, 0x54, 0x55, 0x60, 0x61, 0x0F, 0xA8, 0x10, 0x03, 0xA7, 0x07, 0x04, 0x8E, 0x52, 0x53, 0x64, 0x65, 0x6B, 0x82, 0xB9, 0xBA, 0xBB, 0x6D, 0x2E, 0x41, 0x77, 0x3B, 0x76, 0x4D, 0x90, 0x2F, 0x80, 0x39, 0x75, 0x21, 0x14, 0x47, 0x6E, 0x6F, 0x94, 0x26, 0x95, 0x6A, 0x29, 0x7E, 0xBC, 0xBD, 0xBE, 0x18, 0x9B, 0xA9, 0x27, 0x31, 0xA3, 0xA4, 0x25, 0x08, 0xAD, 0x36, 0x40, 0x46, 0x74, 0x3A, 0x78, 0x0D, 0x88, 0x17, 0x8B, 0x19, 0x93, 0x0E, 0x22, 0x30, 0x81, 0x4E, 0x8A, 0x06, 0x8D, 0x0C, 0x0A, 0x11, 0x91, 0x2B, 0x2C, 0x0B, 0x37, 0x8F, 0x12, 0x01, 0x28, 0x1E, 0x02, 0x5C, 0x5D, 0x9D, 0x9E, 0x1B, 0x98, 0x2A, 0x1A, 0x48, 0x35, 0x33, 0x1D, 0x3C, 0x85, 0x16, 0x13, 0x4C, 0x66, 0x69, 0x68, 0x67, 0xAA, 0x62, 0x63, 0x5A, 0x5B, 0xAB, 0x84, 0x4A, 0x4B, 0x49, 0x58, 0x59, 0x42, 0x83, 0x15};
static const uint8_t internal2national[] = {0x00, 0x70, 0x73, 0x20, 0x23, 0x15, 0x64, 0x22, 0x50, 0x02, 0x67, 0x6C, 0x66, 0x58, 0x5E, 0x1D, 0x1F, 0x68, 0x6F, 0x83, 0x3B, 0x97, 0x82, 0x5A, 0x48, 0x5C, 0x7B, 0x78, 0x09, 0x7F, 0x72, 0x00, 0x00, 0x3A, 0x5F, 0x16, 0x10, 0x4F, 0x40, 0x4B, 0x71, 0x43, 0x7A, 0x6A, 0x6B, 0x18, 0x2F, 0x36, 0x60, 0x4C, 0x00, 0x7E, 0x00, 0x7D, 0x52, 0x6D, 0x00, 0x38, 0x56, 0x32, 0x80, 0x00, 0x00, 0x00, 0x53, 0x30, 0x95, 0x00, 0x00, 0x00, 0x54, 0x3C, 0x7C, 0x92, 0x90, 0x91, 0x84, 0x34, 0x62, 0x00, 0x00, 0x00, 0x25, 0x26, 0x19, 0x1A, 0x00, 0x00, 0x93, 0x94, 0x8C, 0x8D, 0x74, 0x75, 0x00, 0x00, 0x1B, 0x1C, 0x8A, 0x8B, 0x27, 0x28, 0x85, 0x88, 0x87, 0x86, 0x42, 0x29, 0x17, 0x2E, 0x3D, 0x3E, 0x0D, 0x0E, 0x0F, 0x00, 0x55, 0x39, 0x33, 0x31, 0x57, 0x00, 0x00, 0x0A, 0x0B, 0x0C, 0x44, 0x00, 0x37, 0x61, 0x2A, 0x96, 0x8F, 0x81, 0x00, 0x00, 0x59, 0x00, 0x63, 0x5B, 0x00, 0x65, 0x24, 0x6E, 0x35, 0x69, 0x00, 0x5D, 0x3F, 0x41, 0x11, 0x12, 0x79, 0x01, 0x03, 0x49, 0x00, 0x76, 0x77, 0x00, 0x00, 0x00, 0x00, 0x4D, 0x4E, 0x13, 0x14, 0x21, 0x1E, 0x4A, 0x89, 0x8E, 0x00, 0x51, 0x00, 0x00, 0x04, 0x07, 0x05, 0x08, 0x06, 0x00, 0x00, 0x00, 0x00, 0x2B, 0x2C, 0x2D, 0x45, 0x46, 0x47};
static const uint8_t catchRateIsHeldItem[] = {0x3F, 0xFF, 0xFF, 0xFD, 0xFF, 0xDF, 0x3B, 0xD2, 0x03, 0xFF, 0xFF, 0xFB, 0xEF, 0xFF, 0xE7, 0x7E,
	0x18, 0x9C, 0xC5, 0xF1, 0xFB, 0x77, 0xF0, 0xBF, 0xF7, 0xFF, 0xFF, 0xEF, 0xFF, 0xFF, 0x07, 0x00};

static int national1(uint8_t internal) { return internal < sizeof(internal2national) ? internal2national[internal] : 0; }
static uint8_t internal1(int national) {
	return national >= 0 && national < (int) sizeof(national2internal) ? national2internal[national] : 0;
}
static bool isHeldItem(uint8_t r) { return (catchRateIsHeldItem[r >> 3] >> (r & 7)) & 1; }

static uint8_t itemFuture1(uint8_t v) {
	if (isHeldItem(v))
		return v;
	switch (v) {
	case 0x19:
		return 0x92;
	case 0x2D:
		return 0x53;
	case 0x32:
		return 0xAE;
	case 0x5A: case 0x64: case 0x78: case 0x87: case 0xBE: case 0xC3: case 0xDC: case 0xFA: case 0xFF:
		return 0xAD;
	}
	return v;
}

static uint16_t be16(const uint8_t* b) { return b[0] << 8 | b[1]; }

/* ------------------------------------------------------------------------ the data */
static uint8_t* personalRB;
static uint8_t* personalC;
static char** speciesNames;
static char** moveNames;
static char** itemNames;
static int nSpecies, nMoves, nItems;

static char** loadList(const char* asset, int* count) {
	size_t size = 0;
	char* text = (char*) gblLoadAsset(asset, &size);
	if (!text)
		return NULL;
	char* buf = realloc(text, size + 1);
	if (!buf) {
		free(text);
		return NULL;
	}
	buf[size] = '\0';
	int lines = 1;
	for (size_t i = 0; i < size; ++i)
		lines += buf[i] == '\n';
	char** list = calloc(lines + 1, sizeof(char*));
	if (!list)
		return NULL;
	int n = 0;
	for (char* p = buf; *p && n < lines;) {
		list[n++] = p;
		char* nl = strchr(p, '\n');
		if (!nl)
			break;
		*nl = '\0';
		if (nl > p && nl[-1] == '\r')
			nl[-1] = '\0';
		p = nl + 1;
	}
	for (int i = 0; i < n; ++i) // é to e
		for (char* c = list[i]; *c; ++c)
			if ((unsigned char) c[0] == 0xC3 && (unsigned char) c[1] == 0xA9) {
				c[0] = 'e';
				memmove(c + 1, c + 2, strlen(c + 2) + 1);
			}
	*count = n;
	return list;
}

static void loadData(void) {
	if (speciesNames)
		return;
	size_t size;
	personalRB = gblLoadAsset("gen12/personal_rb", &size);
	personalC = gblLoadAsset("gen12/personal_c", &size);
	speciesNames = loadList("gen12/species_en.txt", &nSpecies);
	moveNames = loadList("gen12/moves_en.txt", &nMoves);
	itemNames = loadList("gen12/items_g2_en.txt", &nItems);
}

const char* g12SpeciesName(int s) {
	static char buf[16];
	loadData();
	if (speciesNames && s > 0 && s < nSpecies)
		return speciesNames[s];
	snprintf(buf, sizeof(buf), "#%d", s);
	return buf;
}

const char* g12MoveName(int m) {
	static char buf[4][16];
	static int which;
	loadData();
	if (!m)
		return "";
	if (moveNames && m > 0 && m < nMoves)
		return moveNames[m];
	char* b = buf[which++ & 3];
	snprintf(b, 16, "Move %d", m);
	return b;
}

const char* g12ItemName(int i) {
	static char buf[16];
	loadData();
	if (!i)
		return "";
	if (itemNames && i > 0 && i < nItems)
		return itemNames[i];
	snprintf(buf, sizeof(buf), "Item %d", i);
	return buf;
}

struct Personal {
	int hp, growth, gender;
	uint8_t type1, type2, catchRate;
};

static struct Personal gen1Personal(int s) {
	struct Personal p = {0};
	loadData();
	if (!personalRB || s < 0 || s > 151)
		return p;
	const uint8_t* d = personalRB + s * 0x1C;
	p.hp = d[1];
	p.type1 = d[6];
	p.type2 = d[7];
	p.catchRate = d[8];
	p.growth = d[0x13];
	return p;
}

static struct Personal gen2Personal(int s) {
	struct Personal p = {0};
	loadData();
	if (!personalC || s < 0 || s > 251)
		return p;
	const uint8_t* d = personalC + s * 0x20;
	p.hp = d[1];
	p.type1 = d[7];
	p.type2 = d[8];
	p.catchRate = d[9];
	p.growth = d[0x16];
	p.gender = d[0xD];
	return p;
}

/* ------------------------------------------------------------------------ a Pokemon */
static int partySize(const struct GBMon* m) { return m->gen == 1 ? PK1_PARTY : PK2_PARTY; }
static const uint8_t* body(const struct GBMon* m) { return m->raw + 3; }
static int strLen(const struct GBMon* m) { return (m->size - 3 - partySize(m)) / 2; }
static const uint8_t* otRaw(const struct GBMon* m) { return m->raw + 3 + partySize(m); }
static const uint8_t* nickRaw(const struct GBMon* m) { return m->raw + 3 + partySize(m) + strLen(m); }

static int singleSize(int gen, int len) { return 3 + (gen == 1 ? PK1_PARTY : PK2_PARTY) + 2 * len; }

enum G12Region gbmRegion(const struct GBMon* m) {
	if (strLen(m) == G12_STRLEN_JP)
		return G12_JP;
	if (m->gen == 2 && otRaw(m)[0] <= 0x0B)
		return G12_KO;
	return G12_INTL;
}

bool gbmPresent(const struct GBMon* m) {
	return m->gen && m->size >= 3 && m->raw[1] && m->raw[1] != G12_SLOT_FREE;
}

int gbmSpecies(const struct GBMon* m) { return m->gen == 1 ? national1(body(m)[0]) : body(m)[0]; }
bool gbmEgg(const struct GBMon* m) { return m->gen == 2 && m->raw[1] == G12_SLOT_EGG; }

void gbmMoves(const struct GBMon* m, int moves[4]) {
	const int o = m->gen == 1 ? 8 : 2;
	for (int i = 0; i < 4; ++i)
		moves[i] = body(m)[o + i];
}

int gbmPP(const struct GBMon* m, int i) { return body(m)[(m->gen == 1 ? 0x1D : 0x17) + i] & 0x3F; }
int gbmTID(const struct GBMon* m) { return be16(body(m) + (m->gen == 1 ? 0xC : 6)); }

uint32_t gbmExp(const struct GBMon* m) {
	const uint8_t* b = body(m) + (m->gen == 1 ? 0xE : 8);
	return b[0] << 16 | b[1] << 8 | b[2];
}

void gbmStatExp(const struct GBMon* m, int s[5]) {
	const int o = m->gen == 1 ? 0x11 : 0xB;
	for (int i = 0; i < 5; ++i)
		s[i] = be16(body(m) + o + 2 * i);
}

static int dv16(const struct GBMon* m) { return be16(body(m) + (m->gen == 1 ? 0x1B : 0x15)); }

void gbmDVs(const struct GBMon* m, int dv[5]) {
	const int d = dv16(m);
	const int atk = (d >> 12) & 15, def = (d >> 8) & 15, spe = (d >> 4) & 15, spc = d & 15;
	dv[0] = (atk & 1) << 3 | (def & 1) << 2 | (spe & 1) << 1 | (spc & 1);
	dv[1] = atk;
	dv[2] = def;
	dv[3] = spe;
	dv[4] = spc;
}

bool gbmShiny(const struct GBMon* m) {
	int dv[5];
	gbmDVs(m, dv);
	return dv[2] == 10 && dv[3] == 10 && dv[4] == 10 && (dv[1] & 2) == 2;
}

char gbmGender(const struct GBMon* m) {
	const struct Personal p = gen2Personal(gbmSpecies(m));
	if (p.gender == 255)
		return 0;
	if (p.gender == 254)
		return 'F';
	if (p.gender == 0)
		return 'M';
	int dv[5];
	gbmDVs(m, dv);
	return (dv[1] << 4 | dv[3]) <= p.gender ? 'F' : 'M';
}

int gbmHeldItem(const struct GBMon* m) { return m->gen == 2 ? body(m)[1] : 0; }
int gbmCatchRate(const struct GBMon* m) { return m->gen == 1 ? body(m)[7] : 0; }
int gbmFriendship(const struct GBMon* m) { return m->gen == 2 ? body(m)[0x1B] : 0; }
int gbmPokerus(const struct GBMon* m) { return m->gen == 2 ? body(m)[0x1C] : 0; }
int gbmCaughtData(const struct GBMon* m) { return m->gen == 2 ? be16(body(m) + 0x1D) : 0; }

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

static int levelFor(int rate, uint32_t exp) {
	int lv = 1;
	for (int n = 2; n <= 100; ++n) {
		if ((int64_t) exp >= expFor(rate, n))
			lv = n;
		else
			break;
	}
	return lv;
}

int gbmLevel(const struct GBMon* m) {
	const int s = gbmSpecies(m);
	const int g = m->gen == 1 ? gen1Personal(s).growth : gen2Personal(s).growth;
	const int l = levelFor(g, gbmExp(m));
	if (l < 1) {
		const int box = m->gen == 1 ? body(m)[3] : body(m)[0x1F];
		return box > 1 ? box : 1;
	}
	return l;
}

static void decode(const uint8_t* b, int n, int gen, enum G12Region region, char* out, size_t size) {
	size_t o = 0;
	out[0] = '\0';
	if (n > 0 && b[0] == 0x5D) {
		snprintf(out, size, "TRAINER");
		return;
	}
	if (region != G12_INTL) { // the Japanese and Korean character sets aren't shown here
		snprintf(out, size, region == G12_JP ? "(JP)" : "(KO)");
		return;
	}
	const char* const* table = gen == 1 ? g12Text1 : g12Text2;
	for (int i = 0; i < n; ++i) {
		const char* t = table[b[i]];
		if (!t)
			break;
		for (; *t && o + 1 < size; ++t)
			out[o++] = *t;
	}
	out[o] = '\0';
}

void gbmNickname(const struct GBMon* m, char* out, size_t size) {
	decode(nickRaw(m), strLen(m), m->gen, gbmRegion(m), out, size);
}

void gbmOT(const struct GBMon* m, char* out, size_t size) { decode(otRaw(m), strLen(m), m->gen, gbmRegion(m), out, size); }

/* tells Pokemon apart (they have no PID): the same in either generation's form */
void gbmIdentity(const struct GBMon* m, char out[17]) {
	uint64_t h = 1469598103934665603ULL;
	char head[48];
	const int n = snprintf(head, sizeof(head), "%d|%d|%d|", gbmSpecies(m), gbmTID(m), dv16(m));
	for (int i = 0; i < n; ++i) {
		h ^= (uint8_t) head[i];
		h *= 1099511628211ULL;
	}
	for (int i = 0; i < 2 * strLen(m); ++i) {
		h ^= otRaw(m)[i];
		h *= 1099511628211ULL;
	}
	snprintf(out, 17, "%016llx", (unsigned long long) h);
}

void gbmFile(const struct GBMon* m, uint8_t* out) {
	memcpy(out, m->raw, m->size);
	out[0] = 1;
	out[2] = G12_SLOT_FREE;
}

bool gbmFromFile(const uint8_t* data, size_t size, int gen, struct GBMon* m) {
	if ((int) size != singleSize(gen, G12_STRLEN) && (int) size != singleSize(gen, G12_STRLEN_JP))
		return false;
	memset(m, 0, sizeof(*m));
	m->gen = gen;
	m->size = size;
	memcpy(m->raw, data, size);
	m->raw[0] = 1;
	return gbmPresent(m);
}

static void toPK2(const struct GBMon* m, struct GBMon* out) {
	if (m->gen == 2) {
		*out = *m;
		return;
	}
	const int n = strLen(m);
	memset(out, 0, sizeof(*out));
	out->gen = 2;
	out->size = singleSize(2, n);
	uint8_t* b = out->raw + 3;
	const int sp = gbmSpecies(m);
	b[0] = sp;
	memcpy(b + 1, body(m) + 7, 0x1A);
	b[1] = itemFuture1(body(m)[7]); // the catch rate becomes the held item
	b[0x1B] = 70;                    // generation 2's base friendship
	b[0x1F] = levelFor(gen2Personal(sp).growth, gbmExp(m));
	memcpy(out->raw + 3 + PK2_PARTY, otRaw(m), n);
	memcpy(out->raw + 3 + PK2_PARTY + n, nickRaw(m), n);
	out->raw[0] = 1;
	out->raw[1] = sp;
	out->raw[2] = G12_SLOT_FREE;
}

static const char* gen2Only(const struct GBMon* m) {
	static char why[160];
	if (m->gen == 1)
		return NULL;
	if (gbmRegion(m) == G12_KO)
		return "A Pokemon from Korean Gold or Silver can't go into Red, Blue or Yellow.";
	if (gbmEgg(m))
		return "An Egg can't go into Red, Blue or Yellow.";
	if (gbmSpecies(m) > 151) {
		snprintf(why, sizeof(why), "%s isn't in Red, Blue or Yellow.", g12SpeciesName(gbmSpecies(m)));
		return why;
	}
	int moves[4];
	gbmMoves(m, moves);
	for (int i = 0; i < 4; ++i)
		if (moves[i] > 165) {
			snprintf(why, sizeof(why), "%s knows %s, a move from Gold, Silver and Crystal. Like the Time Capsule, the "
			         "bank won't send it to Red, Blue or Yellow.", g12SpeciesName(gbmSpecies(m)), g12MoveName(moves[i]));
			return why;
		}
	return NULL;
}

static int gen1HP(int base, int dv, int statExp, int level) {
	const int s = (int) ceil(sqrt((double) statExp)) / 4;
	return ((base + dv) * 2 + s) * level / 100 + level + 10;
}

const char* gbmAs(const struct GBMon* m, int gen, struct GBMon* out) {
	if (gen == 2) {
		toPK2(m, out);
		return NULL;
	}
	if (m->gen == 1) {
		*out = *m;
		return NULL;
	}
	const char* why = gen2Only(m);
	if (why)
		return why;
	const int n = strLen(m);
	memset(out, 0, sizeof(*out));
	out->gen = 1;
	out->size = singleSize(1, n);
	uint8_t* b = out->raw + 3;
	memcpy(b + 7, body(m) + 1, 0x1A);
	const int sp = gbmSpecies(m);
	const struct Personal p = gen1Personal(sp);
	b[0] = internal1(sp);
	b[5] = p.type1;
	b[6] = p.type2;
	// the held item became the catch rate; one that isn't an item value is the species' rate again
	const uint8_t r = b[7];
	if (!isHeldItem(r) && !(sp == 25 && r == 0xA3) && r != p.catchRate)
		b[7] = p.catchRate;
	int lvl = body(m)[0x1F];
	if (!lvl)
		lvl = levelFor(p.growth, gbmExp(m));
	int hp = be16(body(m) + 0x22);
	if (!hp) { // a boxed generation 2 Pokemon has no HP stored: the full HP
		int dv[5], se[5];
		gbmDVs(m, dv);
		gbmStatExp(m, se);
		hp = gen1HP(p.hp, dv[0], se[0], lvl);
	}
	b[1] = hp >> 8;
	b[2] = hp;
	b[3] = lvl;
	b[0x21] = lvl;
	memcpy(out->raw + 3 + PK1_PARTY, otRaw(m), n);
	memcpy(out->raw + 3 + PK1_PARTY + n, nickRaw(m), n);
	out->raw[0] = 1;
	out->raw[1] = b[0];
	out->raw[2] = G12_SLOT_FREE;
	return NULL;
}

/* ---------------------------------------------------------------------------- the save */
enum { S2_TRAINER = 0x2009 };

static struct GBLayout layoutFor(int gen, const char* game, enum G12Region region) {
	struct GBLayout l = {0};
	if (gen == 1) {
		if (region == G12_JP)
			return (struct GBLayout) {.ot = 0x2598, .otLen = G12_STRLEN_JP, .tid = 0x25FB, .curBoxIndex = 0x2842,
			                          .party = 0x2ED5, .currentBox = 0x302D, .boxes = 8, .slots = 30, .split = 4,
			                          .strLen = G12_STRLEN_JP, .checksum = 0x3594, .starter = 0x29B9, .pikaFriend = 0x2712};
		return (struct GBLayout) {.ot = 0x2598, .otLen = G12_STRLEN, .tid = 0x2605, .curBoxIndex = 0x284C, .party = 0x2F2C,
		                          .currentBox = 0x30C0, .boxes = 12, .slots = 20, .split = 6, .strLen = G12_STRLEN,
		                          .checksum = 0x3523, .starter = 0x29C3, .pikaFriend = 0x271C};
	}
	l = (struct GBLayout) {.ot = S2_TRAINER + 2, .otLen = G12_STRLEN, .tid = S2_TRAINER, .boxNameLen = 9, .boxes = 14,
	                       .slots = 20, .split = 7, .strLen = G12_STRLEN};
#define SET(a, b, c, d, e, f, g) (l.curBoxIndex = a, l.boxNames = b, l.party = c, l.currentBox = d, l.sumEnd = e, l.sum1 = f, l.sum2 = g)
	const bool crystal = !strcmp(game, "C");
	if (region == G12_JP) {
		l.otLen = G12_STRLEN_JP;
		l.boxes = 9;
		l.slots = 30;
		l.split = 6;
		l.strLen = G12_STRLEN_JP;
		if (crystal)
			SET(0x26E2, 0x26E5, 0x281A, 0x2D10, 0x2AE2, 0x2D0D, 0x7F0D);
		else
			SET(0x2705, 0x2708, 0x283E, 0x2D10, 0x2C8B, 0x2D0D, 0x7F0D);
	} else if (region == G12_KO) {
		l.boxNameLen = 17;
		SET(0x26FC, 0x26FF, 0x28CC, 0x2DAE, 0x2DAA, 0x2DAB, 0x7E6B);
	} else if (crystal) {
		SET(0x2700, 0x2703, 0x2865, 0x2D10, 0x2B82, 0x2D0D, 0x1F0D);
	} else {
		SET(0x2724, 0x2727, 0x288A, 0x2D6C, 0x2D68, 0x2D69, 0x7E6D);
	}
#undef SET
	return l;
}

static int boxList(const struct GBLayout* l, int gen) {
	return (l->strLen * 2 + (gen == 1 ? PK1_BOX : PK2_BOX) + 1) * l->slots + 2;
}

static int boxOffset(const struct GBLayout* l, int gen, int i) {
	int size = boxList(l, gen);
	if (gen == 2)
		size += 2;
	return i < l->split ? 0x4000 + i * size : 0x6000 + (i - l->split) * size;
}

static uint8_t checksum1(const uint8_t* d, int n) {
	uint8_t s = 0;
	for (int i = 0; i < n; ++i)
		s += d[i];
	return ~s;
}

static uint16_t checksum2(const uint8_t* d, int end) {
	uint16_t s = 0;
	for (int i = S2_TRAINER; i <= end; ++i)
		s += d[i];
	return s;
}

static uint16_t checksumKOR(const uint8_t* d) {
	static const int parts[][2] = {{0x106B, 0x1533}, {0x1534, 0x1A12}, {0x1A13, 0x1C38}, {0x3DD8, 0x3F79}, {0x7E39, 0x7E6A}};
	uint16_t s = 0;
	for (int k = 0; k < 5; ++k)
		for (int i = parts[k][0]; i < parts[k][1]; ++i)
			s += d[i];
	return s;
}

static bool checksumOK(const struct GBLayout* l, const uint8_t* d, int gen) {
	if (gen == 1)
		return d[l->checksum] == checksum1(d + l->ot, l->checksum - l->ot);
	return (d[l->sum1] | d[l->sum1 + 1] << 8) == checksum2(d, l->sumEnd);
}

static bool listOK(const uint8_t* d, int off, int max) {
	const int n = d[off];
	return n <= max && d[off + 1 + n] == 0xFF;
}

bool g12GameOfTitle(const char* title, int* gen, char game[3]) {
	char t[20] = {0};
	for (int i = 0; title[i] && i < 19; ++i)
		t[i] = title[i] >= 'a' && title[i] <= 'z' ? title[i] - 32 : title[i];
	if (!strncmp(t, "POKEMON RED", 11) || !strncmp(t, "POKEMON BLUE", 12) || !strncmp(t, "POKEMON GREEN", 13)) {
		*gen = 1;
		strcpy(game, "RB");
	} else if (!strncmp(t, "POKEMON YELLOW", 14)) {
		*gen = 1;
		strcpy(game, "Y");
	} else if (!strncmp(t, "POKEMON_GLD", 11) || !strncmp(t, "POKEMON_SLV", 11)) {
		*gen = 2;
		strcpy(game, "GS");
	} else if (!strncmp(t, "PM_CRYSTAL", 10)) {
		*gen = 2;
		strcpy(game, "C");
	} else {
		return false;
	}
	return true;
}

const char* g12GameName(const char* game) {
	if (!strcmp(game, "RB"))
		return "Pokemon Red / Blue";
	if (!strcmp(game, "Y"))
		return "Pokemon Yellow";
	if (!strcmp(game, "GS"))
		return "Pokemon Gold / Silver";
	if (!strcmp(game, "C"))
		return "Pokemon Crystal";
	return "this game";
}

static void unpackList(const uint8_t* list, int gen, int capacity, int bodyLen, int len, struct GBMon* out) {
	const int party = gen == 1 ? PK1_PARTY : PK2_PARTY;
	const int count = list[0] < capacity ? list[0] : capacity;
	const int ofsBody = 1 + capacity + 1, ofsS1 = ofsBody + capacity * bodyLen, ofsS2 = ofsS1 + capacity * len;
	for (int i = 0; i < capacity; ++i) {
		memset(&out[i], 0, sizeof(out[i]));
		if (i >= count)
			continue;
		struct GBMon m = {.gen = gen, .size = 3 + party + 2 * len};
		m.raw[0] = 1;
		m.raw[1] = list[1 + i];
		memcpy(m.raw + 3, list + ofsBody + i * bodyLen, bodyLen);
		memcpy(m.raw + 3 + party, list + ofsS1 + i * len, len);
		memcpy(m.raw + 3 + party + len, list + ofsS2 + i * len, len);
		if (gbmPresent(&m))
			out[i] = m;
	}
}

static bool allZero(const uint8_t* b, int n) {
	for (int i = 0; i < n; ++i)
		if (b[i])
			return false;
	return true;
}

/* PokeList.MergeSingles: the Pokemon written back into a list (present ones first) */
static bool mergeSingles(const struct GBMon* mons, int nmons, uint8_t* out, int gen, int capacity, int bodyLen, int len,
                         bool destInited) {
	const int party = gen == 1 ? PK1_PARTY : PK2_PARTY;
	int count = 0;
	for (int i = 0; i < nmons; ++i)
		count += gbmPresent(&mons[i]);
	if (!count && (!destInited || allZero(out, 1 + capacity + 1 + capacity * (bodyLen + 2 * len))))
		return false;
	out[0] = count;
	int ctr = 0, empty = count;
	static const uint8_t zero[G12_SINGLE_MAX];
	for (int i = 0; i < capacity; ++i) {
		const uint8_t* s = i < nmons && gbmPresent(&mons[i]) ? mons[i].raw : zero;
		uint8_t marker = s[1] ? s[1] : G12_SLOT_FREE;
		int idx;
		if (marker != G12_SLOT_FREE)
			idx = ctr++;
		else
			idx = empty++;
		if (idx >= capacity)
			continue;
		out[1 + idx] = marker;
		const int start = 1 + capacity + 1;
		memcpy(out + start + idx * bodyLen, s + 3, bodyLen);
		memcpy(out + start + capacity * bodyLen + idx * len, s + 3 + party, len);
		memcpy(out + start + capacity * bodyLen + capacity * len + idx * len, s + 3 + party + len, len);
	}
	out[1 + capacity] = G12_SLOT_FREE;
	return true;
}

bool g12Parse(struct GBSave* s, const uint8_t* raw, size_t size, const char* hint, const char** why) {
	if (size < G12_SAVE) {
		*why = "A Pokemon Game Boy save is 32 KB; this is smaller.";
		return false;
	}
	static const struct {
		int gen;
		const char* game;
		enum G12Region region;
	} kinds[] = {{1, "RB", G12_JP}, {1, "RB", G12_INTL}, {2, "GS", G12_INTL}, {2, "C", G12_INTL},
	             {2, "GS", G12_JP}, {2, "C", G12_JP}, {2, "GS", G12_KO}};
	bool listed = false;
	for (unsigned k = 0; k < sizeof(kinds) / sizeof(*kinds); ++k) {
		if (hint && hint[0]) {
			const bool hintGen1 = !strcmp(hint, "RB") || !strcmp(hint, "Y");
			if (hintGen1 ? kinds[k].gen != 1 : strcmp(kinds[k].game, hint))
				continue;
		}
		const struct GBLayout l = layoutFor(kinds[k].gen, kinds[k].game, kinds[k].region);
		if (!listOK(raw, l.party, l.slots) || !listOK(raw, l.currentBox, l.slots))
			continue;
		listed = true;
		if (!checksumOK(&l, raw, kinds[k].gen))
			continue;
		memset(s, 0, sizeof(*s));
		s->gen = kinds[k].gen;
		s->region = kinds[k].region;
		s->l = l;
		memcpy(s->raw, raw, G12_SAVE);
		snprintf(s->game, sizeof(s->game), "%s", kinds[k].game);
		if (s->gen == 1) {
			if (hint && hint[0]) {
				snprintf(s->game, sizeof(s->game), "%s", hint);
			} else {
				const uint8_t st = raw[l.starter];
				if (st == 0x54 || (st == 0 && raw[l.pikaFriend]))
					strcpy(s->game, "Y");
			}
			s->current = raw[l.curBoxIndex] & 0x7F;
			s->inited = raw[l.curBoxIndex] & 0x80;
			for (int i = 0; i < l.boxes; ++i)
				if (s->inited && i != s->current)
					unpackList(raw + boxOffset(&l, 1, i), 1, l.slots, PK1_BOX, l.strLen, s->boxes[i]);
			if (s->current < l.boxes)
				unpackList(raw + l.currentBox, 1, l.slots, PK1_BOX, l.strLen, s->boxes[s->current]);
		} else {
			for (int i = 0; i < l.boxes; ++i)
				unpackList(raw + boxOffset(&l, 2, i), 2, l.slots, PK2_BOX, l.strLen, s->boxes[i]);
			s->current = raw[l.curBoxIndex];
		}
		s->partyCount = raw[l.party];
		return true;
	}
	*why = listed ? "Its checksum is wrong (it's a Pokemon save, but it's damaged or was never saved)." :
	       "It isn't a save from Pokemon Red, Blue, Yellow, Gold, Silver or Crystal (or it's damaged).";
	return false;
}

void g12Trainer(const struct GBSave* s, char* name, size_t size, int* tid) {
	decode(s->raw + s->l.ot, s->l.otLen, s->gen, s->region, name, size);
	*tid = be16(s->raw + s->l.tid);
}

void g12Owner(const struct GBSave* s, char* out, size_t size) {
	char name[16];
	int tid;
	g12Trainer(s, name, sizeof(name), &tid);
	snprintf(out, size, "%s|%05d|%s%d", name, tid, s->game, s->region);
}

void g12BoxName(const struct GBSave* s, int box, char* out, size_t size) {
	snprintf(out, size, "BOX %d", box + 1);
	if (s->gen == 2) {
		char n[24];
		decode(s->raw + s->l.boxNames + box * s->l.boxNameLen, s->l.boxNameLen, 2, s->region, n, sizeof(n));
		if (n[0] && strcmp(n, "(JP)") && strcmp(n, "(KO)"))
			snprintf(out, size, "%s", n);
	}
}

int g12Party(const struct GBSave* s, struct GBMon party[6]) {
	unpackList(s->raw + s->l.party, s->gen, 6, s->gen == 1 ? PK1_PARTY : PK2_PARTY, s->l.strLen, party);
	int n = 0;
	for (int i = 0; i < 6; ++i)
		n += gbmPresent(&party[i]);
	return n;
}

static bool hasAny(const struct GBMon* box, int n) {
	for (int i = 0; i < n; ++i)
		if (gbmPresent(&box[i]))
			return true;
	return false;
}

void g12WithBoxes(const struct GBSave* s, struct GBMon boxes[G12_MAX_BOXES][G12_MAX_SLOTS], uint8_t* d) {
	memcpy(d, s->raw, G12_SAVE);
	const struct GBLayout* l = &s->l;
	if (s->gen == 1) {
		const int size = boxList(l, 1);
		int cur = s->current;
		bool inited = s->inited;
		if (!inited) {
			bool any = false;
			for (int i = 0; i < l->boxes; ++i)
				if (i != cur && hasAny(boxes[i], l->slots))
					any = true;
			if (any) {
				inited = true;
				d[l->curBoxIndex] |= 0x80;
			} else {
				cur = 0;
				d[l->curBoxIndex] &= 0x80;
			}
		}
		for (int i = 0; i < l->boxes; ++i) {
			uint8_t* dest = d + boxOffset(l, 1, i);
			const bool written = mergeSingles(boxes[i], l->slots, dest, 1, l->slots, PK1_BOX, l->strLen, inited);
			if (i != cur)
				continue;
			uint8_t* curBox = d + l->currentBox;
			if (written)
				memcpy(curBox, dest, size);
			else
				mergeSingles(boxes[i], l->slots, curBox, 1, l->slots, PK1_BOX, l->strLen, true);
		}
		if (inited) { // the banks' own checksums, as the game writes them
			static const int banks[] = {0x4000, 0x6000};
			for (int k = 0; k < 2; ++k) {
				const int bank = banks[k], all = bank + l->split * size;
				d[all] = checksum1(d + bank, all - bank);
				for (int j = 0; j < l->split; ++j)
					d[all + 1 + j] = checksum1(d + bank + j * size, size);
			}
		}
		d[l->checksum] = checksum1(d + l->ot, l->checksum - l->ot);
		return;
	}
	const int size = boxList(l, 2);
	for (int i = 0; i < l->boxes; ++i) {
		uint8_t* dest = d + boxOffset(l, 2, i);
		if (mergeSingles(boxes[i], l->slots, dest, 2, l->slots, PK2_BOX, l->strLen, true) && i == s->current)
			memcpy(d + l->currentBox, dest, size);
	}
	const uint16_t sum = checksum2(d, l->sumEnd);
	d[l->sum1] = sum;
	d[l->sum1 + 1] = sum >> 8;
	d[l->sum2] = sum;
	d[l->sum2 + 1] = sum >> 8;
	if (s->region == G12_JP) {
		memcpy(d + 0x7209, d + S2_TRAINER, !strcmp(s->game, "C") ? 0xADA : 0xC83);
	} else if (s->region == G12_KO) {
		const uint16_t k = checksumKOR(d);
		d[0x7E6B] = k;
		d[0x7E6C] = k >> 8;
	} else if (!strcmp(s->game, "C")) {
		memcpy(d + 0x1209, d + 0x2009, 0xB7A);
	} else {
		memmove(d + 0x15C7, d + 0x2009, 0x222F - 0x2009);
		memmove(d + 0x3D69, d + 0x222F, 0x23D9 - 0x222F);
		memmove(d + 0x0C6B, d + 0x23D9, 0x2856 - 0x23D9);
		memmove(d + 0x7E39, d + 0x2856, 0x288A - 0x2856);
		memmove(d + 0x10E8, d + 0x288A, 0x2D69 - 0x288A);
	}
}
