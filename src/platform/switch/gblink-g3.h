/* SPDX-License-Identifier: GPL-3.0-only
 * Generation 3 Pokemon (Emerald, FireRed, LeafGreen) for the Pokemon Bank: box Pokemon (.pk3),
 * the 128 KB save, and the names and icons read from the player's own game.
 * From GB-Link Companion's pk3.go, gen3save.go and gen3data.go.
 */
#ifndef GBLINK_G3_H
#define GBLINK_G3_H

#include "gblink-link.h"
#include <stdbool.h>
#include <stdint.h>

enum {
	PK3_SIZE = 80, G3_BOXES = 14, G3_SLOTS = 30, G3_SAVE = 0x20000,
	SPECIES_EGG = 412, SPECIES_UNOWN = 201, SPECIES_MAX = 411, ICON_COUNT = 440, ICON_BYTES = 512,
};

struct Pk3 {
	uint8_t raw[PK3_SIZE];
	uint32_t pid, otid, exp, ribbons;
	int species, item, friendship, moves[4], pp[4], evs[6], ivs[6]; /* HP Atk Def Spe SpA SpD */
	int ability, lang, metLevel, metPlace, metGame, pokerus, ppUps, ball, markings;
	bool egg, badEgg, otFemale;
	uint8_t nick[10], otName[7];
	int nickLen, otLen;
};

bool pk3Empty(const uint8_t* b);
bool pk3Parse(const uint8_t* b, struct Pk3*);
bool pk3Shiny(const struct Pk3*);
bool pk3Valid(const struct Pk3*);
int pk3IconIndex(const struct Pk3*);
uint64_t pk3Identity(const struct Pk3*);
int pk3Level(const struct Pk3*, int growthRate);
int pk3RibbonCount(const struct Pk3*);
/* the .pk3 file as PKHeX saves it (decrypted, blocks in order), and back */
void pk3ToFile(const uint8_t* raw, uint8_t out[PK3_SIZE]);
bool pk3FromFile(const uint8_t* data, size_t size, uint8_t out[PK3_SIZE]);
/* a game string (0xFF-terminated) as plain text (Latin-1 letters folded to ASCII) */
void g3Text(const uint8_t* b, int n, char* out, size_t size);

struct G3Save {
	uint8_t raw[G3_SAVE];
	bool frlg;
	int slot;
	uint32_t counter;
	int sector[14];
};
bool g3ParseSave(struct G3Save*, const uint8_t* raw, size_t size, const char* code, const char** why);
void g3Boxes(const struct G3Save*, uint8_t boxes[G3_BOXES][G3_SLOTS][PK3_SIZE]);
void g3BoxName(const struct G3Save*, int box, char* out, size_t size);
int g3Party(const struct G3Save*, uint8_t party[6][PK3_SIZE]);
void g3Trainer(const struct G3Save*, char* name, size_t size, int* tid, int* sid);
void g3Owner(const struct G3Save*, char* out, size_t size);
/* the whole save with the boxes replaced, as a new save in the other slot */
void g3WithBoxes(const struct G3Save*, uint8_t boxes[G3_BOXES][G3_SLOTS][PK3_SIZE], uint8_t* out);
bool g3Family(const char* code);

/* names and icons */
struct G3Data {
	bool names, icons;
	char code[5];
	char species[SPECIES_EGG + 1][12];
	uint8_t growth[SPECIES_EGG + 1], gender[SPECIES_EGG + 1], abil[SPECIES_EGG + 1][2], base[SPECIES_EGG + 1][6];
	char abilities[78][14];
	char moves[355][14];
	bool haveMoves;
	uint8_t iconTiles[ICON_COUNT * ICON_BYTES];
	uint8_t iconPalIdx[ICON_COUNT];
	uint8_t iconPals[6 * 32];
};
extern struct G3Data g3;
/* loads the cached names for a game and the icons; then a ROM on the microSD card; then the
 * cartridge (link may be NULL). Returns what it found. */
void g3Gather(const char* code, int rev, struct GBLLink* link, struct GUIParams* gui);
const char* g3SpeciesName(int s);
const char* g3MoveName(int m);
const char* g3ItemName(int i);
const char* g3PlaceName(int m);
const char* g3AbilityName(const struct Pk3*);
/* icon i as 32x32 pixels (0xAARRGGBB, colour 0 see-through); false if there are no icons */
bool g3Icon(int index, uint32_t out[32 * 32]);
extern const char* const g3NatureNames[25];
#endif
