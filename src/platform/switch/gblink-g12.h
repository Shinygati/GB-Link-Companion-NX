/* SPDX-License-Identifier: GPL-3.0-only
 * Pokemon Red, Blue, Yellow (generation 1) and Gold, Silver, Crystal (generation 2) saves for the
 * Game Boy Pokemon Bank. Ported from GB-Link Companion's gen12.go, itself ported from PKHeX
 * (github.com/kwsch/PKHeX, GPL-3.0): SAV1, SAV2, PokeList1/2, PK1/PK2, SpeciesConverter and
 * ItemConverter, so the boxes are read and written back exactly as PKHeX does it.
 */
#ifndef GBLINK_G12_H
#define GBLINK_G12_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	G12_STRLEN = 11, G12_STRLEN_JP = 6, PK1_PARTY = 44, PK1_BOX = 33, PK2_PARTY = 48, PK2_BOX = 32,
	G12_SINGLE_MAX = 3 + PK2_PARTY + 2 * G12_STRLEN, G12_SLOT_FREE = 0xFF, G12_SLOT_EGG = 0xFD,
	G12_BOX_SLOTS = 20, G12_MAX_SLOTS = 30, G12_MAX_BOXES = 14, G12_SAVE = 0x8000,
};
enum G12Region { G12_INTL, G12_JP, G12_KO };

/* one Pokemon as PKHeX's single list: [count, marker, 0xFF], party data, OT name, nickname */
struct GBMon {
	int gen; /* 0: empty */
	int size;
	uint8_t raw[G12_SINGLE_MAX];
};

bool gbmPresent(const struct GBMon*);
int gbmSpecies(const struct GBMon*);
bool gbmEgg(const struct GBMon*);
int gbmLevel(const struct GBMon*);
void gbmDVs(const struct GBMon*, int dv[5]);
bool gbmShiny(const struct GBMon*);
char gbmGender(const struct GBMon*); /* 'M', 'F' or 0 */
int gbmTID(const struct GBMon*);
int gbmHeldItem(const struct GBMon*);
void gbmMoves(const struct GBMon*, int moves[4]);
int gbmPP(const struct GBMon*, int i);
void gbmStatExp(const struct GBMon*, int s[5]);
int gbmFriendship(const struct GBMon*);
int gbmPokerus(const struct GBMon*);
int gbmCaughtData(const struct GBMon*);
int gbmCatchRate(const struct GBMon*);
uint32_t gbmExp(const struct GBMon*);
enum G12Region gbmRegion(const struct GBMon*);
void gbmNickname(const struct GBMon*, char* out, size_t size);
void gbmOT(const struct GBMon*, char* out, size_t size);
void gbmIdentity(const struct GBMon*, char out[17]);
/* .pk1/.pk2 files */
void gbmFile(const struct GBMon*, uint8_t* out); /* size bytes */
bool gbmFromFile(const uint8_t* data, size_t size, int gen, struct GBMon*);
/* the Pokemon in another generation's form: NULL and why it can't */
const char* gbmAs(const struct GBMon*, int gen, struct GBMon* out);

const char* g12SpeciesName(int s);
const char* g12MoveName(int m);
const char* g12ItemName(int i);

struct GBLayout {
	int ot, otLen, tid, curBoxIndex, boxNames, boxNameLen, party, currentBox, boxes, slots, split, strLen;
	int checksum, starter, pikaFriend, sumEnd, sum1, sum2;
};

struct GBSave {
	int gen;
	char game[3]; /* RB, Y, GS, C */
	enum G12Region region;
	uint8_t raw[G12_SAVE];
	struct GBMon boxes[G12_MAX_BOXES][G12_MAX_SLOTS];
	int current, partyCount;
	bool inited;
	struct GBLayout l;
};

bool g12GameOfTitle(const char* title, int* gen, char game[3]);
const char* g12GameName(const char* game);
/* hint: the game from the cartridge's header ("" to tell from the save) */
bool g12Parse(struct GBSave*, const uint8_t* raw, size_t size, const char* hint, const char** why);
void g12Trainer(const struct GBSave*, char* name, size_t size, int* tid);
void g12Owner(const struct GBSave*, char* out, size_t size);
void g12BoxName(const struct GBSave*, int box, char* out, size_t size);
int g12Party(const struct GBSave*, struct GBMon party[6]);
/* the save with these boxes (out: G12_SAVE bytes) */
void g12WithBoxes(const struct GBSave*, struct GBMon boxes[G12_MAX_BOXES][G12_MAX_SLOTS], uint8_t* out);
#endif
