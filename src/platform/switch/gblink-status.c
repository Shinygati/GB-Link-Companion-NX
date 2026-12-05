/* SPDX-License-Identifier: GPL-3.0-only
 * The GBA's status screens while a Pokemon game plays (GBA as a second screen).
 *
 * A port of GB-Link Companion's status.go and gblink_controller.lua: on the PC an mGBA script
 * reads the game and the app draws the GBA's screens; here mGBA runs inside the app, so the game
 * is read straight from the emulator's memory. Hold SELECT on the GBA for its menu:
 *   - Use GBA as controller   - RNG state   - Wild Pokemon (Safari Zone too)
 *   - Trainer's team          - Map location (with the roaming Pokemon)   - Encounter tracker
 * Pokemon Ruby, Sapphire, Emerald, FireRed and LeafGreen: English (every revision) and German
 * Ruby/Sapphire, plus the pokeemerald/pokefirered QoL builds in the tables.
 */
#include "gblink-app.h"
#include "gblink-store.h"

#include <mgba/core/core.h>
#include <mgba/internal/gba/gba.h>

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { G_RUBY, G_SAPPHIRE, G_EMERALD, G_FIRERED, G_LEAFGREEN };
#include "gblink-status-data.h"

static const char* const gameNames[] = {"RUBY", "SAPPHIRE", "EMERALD", "FIRERED", "LEAFGREEN"};

struct Family {
	unsigned flags, hiddenStart, inBattle, roamer, mapsecNone, gridW, gridH;
	const char* region;
	bool frlg;
};
static const struct Family families[] = {
	{0x1220, 0x258, 0x43D, 0x3144, 0x58, 28, 15, "HOENN", false},
	{0x1220, 0x258, 0x43D, 0x3144, 0x58, 28, 15, "HOENN", false},
	{0x1270, 0x1F4, 0x439, 0x31DC, 0xD5, 28, 15, "HOENN", false},
	{0xEE0, 1000, 0x439, 0x30D0, 0xC5, 22, 15, "KANTO", true},
	{0xEE0, 1000, 0x439, 0x30D0, 0xC5, 22, 15, "KANTO", true},
};
enum { MAPSEC_DYNAMIC = 0x57, KANTO_MAPSEC_START = 0x58 };

/* screen layout (proto.h) */
enum {
	COLS = 40, ROWS = 17, BODY_ROWS = 15,
	C_WHITE = 0, C_GREY, C_GREEN, C_RED, C_YELLOW, C_CYAN,
	OP_CLEAR = 1, OP_ROWS, OP_MAP, OP_MARK, OP_LEAVE, OP_SPRITE, OP_IMAGE, OP_IMAGE8, OP_RESTORE,
	SPRITES = 8, MAP_CELL = 8, MAP_TOP = 32,
	K_A = 1, K_B = 2, K_SELECT = 4, K_START = 8, K_RIGHT = 16, K_LEFT = 32, K_UP = 64, K_DOWN = 128,
	K_R = 256, K_L = 512,
};
enum Mode { M_CONTROLLER, M_RNG, M_WILD, M_TRAINER, M_MAP, M_MENU, M_ENCOUNTERS };

static struct mCore* core;
static const struct Ver* V;
static const struct Family* F;
static char gameName[48];
static char problem[160];

static uint8_t r8(uint32_t a) { return core->rawRead8(core, a, -1); }
static uint16_t r16(uint32_t a) { return core->rawRead16(core, a, -1); }
static uint32_t r32(uint32_t a) { return core->rawRead32(core, a, -1); }
static bool isRom(uint32_t a) { return a >= 0x08000000 && a < 0x0A000000; }
static uint64_t nowMs(void) { return armTicksToNs(armGetSystemTick()) / 1000000; }

/* -------------------------------------------------------------------------- text */
/* a game string (0xFF-terminated) as Latin-1 */
static void gstr(uint32_t addr, unsigned max, char* out, size_t size) {
	size_t n = 0;
	out[0] = '\0';
	for (unsigned i = 0; i < max; ++i) {
		const uint8_t c = r8(addr + i);
		if (c == 0xFF)
			break;
		const char* s;
		if (c == 0xFC) { // text colour codes
			++i;
			continue;
		}
		if (c == 0xFD) { // {PLAYER} / {RIVAL}
			const uint8_t p = r8(addr + i + 1);
			s = p == 1 ? "PLAYER" : p == 6 ? "RIVAL" : "";
			++i;
		} else {
			s = charsetIntl[c] ? charsetIntl[c] : "?";
		}
		for (; *s && n + 1 < size; ++s)
			out[n++] = *s;
	}
	out[n] = '\0';
}

static int encodeChar(char c) {
	if (c >= 'A' && c <= 'Z')
		return 0xBB + c - 'A';
	if (c >= 'a' && c <= 'z')
		return 0xD5 + c - 'a';
	if (c >= '0' && c <= '9')
		return 0xA1 + c - '0';
	return 0;
}

static bool romTextAt(uint32_t addr, const char* text) {
	size_t i = 0;
	for (; text[i]; ++i)
		if (r8(addr + i) != encodeChar(text[i]))
			return false;
	return r8(addr + i) == 0xFF;
}

/* --------------------------------------------------------------------------- the game */
static bool matches(const struct Ver* v) {
	const char* species = v->lang == 'D' ? "BISASAM" : "BULBASAUR";
	const char* nature = v->lang == 'D' ? "ROBUST" : "HARDY";
	const uint32_t nat = r32(v->natureNames);
	return romTextAt(v->speciesNames + 11, species) && isRom(nat) && romTextAt(nat, nature);
}


/* ------------------------------------------------------------- ROM hacks: the decomp's .sym */
/* A ROM hack built from pret's decomp (pokeemerald, pokefirered, pokeruby) comes with a .sym
 * that says where every symbol is. Put it beside the ROM (same name, or pokeemerald.sym etc.)
 * and the status screens find the hack's data there instead of at the original addresses. */
static char romPath[512];
static struct Ver symVer;
static char symNote[160];

void gblStatusSetRom(const char* path) { snprintf(romPath, sizeof(romPath), "%s", path ? path : ""); }

struct SymField {
	uint32_t* field;
	const char* names[3];
};

static bool loadSym(const char* path, int game) {
	FILE* f = fopen(path, "r");
	if (!f)
		return false;
	memset(&symVer, 0, sizeof(symVer));
	symVer.key = "sym";
	symVer.game = game;
	symVer.lang = 'E';
	symVer.custom = true;
	symVer.build = "(.sym)";
	struct Ver* v = &symVer;
	const bool emerald = game == G_EMERALD, ruby = game == G_RUBY || game == G_SAPPHIRE;
	const struct SymField fields[] = {
		{&v->rng, {"gRngValue"}},
		{&v->party, {"gPlayerParty"}},
		{&v->enemy, {"gEnemyParty"}},
		{ruby ? &v->sb1 : &v->sb1ptr, {ruby ? "gSaveBlock1" : "gSaveBlock1Ptr"}},
		{ruby ? &v->sb2 : &v->sb2ptr, {ruby ? "gSaveBlock2" : "gSaveBlock2Ptr"}},
		{&v->mapHeader, {"gMapHeader"}},
		{&v->main, {"gMain"}},
		{&v->battleType, {"gBattleTypeFlags"}},
		{&v->opponent, {"gTrainerBattleOpponent_A", "gTrainerBattleOpponent"}},
		{&v->battleMons, {"gBattleMons"}},
		{&v->battleStructPtr, {ruby ? "-" : "gBattleStruct"}},
		{&v->partyIdx, {"gBattlerPartyIndexes", "gBattlePartyID"}},
		{&v->speciesNames, {"gSpeciesNames"}},
		{&v->abilityNames, {"gAbilityNames"}},
		{&v->natureNames, {"gNatureNamePointers", "gNatureNames"}},
		{&v->speciesInfo, {"gSpeciesInfo", "gBaseStats"}},
		{&v->trainers, {"gTrainers"}},
		{&v->classNames, {"gTrainerClassNames"}},
		{&v->mapEntries, {emerald || ruby ? "gRegionMapEntries" : "-"}},
		{&v->mapNames, {emerald || ruby ? "-" : "sMapNames"}},
		{&v->seviiMapsecs, {emerald || ruby ? "-" : "sSeviiMapsecs"}},
		{&v->mapGroups, {"gMapGroups"}},
		{&v->frontPics, {"gMonFrontPicTable"}},
		{&v->palettes, {"gMonPaletteTable"}},
		{&v->shinyPalettes, {"gMonShinyPaletteTable"}},
		{&v->icons, {"gMonIconTable"}},
		{&v->iconPalIdx, {"gMonIconPaletteIndices"}},
		{&v->iconPals, {"gMonIconPaletteTable"}},
		{&v->layoutKanto, {emerald || ruby ? "-" : "sMapSectionLayout_Kanto"}},
		{&v->layoutSevii123, {emerald || ruby ? "-" : "sMapSectionLayout_Sevii123"}},
		{&v->layoutSevii45, {emerald || ruby ? "-" : "sMapSectionLayout_Sevii45"}},
		{&v->layoutSevii67, {emerald || ruby ? "-" : "sMapSectionLayout_Sevii67"}},
		{&v->roamerLoc, {"sRoamerLocation"}},
	};
	const size_t count = sizeof(fields) / sizeof(*fields);
	char line[256];
	while (fgets(line, sizeof(line), f)) {
		// pret's .sym is either "0203bc86 l 00000002 sRoamerLocation" or objdump's own
		// "020249c2 l     O ewram\t00000002 sRoamerLocation": the address first, the name last
		char* end;
		const unsigned long address = strtoul(line, &end, 16);
		if (end == line || (*end != ' ' && *end != '\t'))
			continue;
		size_t n = strlen(line);
		while (n && (line[n - 1] == '\n' || line[n - 1] == '\r' || line[n - 1] == ' ' || line[n - 1] == '\t'))
			line[--n] = '\0';
		const char* name = line + n;
		while (name > end && name[-1] != ' ' && name[-1] != '\t')
			--name;
		if (!*name)
			continue;
		for (size_t i = 0; i < count; ++i)
			for (size_t k = 0; k < 3 && fields[i].names[k]; ++k)
				if (!*fields[i].field && !strcmp(name, fields[i].names[k]))
					*fields[i].field = (uint32_t) address;
	}
	fclose(f);
	// the ones nothing works without
	if (!v->party || !v->speciesNames || !v->natureNames || !v->main || !(v->sb1 || v->sb1ptr))
		return false;
	return true;
}

/* finds a .sym for the ROM: "<rom>.sym", then the decomp's own name beside it */
static bool trySym(int game) {
	if (!romPath[0])
		return false;
	char path[600];
	snprintf(path, sizeof(path), "%s", romPath);
	char* dot = strrchr(path, '.');
	char* slash = strrchr(path, '/');
	if (dot && (!slash || dot > slash)) {
		strcpy(dot, ".sym");
		if (loadSym(path, game)) {
			snprintf(symNote, sizeof(symNote), "%s", slash ? slash + 1 : path);
			return true;
		}
	}
	static const char* const decomp[] = {"pokeruby.sym", "pokesapphire.sym", "pokeemerald.sym", "pokefirered.sym",
	                                      "pokeleafgreen.sym"};
	if (slash) {
		snprintf(slash + 1, sizeof(path) - (slash + 1 - path), "%s", decomp[game]);
		if (loadSym(path, game)) {
			snprintf(symNote, sizeof(symNote), "%s", decomp[game]);
			return true;
		}
	}
	return false;
}

static void detect(void) {
	V = NULL;
	F = NULL;
	problem[0] = '\0';
	char code[5] = {0};
	for (int i = 0; i < 4; ++i)
		code[i] = r8(0x080000AC + i);
	const int rev = r8(0x080000BC);
	char key[8];
	snprintf(key, sizeof(key), "%s%d", code, rev);
	const struct Ver* last = NULL;
	for (size_t i = 0; i < sizeof(versions) / sizeof(*versions); ++i) {
		if (strcmp(versions[i].key, key))
			continue;
		last = &versions[i];
		if (matches(&versions[i])) {
			V = &versions[i];
			break;
		}
	}
	int game = -1;
	if (!strcmp(code, "AXVE")) game = G_RUBY;
	else if (!strcmp(code, "AXPE")) game = G_SAPPHIRE;
	else if (!strcmp(code, "BPEE")) game = G_EMERALD;
	else if (!strcmp(code, "BPRE")) game = G_FIRERED;
	else if (!strcmp(code, "BPGE")) game = G_LEAFGREEN;
	bool symFound = false;
	if (!V && game >= 0 && (symFound = trySym(game)) && matches(&symVer))
		V = &symVer;
	if (!V) {
		if (symFound)
			snprintf(problem, sizeof(problem), "%s doesn't match this ROM (its names aren't where it says). "
			         "Use the .sym from the same build as the ROM.", symNote);
		else if (last || game >= 0)
			snprintf(problem, sizeof(problem), "This looks like a modified %s (a ROM hack): its data isn't where "
			         "the original game keeps it. If it's built from pret's decomp, put its .sym beside the ROM "
			         "with the same name.", gameNames[last ? last->game : game]);
		else
			snprintf(problem, sizeof(problem), "Status screens work with English Pokemon Ruby, Sapphire, Emerald, "
			         "FireRed and LeafGreen (and German Ruby/Sapphire). This is %s rev %d.", code, rev);
		return;
	}
	F = &families[V->game];
	snprintf(gameName, sizeof(gameName), "%s%s%s%s%s", gameNames[V->game], rev ? (rev == 1 ? " v1.1" : " v1.2") : "",
	         V->build[0] ? " " : "", V->build, V->lang == 'D' ? " DE" : "");
}

static uint32_t sb1(void) { return V->sb1 ? V->sb1 : r32(V->sb1ptr); }
static uint32_t sb2(void) { return V->sb2 ? V->sb2 : r32(V->sb2ptr); }
static bool inBattle(void) { return r8(V->main + F->inBattle) & 2; }
static uint32_t battleFlags(void) { return r32(V->battleType); }

/* names (cached) */
static char speciesCache[452][12], abilityCache[80][14], natureCache[25][14], mapsecCache[256][28];
static bool mapsecKnown[256];

static const char* speciesName(unsigned s) {
	if (!s || s > 450)
		return "?";
	if (!speciesCache[s][0])
		gstr(V->speciesNames + 11 * s, 11, speciesCache[s], sizeof(speciesCache[s]));
	return speciesCache[s];
}

static const char* abilityName(unsigned a) {
	if (a >= 80)
		return "?";
	if (!abilityCache[a][0])
		gstr(V->abilityNames + 13 * a, 13, abilityCache[a], sizeof(abilityCache[a]));
	return abilityCache[a];
}

static const char* natureName(unsigned n) {
	n %= 25;
	if (!natureCache[n][0])
		gstr(r32(V->natureNames + 4 * n), 12, natureCache[n], sizeof(natureCache[n]));
	return natureCache[n];
}

static const char* natureEffect(unsigned n) {
	static const char* const stats[] = {"Atk", "Def", "Spe", "SpA", "SpD"};
	static char out[24];
	const unsigned up = n / 5, down = n % 5;
	if (up == down)
		return "neutral";
	snprintf(out, sizeof(out), "+%s -%s", stats[up], stats[down]);
	return out;
}

static const char* mapsecName(unsigned m) {
	if (m > 255)
		return "";
	if (mapsecKnown[m])
		return mapsecCache[m];
	char* n = mapsecCache[m];
	n[0] = '\0';
	if (F->frlg) {
		if (m >= KANTO_MAPSEC_START && m < KANTO_MAPSEC_START + 109 && V->mapNames)
			gstr(r32(V->mapNames + 4 * (m - KANTO_MAPSEC_START)), 24, n, sizeof(mapsecCache[m]));
	} else if (m < F->mapsecNone && V->mapEntries) {
		const uint32_t p = r32(V->mapEntries + 8 * m + 4);
		gstr(p, 24, n, sizeof(mapsecCache[m]));
		// Ruby/Sapphire keep town names as "LITTLEROOT" <end> " TOWN"
		unsigned i = 0;
		while (i < 24 && r8(p + i) != 0xFF)
			++i;
		if (r8(p + i) == 0xFF && r8(p + i + 1) == 0x00) {
			char rest[16];
			gstr(p + i + 1, 12, rest, sizeof(rest));
			strncat(n, rest, sizeof(mapsecCache[m]) - strlen(n) - 1);
		}
	}
	mapsecKnown[m] = true;
	return n;
}

/* --------------------------------------------------------------------------- Pokemon */
static const uint8_t ORDER[24][4] = {
	{0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 1, 3}, {0, 3, 1, 2}, {0, 2, 3, 1}, {0, 3, 2, 1},
	{1, 0, 2, 3}, {1, 0, 3, 2}, {2, 0, 1, 3}, {3, 0, 1, 2}, {2, 0, 3, 1}, {3, 0, 2, 1},
	{1, 2, 0, 3}, {1, 3, 0, 2}, {2, 1, 0, 3}, {3, 1, 0, 2}, {2, 3, 0, 1}, {3, 2, 0, 1},
	{1, 2, 3, 0}, {1, 3, 2, 0}, {2, 1, 3, 0}, {3, 1, 2, 0}, {2, 3, 1, 0}, {3, 2, 1, 0},
};

struct Mon {
	uint32_t pid, otid, status;
	unsigned species, level, hp, maxHP, catchRate, genderRatio, ability, nature;
	unsigned iv[6]; /* HP Atk Def Spe SpA SpD */
	bool egg, shiny;
	char gender;
};

static bool readMon(uint32_t addr, struct Mon* m) {
	const uint32_t pid = r32(addr), otid = r32(addr + 4), key = pid ^ otid;
	uint32_t words[12], sum = 0;
	for (int i = 0; i < 12; ++i) {
		words[i] = r32(addr + 32 + 4 * i) ^ key;
		sum += (words[i] & 0xFFFF) + (words[i] >> 16);
	}
	if ((sum & 0xFFFF) != r16(addr + 28))
		return false;
	const uint8_t* o = ORDER[pid % 24];
	const unsigned growth = 3 * o[0], misc = 3 * o[3];
	const unsigned species = words[growth] & 0xFFFF;
	if (!species || species > 440)
		return false;
	const uint32_t ivw = words[misc + 1];
	memset(m, 0, sizeof(*m));
	m->pid = pid;
	m->otid = otid;
	m->species = species;
	m->egg = (ivw >> 30) & 1;
	for (int i = 0; i < 6; ++i)
		m->iv[i] = (ivw >> (5 * i)) & 31;
	m->status = r32(addr + 80);
	m->level = r8(addr + 84);
	m->hp = r16(addr + 86);
	m->maxHP = r16(addr + 88);
	const uint32_t info = V->speciesInfo + 28 * species;
	m->catchRate = r8(info + 8);
	m->genderRatio = r8(info + 16);
	const unsigned a1 = r8(info + 22), a2 = r8(info + 23);
	m->ability = ((ivw >> 31) & 1) && a2 ? a2 : a1;
	m->nature = pid % 25;
	m->shiny = ((otid >> 16) ^ (otid & 0xFFFF) ^ (pid >> 16) ^ (pid & 0xFFFF)) < 8;
	m->gender = m->genderRatio == 255 ? '-' : m->genderRatio == 254 ? 'F' : m->genderRatio == 0 ? 'M' :
	            (pid & 0xFF) < m->genderRatio ? 'F' : 'M';
	return true;
}

static const char* statusName(uint32_t s) {
	if (s & 7)
		return "Asleep";
	if (s & 0x88)
		return "Poisoned";
	if (s & 0x10)
		return "Burned";
	if (s & 0x20)
		return "Frozen";
	if (s & 0x40)
		return "Paralyzed";
	return "OK";
}

static uint32_t isqrt(uint32_t n) {
	uint32_t r = (uint32_t) sqrt((double) n);
	while (r * r > n)
		--r;
	while ((r + 1) * (r + 1) <= n)
		++r;
	return r;
}

/* the chance (0-1) a ball catches it, the way the games work it out (Cmd_handleballthrow) */
static double catchChance(unsigned rate, unsigned ballX10, unsigned hp, unsigned maxHP, uint32_t status, int* oddsOut) {
	if (!maxHP) {
		*oddsOut = 0;
		return 0;
	}
	int odds = (int) ((rate * ballX10 / 10) * (maxHP * 3 - hp * 2) / (3 * maxHP));
	if (status & 0x27)
		odds *= 2;
	else if (status & 0xD8)
		odds = odds * 15 / 10;
	*oddsOut = odds;
	if (odds > 254)
		return 1;
	if (odds <= 0)
		return 0;
	const uint32_t b = 1048560 / isqrt(isqrt(16711680 / odds));
	const double p = (b > 65536 ? 65536 : b) / 65536.0;
	return p * p * p * p;
}

/* ------------------------------------------------------------------------------- RNG */
#define LC_A UINT32_C(0x41C64E6D)
#define LC_C UINT32_C(0x00006073)
static uint32_t JA[32], JC[32];

static uint32_t distanceOf(uint32_t from, uint32_t to) {
	uint32_t d = 0, s = from;
	for (int i = 0; i < 32; ++i) {
		const uint32_t bit = UINT32_C(1) << i;
		if ((s ^ to) & bit) {
			s = JA[i] * s + JC[i];
			d |= bit;
		}
	}
	return d;
}

static uint32_t nextSeed(uint32_t x) { return LC_A * x + LC_C; }

enum { ORIGIN_SURE = 8000 };
static struct {
	bool havePrev, haveOrigin, haveStart, searching, haveBest;
	uint32_t prev, origin, start, target, best, bestD, search;
	uint32_t lastDelta, rateFrames, rateAdv;
	double rate;
	int retail; /* -1 not checked */
	bool fixed;
	uint32_t fixedSeed;
} rng;

static struct {
	bool on, found;
	uint32_t base, tsv, frame, seed, foundFrame, pid;
	unsigned ivs[6];
} hunt;

static struct {
	uint32_t pid, x, nx, steps, frame;
	bool on, haveNx, done, haveFrame;
} origin;

static void searchOrigin(void) {
	for (int i = 0; i < 512; ++i) {
		const uint32_t d = distanceOf(rng.search, rng.target);
		if (!rng.haveBest || d < rng.bestD) {
			rng.best = rng.search;
			rng.bestD = d;
			rng.haveBest = true;
		}
		if (++rng.search > 0xFFFF) {
			if (rng.best == 0x6073)
				rng.best = 0; // seed 0's first advance is a 16-bit value too
			if (rng.bestD <= ORIGIN_SURE) {
				rng.origin = rng.best;
				rng.haveOrigin = true;
			}
			rng.searching = false;
			return;
		}
	}
}

static void startSearch(uint32_t cur) {
	rng.searching = true;
	rng.search = 0;
	rng.target = cur;
	rng.haveBest = false;
	rng.haveOrigin = false;
}

static bool trainerXor(uint32_t* tsv) {
	const uint32_t s = sb2();
	if (s < 0x02000000 || s >= 0x03008000)
		return false;
	const uint16_t tid = r16(s + 0x0A), sid = r16(s + 0x0C);
	if (!tid && !sid)
		return false;
	*tsv = tid ^ sid;
	return true;
}

static void shinyHunt(uint32_t cur) {
	uint32_t tsv;
	const bool haveBase = rng.haveOrigin || rng.haveStart;
	if (!trainerXor(&tsv) || !haveBase) {
		hunt.on = false;
		return;
	}
	const uint32_t base = rng.haveOrigin ? rng.origin : rng.start;
	const uint32_t now = distanceOf(base, cur);
	if (!hunt.on || hunt.base != base || hunt.tsv != tsv || (hunt.found && hunt.foundFrame <= now) ||
	    (!hunt.found && hunt.frame <= now)) {
		hunt.on = true;
		hunt.found = false;
		hunt.base = base;
		hunt.tsv = tsv;
		hunt.frame = now + 1;
		hunt.seed = nextSeed(cur);
	}
	if (hunt.found)
		return;
	uint32_t f = hunt.frame, x = hunt.seed;
	for (int i = 0; i < 4000; ++i) {
		const uint32_t r1 = nextSeed(x), r2 = nextSeed(r1);
		const uint32_t lo = r1 >> 16, hi = r2 >> 16;
		if ((tsv ^ lo ^ hi) < 8) {
			const uint32_t r3 = nextSeed(r2), r4 = nextSeed(r3);
			const uint32_t a = r3 >> 16, b = r4 >> 16;
			hunt.found = true;
			hunt.foundFrame = f;
			hunt.pid = hi << 16 | lo;
			const unsigned ivs[6] = {a & 31, (a >> 5) & 31, (a >> 10) & 31, (b >> 5) & 31, (b >> 10) & 31, b & 31};
			memcpy(hunt.ivs, ivs, sizeof(ivs));
			break;
		}
		f += 1;
		x = r1;
	}
	hunt.frame = f;
	hunt.seed = x;
}

/* the frame (advance) a wild Pokemon was made on: stepping the RNG back to its personality */
static bool findOrigin(uint32_t pid, uint32_t* frame) {
	if (V->custom)
		return false;
	if (!origin.on || origin.pid != pid) {
		memset(&origin, 0, sizeof(origin));
		origin.on = true;
		origin.pid = pid;
		origin.x = r32(V->rng);
	}
	if (origin.done) {
		*frame = origin.frame;
		return origin.haveFrame;
	}
	const uint32_t lo = pid & 0xFFFF, hi = pid >> 16;
	uint32_t x = origin.x, nx = origin.nx;
	bool haveNx = origin.haveNx;
	for (int i = 0; i < 20000; ++i) {
		const uint32_t px = UINT32_C(0xEEB9EB65) * x + UINT32_C(0x0A3561A1);
		if (haveNx && (x >> 16) == lo && (nx >> 16) == hi) {
			const bool haveBase = rng.haveOrigin || rng.haveStart;
			origin.done = true;
			origin.haveFrame = haveBase;
			origin.frame = haveBase ? distanceOf(rng.haveOrigin ? rng.origin : rng.start, px) : 0;
			*frame = origin.frame;
			return origin.haveFrame;
		}
		nx = x;
		haveNx = true;
		x = px;
		if (++origin.steps > 4000000) {
			origin.done = true;
			return false;
		}
	}
	origin.x = x;
	origin.nx = nx;
	origin.haveNx = haveNx;
	return false;
}

/* Pokemon Emerald (the original) never seeds its RNG: give it a random 16-bit seed, as pret's
 * BUGFIX does, while it's still on the seed-0 path. Only the unmodified retail game. */
static bool fixEmeraldSeed(uint32_t cur) {
	if (!gblSettings.emeraldSeedFix || V->custom || V->game != G_EMERALD || rng.fixed)
		return false;
	if (rng.retail < 0) {
		const struct GBA* gba = core->board;
		rng.retail = gba->romCrc32 == UINT32_C(0x1F1C08FB);
	}
	if (!rng.retail)
		return false;
	const uint32_t cb2 = r32(V->main + 4);
	if (!isRom(cb2) || distanceOf(0, cur) > 200000)
		return false;
	uint32_t seed = (armGetSystemTick() ^ (armGetSystemTick() >> 17)) & 0xFFFF;
	if (!seed)
		seed = 1;
	core->rawWrite32(core, V->rng, -1, seed);
	rng.prev = rng.start = rng.origin = seed;
	rng.havePrev = rng.haveStart = rng.haveOrigin = true;
	rng.searching = false;
	rng.lastDelta = 0;
	rng.fixed = true;
	rng.fixedSeed = seed;
	hunt.on = false;
	return true;
}

static void rngFrame(void) {
	const uint32_t cur = r32(V->rng);
	if (fixEmeraldSeed(cur))
		return;
	if (rng.havePrev) {
		uint32_t d = distanceOf(rng.prev, cur);
		if (d > 50000) { // reseeded: find the new starting seed
			startSearch(cur);
			rng.start = cur;
			rng.haveStart = true;
			d = 0;
		}
		rng.lastDelta = d;
		rng.rateFrames += 1;
		rng.rateAdv += d;
		if (rng.rateFrames >= 60) {
			rng.rate = (double) rng.rateAdv / rng.rateFrames;
			rng.rateFrames = rng.rateAdv = 0;
		}
	} else {
		startSearch(cur);
		rng.start = cur;
		rng.haveStart = true;
	}
	rng.prev = cur;
	rng.havePrev = true;
	if (rng.searching)
		searchOrigin();
	shinyHunt(cur);
}

/* ------------------------------------------------------------------------- pictures */
struct Sprite {
	int slot, col, line, w, h;
	size_t size;
	uint8_t data[32 + 2048];
};

static bool lz77(uint32_t addr, uint8_t* out, size_t limit, size_t* length) {
	const uint32_t hdr = r32(addr);
	if ((hdr & 0xFF) != 0x10)
		return false;
	size_t size = hdr >> 8;
	if (size > limit)
		size = limit;
	size_t n = 0;
	uint32_t src = addr + 4;
	while (n < size) {
		const uint8_t flags = r8(src++);
		for (int bit = 7; bit >= 0 && n < size; --bit) {
			if (!(flags & (1 << bit))) {
				out[n++] = r8(src++);
			} else {
				const uint8_t b1 = r8(src), b2 = r8(src + 1);
				src += 2;
				const unsigned len = (b1 >> 4) + 3, disp = ((b1 & 0xF) << 8 | b2) + 1;
				for (unsigned k = 0; k < len && n < size; ++k, ++n)
					out[n] = n >= disp ? out[n - disp] : 0;
			}
		}
	}
	*length = n;
	return true;
}

static bool frontSprite(struct Sprite* s, unsigned species, bool shiny) {
	const uint32_t pic = r32(V->frontPics + 8 * species);
	const uint32_t pal = r32((shiny ? V->shinyPalettes : V->palettes) + 8 * species);
	size_t nt = 0, nc = 0;
	if (!isRom(pic) || !isRom(pal) || !lz77(pal, s->data, 32, &nc) || nc != 32 ||
	    !lz77(pic, s->data + 32, 2048, &nt) || nt != 2048)
		return false;
	s->size = 32 + 2048;
	s->w = s->h = 64;
	return true;
}

static bool iconSprite(struct Sprite* s, unsigned species) {
	const uint32_t tiles = r32(V->icons + 4 * species);
	const unsigned idx = r8(V->iconPalIdx + species);
	const uint32_t pal = idx < 6 ? r32(V->iconPals + 8 * idx) : 0;
	if (!isRom(tiles) || !isRom(pal))
		return false;
	for (int i = 0; i < 32; ++i)
		s->data[i] = r8(pal + i);
	for (int i = 0; i < 512; ++i)
		s->data[32 + i] = r8(tiles + i);
	s->size = 32 + 512;
	s->w = s->h = 32;
	return true;
}

/* ---------------------------------------------------------------------------- screens */
enum { MAX_LINES = 48, MAX_SPRITES = 7 };
struct Line {
	int color;
	char text[COLS * 2 + 1];
};
struct Grid {
	int w, h, px, py;
	uint8_t cells[28 * 15];
};
struct Screen {
	int count;
	struct Line lines[MAX_LINES];
	int sprites;
	struct Sprite sprite[MAX_SPRITES];
	bool haveGrid;
	struct Grid grid;
};
static struct Screen scr;

static void add(int color, const char* format, ...) {
	if (scr.count >= MAX_LINES)
		return;
	struct Line* l = &scr.lines[scr.count++];
	l->color = color;
	va_list args;
	va_start(args, format);
	vsnprintf(l->text, sizeof(l->text), format, args);
	va_end(args);
}

static void title(const char* left) {
	add(C_CYAN, "%-*.*s %s", (int) (COLS - strlen(gameName) - 1), (int) (COLS - strlen(gameName) - 1), left, gameName);
}

static const char* commas(uint64_t n) {
	static char bufs[4][32];
	static int which;
	char* out = bufs[which++ & 3];
	char digits[32];
	snprintf(digits, sizeof(digits), "%llu", (unsigned long long) n);
	const int len = strlen(digits);
	int o = 0;
	for (int i = 0; i < len; ++i) {
		if (i && (len - i) % 3 == 0)
			out[o++] = ',';
		out[o++] = digits[i];
	}
	out[o] = '\0';
	return out;
}

static void rngScreen(void) {
	title("RNG STATE");
	if (V->custom) {
		add(C_GREY, "");
		add(C_GREY, "Not shown for this build.");
		return;
	}
	const uint32_t cur = r32(V->rng);
	add(C_GREY, "");
	add(C_WHITE, "%-16s%08X", "Current seed", cur);
	if (rng.haveOrigin) {
		add(C_WHITE, "%-16s%04X%s", "Initial seed", rng.origin, rng.fixed && rng.fixedSeed == rng.origin ? "  *" : "");
		add(C_WHITE, "%-16s%s", "Advances", commas(distanceOf(rng.origin, cur)));
	} else if (rng.searching) {
		add(C_GREY, "%-16s%s", "Initial seed", "finding it...");
		add(C_GREY, "%-16s-", "Advances");
	} else {
		add(C_GREY, "%-16s%s", "Initial seed", "unknown (seeded too long");
		add(C_GREY, "%16s%s", "", "before the game was read)");
		add(C_WHITE, "%-16s%s since the game started", "Advances", commas(distanceOf(rng.start, cur)));
	}
	const uint32_t now = distanceOf(rng.haveOrigin ? rng.origin : rng.start, cur);
	if (hunt.on && hunt.found) {
		const uint32_t left = hunt.foundFrame - now;
		add(left <= 600 ? C_YELLOW : C_GREEN, "%-16s%-12sin %s", "Next shiny", commas(hunt.foundFrame), commas(left));
		add(C_WHITE, "%16s%s  PID %08X", "", natureName(hunt.pid % 25), hunt.pid);
		const unsigned* iv = hunt.ivs;
		add(iv[0] + iv[1] + iv[2] + iv[3] + iv[4] + iv[5] == 186 ? C_GREEN : C_GREY, "%16sIV %u/%u/%u/%u/%u/%u", "",
		    iv[0], iv[1], iv[2], iv[3], iv[4], iv[5]);
	} else {
		add(C_GREY, "%-16s%s", "Next shiny", hunt.on ? "searching..." : "load a save first");
		add(C_GREY, "");
		add(C_GREY, "");
	}
	add(C_WHITE, "%-16s+%u", "Last frame", rng.lastDelta);
	add(C_WHITE, "%-16s%.2f  (last second)", "Per frame", rng.rate);
	add(C_WHITE, "%-16s%s  (game's counter)", "Frames", commas(r32(V->main + 0x24)));
	add(C_GREY, "");
	if (rng.fixed && rng.fixedSeed == rng.origin)
		add(C_GREY, "* Seed set by GB-Link Companion");
	else
		add(C_GREY, "");
	add(C_GREY, "Frames count the advances from the seed.");
}

static void ivLines(const struct Mon* m) {
	add(C_GREY, "IV  HP Atk Def SpA SpD Spe");
	const unsigned* iv = m->iv; /* HP Atk Def Spe SpA SpD */
	const bool perfect = iv[0] + iv[1] + iv[2] + iv[3] + iv[4] + iv[5] == 186;
	add(perfect ? C_GREEN : C_WHITE, "   %3u %3u %3u %3u %3u %3u", iv[0], iv[1], iv[2], iv[4], iv[5], iv[3]);
}

static void monHead(const struct Mon* m) {
	add(m->shiny ? C_YELLOW : C_WHITE, "%s Lv%u %c%s", speciesName(m->species), m->level, m->gender, m->shiny ? " SHINY" : "");
	add(C_WHITE, "%s (%s)", natureName(m->nature), natureEffect(m->nature));
	add(C_WHITE, "%s", abilityName(m->ability));
	ivLines(m);
}

static void wildFrameLine(const struct Mon* m) {
	if (V->custom) {
		add(C_GREY, "");
		return;
	}
	uint32_t f;
	if (findOrigin(m->pid, &f))
		add(C_CYAN, "Frame %s  (the advance it was made on)", commas(f));
	else if (origin.done)
		add(C_GREY, "Frame: not found (made too long ago)");
	else
		add(C_GREY, "Frame: finding it...");
}

static void addSprite(int slot, int col, int line, bool front, unsigned species, bool shiny) {
	if (scr.sprites >= MAX_SPRITES)
		return;
	struct Sprite* s = &scr.sprite[scr.sprites];
	const bool ok = front ? frontSprite(s, species, shiny) : iconSprite(s, species);
	if (!ok)
		return;
	s->slot = slot;
	s->col = col;
	s->line = line;
	++scr.sprites;
}

static struct Mon lastWild;
static bool haveLastWild, wildSafari;

static const char* pct(double p) {
	static char bufs[4][12];
	static int which;
	char* out = bufs[which++ & 3];
	if (p >= 0.9995)
		return "100%";
	snprintf(out, 12, "%.1f%%", p * 100);
	return out;
}

static void safariScreen(const struct Mon* m, bool live) {
	add(live ? C_GREEN : C_GREY, live ? "In the Safari Zone" : "Last one seen (not in battle now)");
	monHead(m);
	add(C_GREY, "PID %08X", m->pid);
	wildFrameLine(m);
	addSprite(0, 29, 3, true, m->species, m->shiny);
	uint32_t base = V->battleStructPtr ? r32(V->battleStructPtr) + 0x79 : 0x02016086;
	if (!live || base < 0x02000000 || base >= 0x02040000) {
		add(C_WHITE, "Catch rate %u", m->catchRate);
		return;
	}
	const unsigned c1 = r8(base), c2 = r8(base + 1), escape = r8(base + 2), catchF = r8(base + 3);
	int odds;
	const double chance = catchChance((catchF * 1275 / 100) & 0xFF, 15, 1, 1, 0, &odds);
	unsigned flee = escape;
	if (F->frlg)
		flee = c1 ? (escape * 2 > 20 ? 20 : escape * 2) : c2 ? (escape / 4 ? escape / 4 : 1) : escape;
	flee = flee * 5 > 100 ? 100 : flee * 5;
	add(C_CYAN, "%-13s%s   (catch factor %u)", "Safari Ball", pct(chance), catchF);
	add(flee >= 50 ? C_RED : C_YELLOW, "%-13s%u%% each turn   (factor %u)", "Flee chance", flee, escape);
	if (F->frlg) {
		char a[24], b[24];
		snprintf(a, sizeof(a), c1 ? "%u turns left" : "none", c1);
		snprintf(b, sizeof(b), c2 ? "%u turns left" : "none", c2);
		add(C_GREY, "Rock: %s   Bait: %s", a, b);
	} else {
		add(C_GREY, "Went near %u times   Pokeblocks thrown %u", c1, c2);
	}
}

static void wildScreen(void) {
	title("WILD POKEMON");
	const bool live = inBattle() && !(battleFlags() & 0x8);
	struct Mon m;
	if (live && readMon(V->enemy, &m)) {
		lastWild = m;
		haveLastWild = true;
	}
	if (!haveLastWild) {
		add(C_GREY, "");
		add(C_GREY, "No wild Pokemon yet.");
		add(C_GREY, "It shows here as soon as one appears.");
		return;
	}
	m = lastWild;
	unsigned hp = m.hp, maxHP = m.maxHP;
	uint32_t status = m.status;
	if (live) { // the battler has the up-to-date HP and status
		const uint32_t b = V->battleMons + 0x58;
		if (r16(b) == m.species) {
			hp = r16(b + 0x28);
			maxHP = r16(b + 0x2C);
			status = r32(b + 0x4C);
		}
	}
	if (live)
		wildSafari = battleFlags() & 0x80;
	if (wildSafari) {
		snprintf(scr.lines[0].text, sizeof(scr.lines[0].text), "%-*s %s", (int) (COLS - strlen(gameName) - 1),
		         "SAFARI POKEMON", gameName);
		safariScreen(&m, live);
		return;
	}
	add(live ? C_GREEN : C_GREY, live ? "In battle" : "Last one seen (not in battle now)");
	monHead(&m);
	add(C_WHITE, "HP %u/%u  %s", hp, maxHP, statusName(status));
	add(C_GREY, "PID %08X", m.pid);
	wildFrameLine(&m);
	int now;
	catchChance(m.catchRate, 10, hp, maxHP, status, &now);
	char why[64] = "";
	if (maxHP)
		snprintf(why, sizeof(why), "HP %u%%", hp * 100 / maxHP);
	if (status & 0x27)
		snprintf(why + strlen(why), sizeof(why) - strlen(why), ", %s x2", statusName(status));
	else if (status & 0xD8)
		snprintf(why + strlen(why), sizeof(why) - strlen(why), ", %s x1.5", statusName(status));
	add(C_WHITE, "Catch rate %u -> %d right now", m.catchRate, now);
	add(C_GREY, "  (%s%s", why, now > 254 ? "; 255+ = sure catch)" : ")");
	int o;
	char poke[12], great[12];
	snprintf(poke, sizeof(poke), "%s", pct(catchChance(m.catchRate, 10, hp, maxHP, status, &o)));
	snprintf(great, sizeof(great), "%s", pct(catchChance(m.catchRate, 15, hp, maxHP, status, &o)));
	add(C_CYAN, " Poke %-6sGreat %-6sUltra %s", poke, great, pct(catchChance(m.catchRate, 20, hp, maxHP, status, &o)));
	add(C_GREY, " Chance of a catch per throw, right now");
	addSprite(0, 29, 3, true, m.species, m.shiny);
}

static struct {
	bool have;
	char name[40];
	int count;
	struct Mon mons[6];
	bool present[6], out[6];
} lastTrainer;

static void trainerScreen(void) {
	title("TRAINER'S TEAM");
	const bool live = inBattle() && (battleFlags() & 0x8);
	if (live) {
		lastTrainer.have = true;
		for (int i = 0; i < 6; ++i)
			lastTrainer.present[i] = readMon(V->enemy + 100 * i, &lastTrainer.mons[i]);
		const unsigned opp = r16(V->opponent);
		const uint32_t t = V->trainers + 40 * opp;
		char name[16], cls[16];
		gstr(t + 4, 12, name, sizeof(name));
		gstr(V->classNames + 13 * r8(t + 1), 13, cls, sizeof(cls));
		snprintf(lastTrainer.name, sizeof(lastTrainer.name), "%s%s%s", cls, cls[0] ? " " : "", name);
		memset(lastTrainer.out, 0, sizeof(lastTrainer.out));
		const unsigned o1 = r8(V->partyIdx + 2), o3 = r8(V->partyIdx + 6);
		if (o1 < 6)
			lastTrainer.out[o1] = true;
		if ((battleFlags() & 1) && o3 < 6)
			lastTrainer.out[o3] = true;
	}
	if (!lastTrainer.have) {
		add(C_GREY, "");
		add(C_GREY, "No trainer battle yet.");
		add(C_GREY, "The whole team shows here, including");
		add(C_GREY, "Pokemon that haven't been sent out.");
		return;
	}
	int n = 0;
	for (int i = 0; i < 6; ++i)
		n += lastTrainer.present[i];
	char count[16];
	snprintf(count, sizeof(count), "%d Pokemon", n);
	add(live ? C_GREEN : C_GREY, "%-28.28s%12s", lastTrainer.name, count);
	if (!live)
		add(C_GREY, "(last trainer battle)");
	for (int i = 0; i < 6; ++i) {
		if (!lastTrainer.present[i])
			continue;
		const struct Mon* m = &lastTrainer.mons[i];
		const bool fainted = !m->hp;
		const char* tag = fainted ? "fainted" : lastTrainer.out[i] && live ? "OUT" : "";
		addSprite(i + 1, 34, scr.count + 1, false, m->species, false);
		char lv[8];
		snprintf(lv, sizeof(lv), "Lv%u", m->level);
		add(fainted ? C_GREY : m->shiny ? C_YELLOW : C_WHITE, "%d %-11.11s%-6s%c%s  %s", i + 1, speciesName(m->species),
		    lv, m->gender, m->shiny ? " SHINY" : "", tag);
		add(C_WHITE, "  %-9.9s%s", natureName(m->nature), abilityName(m->ability));
		char hp[16];
		snprintf(hp, sizeof(hp), "%u/%u", m->hp, m->maxHP);
		add(C_WHITE, "  HP %-9sPID %08X", hp, m->pid);
		add(C_GREY, "  IV %u/%u/%u/%u/%u/%u", m->iv[0], m->iv[1], m->iv[2], m->iv[4], m->iv[5], m->iv[3]);
	}
	add(C_GREY, "IV: HP/Atk/Def/SpA/SpD/Spe");
}

/* ----------------------------------------------------------------------------- the map */
static int cellType(unsigned m) {
	if (!mapsecName(m)[0])
		return 0;
	if ((m >= 0x10 && m <= 0x31) || (m >= 0x63 && m <= 0x7D))
		return 1; // routes
	if (m <= 0x0F || (m >= 0x58 && m <= 0x62) || (m >= 0x8F && m <= 0x95) || m == 0x47 || m == 0x49 || m == 0xA3 || m == 0xBB)
		return 2; // towns, cities, islands
	return 3;
}

struct Rect {
	int x, y, w, h;
	bool on;
};
static struct {
	bool built;
	uint8_t cells[28 * 15];
	int16_t sec[28 * 15];
	struct Rect rects[MAPSEC_DYNAMIC];
} hoenn;

static void hoennGrid(void) {
	if (hoenn.built)
		return;
	hoenn.built = true;
	memset(hoenn.cells, 0, sizeof(hoenn.cells));
	for (int i = 0; i < 28 * 15; ++i)
		hoenn.sec[i] = -1;
	for (unsigned m = 0; m < MAPSEC_DYNAMIC; ++m) {
		const uint32_t e = V->mapEntries + 8 * m;
		const int x = r8(e), y = r8(e + 1), w = r8(e + 2), h = r8(e + 3);
		if (w > 0 && h > 0 && w <= (int) F->gridW && h <= (int) F->gridH)
			hoenn.rects[m] = (struct Rect) {x, y, w, h, true};
	}
	for (int pass = 1; pass <= 3; ++pass) { // routes, then places, then towns on top
		for (unsigned m = 0; m < MAPSEC_DYNAMIC; ++m) {
			const struct Rect* r = &hoenn.rects[m];
			const int t = cellType(m);
			if (!r->on || !((pass == 1 && t == 1) || (pass == 2 && t == 3) || (pass == 3 && t == 2)))
				continue;
			for (int yy = r->y; yy < r->y + r->h; ++yy)
				for (int xx = r->x; xx < r->x + r->w; ++xx)
					if (xx < (int) F->gridW && yy < (int) F->gridH) {
						hoenn.cells[yy * F->gridW + xx] = t;
						hoenn.sec[yy * F->gridW + xx] = m;
					}
		}
	}
}

static struct {
	bool built;
	uint8_t cells[22 * 15];
	int16_t sec[22 * 15];
} frlg[5];

static uint32_t frlgLayout(int region) {
	return region == 1 ? V->layoutKanto : region == 2 ? V->layoutSevii123 : region == 3 ? V->layoutSevii45 :
	       region == 4 ? V->layoutSevii67 : 0;
}

static void frlgGrid(int region) {
	if (frlg[region].built)
		return;
	frlg[region].built = true;
	const uint32_t base = frlgLayout(region);
	memset(frlg[region].cells, 0, sizeof(frlg[region].cells));
	for (int i = 0; i < 22 * 15; ++i)
		frlg[region].sec[i] = -1;
	if (!isRom(base))
		return;
	const unsigned W = F->gridW, H = F->gridH;
	for (int layer = 1; layer >= 0; --layer) { // layer 1: dungeons, under layer 0
		for (unsigned y = 0; y < H; ++y)
			for (unsigned x = 0; x < W; ++x) {
				const unsigned m = r8(base + layer * W * H + y * W + x);
				const unsigned i = y * W + x;
				if (m != F->mapsecNone && (layer == 0 || !frlg[region].cells[i])) {
					frlg[region].cells[i] = cellType(m);
					frlg[region].sec[i] = m;
				}
			}
	}
}

static bool frlgHas(int region, unsigned mapsec) {
	frlgGrid(region);
	for (unsigned i = 0; i < F->gridW * F->gridH; ++i)
		if (frlg[region].sec[i] == (int) mapsec)
			return true;
	return false;
}

static int frlgRegion(unsigned mapsec) {
	if (isRom(V->seviiMapsecs)) {
		for (int r = 1; r <= 3; ++r)
			for (int i = 0; i < 30; ++i) {
				const unsigned m = r8(V->seviiMapsecs + 30 * (r - 1) + i);
				if (m == F->mapsecNone)
					break;
				if (m == mapsec)
					return r + 1;
			}
	}
	if (V->layoutKanto && frlgHas(1, mapsec))
		return 1;
	for (int r = 2; r <= 4; ++r)
		if (frlgLayout(r) && frlgHas(r, mapsec))
			return r;
	return 1;
}

/* trainers and hidden items of every place, from every map's events (built once) */
enum { TRAINER_FLAGS_START = 0x500, MAX_PER_PLACE = 48 };
struct Place {
	uint16_t trainers[MAX_PER_PLACE], items[MAX_PER_PLACE];
	uint8_t nTrainers, nItems;
};
static struct Place* places;

static int findTrainer(uint32_t script, bool isTrainer) {
	if (!isRom(script))
		return -1;
	for (int j = 0; j <= (isTrainer ? 40 : 0); ++j) {
		if (r8(script + j) == 0x5C) {
			const unsigned kind = r8(script + j + 1), id = r16(script + j + 2);
			if (kind <= 8 && id > 0 && id < 1000)
				return id;
		}
	}
	return -1;
}

static void addUnique(uint16_t* list, uint8_t* n, uint16_t v) {
	for (unsigned i = 0; i < *n; ++i)
		if (list[i] == v)
			return;
	if (*n < MAX_PER_PLACE)
		list[(*n)++] = v;
}

static void buildIndex(void) {
	places = calloc(256, sizeof(struct Place));
	if (!places || !V->mapGroups)
		return;
	uint32_t groups[64];
	int ng = 0;
	const uint32_t tbl = V->mapGroups;
	for (int i = 0; i < 64; ++i) {
		const uint32_t p = r32(tbl + 4 * i);
		if (p < 0x08000000 || p >= tbl)
			break;
		groups[ng++] = p;
	}
	for (int g = 0; g < ng; ++g) {
		uint32_t stop = tbl; // a group's list ends where the next one starts
		for (int o = 0; o < ng; ++o)
			if (groups[o] > groups[g] && groups[o] < stop)
				stop = groups[o];
		for (uint32_t a = groups[g]; a + 4 <= stop; a += 4) {
			const uint32_t hdr = r32(a);
			const uint32_t ev = isRom(hdr) ? r32(hdr + 4) : 0;
			if (!isRom(ev))
				continue;
			struct Place* p = &places[r8(hdr + 0x14)];
			const uint32_t objs = r32(ev + 4), bgs = r32(ev + 16);
			for (unsigned k = 0; k < r8(ev); ++k) {
				const uint32_t o = objs + 24 * k;
				if (F->frlg && r8(o + 2))
					continue; // FRLG: clones of objects on next maps
				const int id = findTrainer(r32(o + 0x10), r16(o + 0x0C) != 0);
				if (id >= 0)
					addUnique(p->trainers, &p->nTrainers, id);
			}
			for (unsigned k = 0; k < r8(ev + 3); ++k) {
				const uint32_t b = bgs + 12 * k;
				if (r8(b + 5) == 7) { // a hidden item
					const unsigned flag = F->frlg ? ((r32(b + 8) >> 16) & 0xFF) + F->hiddenStart : r16(b + 0x0A) + F->hiddenStart;
					addUnique(p->items, &p->nItems, flag);
				}
			}
		}
	}
}

static bool flagSet(unsigned flag) {
	return (r8(sb1() + F->flags + (flag >> 3)) >> (flag & 7)) & 1;
}

static void placeCounts(unsigned m) {
	if (!V->mapGroups) {
		add(C_GREY, "");
		return;
	}
	if (!places)
		buildIndex();
	unsigned tl = 0, tt = 0, il = 0, it = 0;
	if (places && m < 256) {
		const struct Place* p = &places[m];
		tt = p->nTrainers;
		it = p->nItems;
		for (unsigned i = 0; i < p->nTrainers; ++i)
			tl += !flagSet(TRAINER_FLAGS_START + p->trainers[i]);
		for (unsigned i = 0; i < p->nItems; ++i)
			il += !flagSet(p->items[i]);
	}
	char a[16], b[16];
	if (tt)
		snprintf(a, sizeof(a), "%u/%u", tl, tt);
	else
		snprintf(a, sizeof(a), "-");
	if (it)
		snprintf(b, sizeof(b), "%u/%u", il, it);
	else
		snprintf(b, sizeof(b), "-");
	add(tl + il ? C_WHITE : C_GREEN, "Trainers: %s  Items: %s", a, b);
}

/* the roaming Pokemon: species, level and the place it's in, or false */
static bool findRoamer(unsigned* species, unsigned* level, unsigned* mapsec) {
	if (!V->roamerLoc || !V->mapGroups)
		return false;
	const uint32_t s = sb1();
	if (s < 0x02000000 || s >= 0x02040000)
		return false;
	const uint32_t r = s + F->roamer;
	*species = r16(r + 8);
	*level = r8(r + 0x0C);
	if (r8(r + 0x13) != 1 || !*species || *species > 450 || !*level || *level > 100 || !r16(r + 0x0A))
		return false;
	const unsigned group = r8(V->roamerLoc), num = r8(V->roamerLoc + 1);
	const uint32_t list = r32(V->mapGroups + 4 * group);
	if (!isRom(list))
		return false;
	const uint32_t hdr = r32(list + 4 * num);
	if (!isRom(hdr))
		return false;
	*mapsec = r8(hdr + 0x14);
	return true;
}

static struct {
	bool on;
	int x, y;
} cursor;

static void mapScreen(void) {
	const uint32_t s1 = sb1();
	int px = (int16_t) r16(s1), py = (int16_t) r16(s1 + 2);
	const unsigned mapsec = r8(V->mapHeader + 0x14), mapType = r8(V->mapHeader + 0x17);
	const uint32_t layout = r32(V->mapHeader);
	int mw = 1, mh = 1;
	if (isRom(layout)) {
		mw = r32(layout);
		mh = r32(layout + 4);
	}
	const char* name = mapsec != MAPSEC_DYNAMIC ? mapsecName(mapsec) : "";
	const bool outdoors = mapType == 1 || mapType == 2 || mapType == 3 || mapType == 5 || mapType == 6;
	const unsigned W = F->gridW, H = F->gridH;
	struct Grid* g = &scr.grid;
	g->w = W;
	g->h = H;
	g->px = g->py = 255;
	const int16_t* sec;
	const char* region = F->region;
	static const char* const frlgRegions[] = {"", "KANTO", "ONE-THREE ISLAND", "FOUR-FIVE ISLAND", "SIX-SEVEN ISLAND"};
	int reg = 0;
#define SCALE(v, size, n) ((size) <= 0 ? 0 : (v) * (n) / (size) < 0 ? 0 : (v) * (n) / (size) >= (n) ? (n) - 1 : (v) * (n) / (size))
	if (F->frlg) {
		reg = frlgRegion(mapsec);
		region = frlgRegions[reg];
		frlgGrid(reg);
		memcpy(g->cells, frlg[reg].cells, W * H);
		sec = frlg[reg].sec;
		int x0 = 99, y0 = 99, x1 = -1, y1 = -1;
		for (unsigned i = 0; i < W * H; ++i) {
			if (sec[i] == (int) mapsec) {
				g->cells[i] = 4;
				const int x = i % W, y = i / W;
				x0 = x < x0 ? x : x0;
				y0 = y < y0 ? y : y0;
				x1 = x > x1 ? x : x1;
				y1 = y > y1 ? y : y1;
			}
		}
		if (x1 >= 0) {
			int tx = x0 + (x1 - x0) / 2, ty = y0 + (y1 - y0) / 2;
			if (outdoors) {
				tx = x0 + SCALE(px, mw, x1 - x0 + 1);
				ty = y0 + SCALE(py, mh, y1 - y0 + 1);
			}
			int best = -1, bd = 1 << 30; // the nearest cell that's part of this place
			for (unsigned i = 0; i < W * H; ++i) {
				if (sec[i] != (int) mapsec)
					continue;
				const int dx = (int) (i % W) - tx, dy = (int) (i / W) - ty;
				if (dx * dx + dy * dy < bd) {
					bd = dx * dx + dy * dy;
					best = i;
				}
			}
			g->px = best % W;
			g->py = best / W;
		}
	} else {
		hoennGrid();
		memcpy(g->cells, hoenn.cells, W * H);
		sec = hoenn.sec;
		if (mapsec < MAPSEC_DYNAMIC && hoenn.rects[mapsec].on) {
			const struct Rect* r = &hoenn.rects[mapsec];
			for (int yy = r->y; yy < r->y + r->h; ++yy)
				for (int xx = r->x; xx < r->x + r->w; ++xx)
					if (xx < (int) W && yy < (int) H)
						g->cells[yy * W + xx] = 4;
			g->px = r->x + (r->w - 1) / 2;
			g->py = r->y + (r->h - 1) / 2;
			if (outdoors) {
				g->px = r->x + SCALE(px, mw, r->w);
				g->py = r->y + SCALE(py, mh, r->h);
			}
		}
	}
	char head[48];
	snprintf(head, sizeof(head), "MAP  %s", region);
	title(head);
	unsigned rs, rl, rm;
	const bool roamer = findRoamer(&rs, &rl, &rm) && (!F->frlg || frlgRegion(rm) == reg);
	const int sel = cursor.on && cursor.x >= 0 && cursor.y >= 0 && cursor.x < (int) W && cursor.y < (int) H ?
	                sec[cursor.y * W + cursor.x] : -1;
	if (cursor.on) {
		for (unsigned i = 0; i < W * H; ++i) {
			if (g->cells[i] == 4)
				g->cells[i] = F->frlg ? frlg[reg].cells[i] : hoenn.cells[i];
			if (sel >= 0 && sec[i] == sel)
				g->cells[i] = 4;
		}
		if (sel >= 0) {
			if (roamer && (int) rm == sel) {
				char who[24];
				snprintf(who, sizeof(who), "%s Lv%u", speciesName(rs), rl);
				add(C_YELLOW, "%-*.*s %s", (int) (COLS - strlen(who) - 1), (int) (COLS - strlen(who) - 1), mapsecName(sel), who);
			} else {
				add(C_YELLOW, "%s", mapsecName(sel));
			}
			placeCounts(sel);
		} else {
			add(C_GREY, "Nothing here");
			add(C_GREY, "");
		}
	} else {
		static const char* const types[] = {"", "town", "city", "route", "underground", "underwater", "", "", "indoors",
		                                    "secret base"};
		char here[48], xy[16];
		snprintf(here, sizeof(here), "%s%s%s%s", name[0] ? name : "Somewhere unnamed",
		         !outdoors && mapType < 10 && types[mapType][0] ? " (" : "", !outdoors && mapType < 10 ? types[mapType] : "",
		         !outdoors && mapType < 10 && types[mapType][0] ? ")" : "");
		snprintf(xy, sizeof(xy), "X%d Y%d", px, py);
		add(name[0] ? C_YELLOW : C_GREY, "%-26.26s%14s", here, xy);
		if (name[0])
			placeCounts(mapsec);
		else
			add(C_GREY, "");
		if (roamer) {
			// the roaming Pokemon: put it in the second line's spare room
			char who[40];
			snprintf(who, sizeof(who), "%s Lv%u: %s", speciesName(rs), rl, mapsecName(rm));
			add(C_YELLOW, "%s", who);
		}
	}
	scr.haveGrid = true;
#undef SCALE
}

/* ------------------------------------------------------------------- encounter tracker */
static struct {
	bool tracking, edit;
	unsigned count, session, val, digit;
	uint32_t lastPid;
	bool inWild;
	char last[32];
	bool lastShiny;
	char path[GBL_PATH];
} enc;

static void encLoad(void) {
	char code[5] = {0};
	for (int i = 0; i < 4; ++i)
		code[i] = r8(0x080000AC + i);
	snprintf(enc.path, sizeof(enc.path), GBL_ROOT "/encounters-%s.txt", code);
	FILE* f = fopen(enc.path, "r");
	if (f) {
		int t = 0;
		unsigned c = 0;
		if (fscanf(f, "%u %d", &c, &t) == 2) {
			enc.count = c;
			enc.tracking = t;
		}
		fclose(f);
	}
}

static void encSave(void) {
	FILE* f = fopen(enc.path, "w");
	if (f) {
		fprintf(f, "%u %d\n", enc.count, enc.tracking);
		fclose(f);
	}
}

static void encFrame(void) {
	const bool wild = inBattle() && !(battleFlags() & 0x8);
	if (!wild) {
		enc.inWild = false;
		return;
	}
	struct Mon m;
	if (!readMon(V->enemy, &m))
		return;
	if (enc.inWild && m.pid == enc.lastPid)
		return;
	enc.inWild = true;
	enc.lastPid = m.pid;
	++enc.session;
	snprintf(enc.last, sizeof(enc.last), "%s Lv%u", speciesName(m.species), m.level);
	enc.lastShiny = m.shiny;
	if (enc.tracking) {
		++enc.count;
		encSave();
	}
}

/* -------------------------------------------------------------- what the GBA shows */
static struct {
	bool started, supported, unknown;
	enum Mode mode, lastShown;
	int menuSel, scroll, prevKeys;
	uint64_t held, repeatAt, selDown, selTap, lastSend, lastBlink;
	bool suppress, passthru, selDone, blinkOn;
	int onGBA; /* -1: redraw everything */
	bool onGBAMap;
	uint16_t rows[ROWS][COLS];
	uint64_t mapHash;
	int mark[3], cmark[3];
	struct {
		bool on;
		int x, y, w, h;
		uint64_t hash;
	} sprites[SPRITES];
} st;

static const struct {
	enum Mode mode;
	const char* label;
} menuItems[] = {
	{M_CONTROLLER, "Use GBA as controller"}, {M_RNG, "RNG state"}, {M_WILD, "Wild Pokemon"},
	{M_TRAINER, "Trainer's team"}, {M_MAP, "Map location"}, {M_ENCOUNTERS, "Encounter tracker"},
};

static int items(enum Mode* out) {
	int n = 0;
	for (unsigned i = 0; i < sizeof(menuItems) / sizeof(*menuItems); ++i)
		if (menuItems[i].mode != M_RNG || (V && !V->custom))
			out[n++] = menuItems[i].mode;
	return n;
}

static const char* labelOf(enum Mode m) {
	for (unsigned i = 0; i < sizeof(menuItems) / sizeof(*menuItems); ++i)
		if (menuItems[i].mode == m)
			return menuItems[i].label;
	return "";
}

static void setMode(enum Mode m) {
	if (m == st.mode)
		return;
	st.mode = m;
	st.scroll = 0;
	st.suppress = true;
	cursor.on = false;
	if (m == M_MENU) {
		enum Mode list[8];
		const int n = items(list);
		st.menuSel = 0;
		for (int i = 0; i < n; ++i)
			if (list[i] == st.lastShown)
				st.menuSel = i;
	} else {
		st.lastShown = m;
	}
}

void gblStatusStart(struct mCore* c) {
	if (c->platform(c) != mPLATFORM_GBA)
		return;
	core = c;
	if (!JA[0]) {
		uint32_t a = LC_A, cc = LC_C;
		for (int i = 0; i < 32; ++i) {
			JA[i] = a;
			JC[i] = cc;
			cc = cc * (a + 1);
			a = a * a;
		}
	}
	if (!st.started) {
		memset(speciesCache, 0, sizeof(speciesCache));
		memset(abilityCache, 0, sizeof(abilityCache));
		memset(natureCache, 0, sizeof(natureCache));
		memset(mapsecKnown, 0, sizeof(mapsecKnown));
		memset(&hoenn, 0, sizeof(hoenn));
		memset(frlg, 0, sizeof(frlg));
		free(places);
		places = NULL;
		memset(&rng, 0, sizeof(rng));
		rng.retail = -1;
		memset(&hunt, 0, sizeof(hunt));
		memset(&origin, 0, sizeof(origin));
		memset(&lastTrainer, 0, sizeof(lastTrainer));
		haveLastWild = wildSafari = false;
		memset(&enc, 0, sizeof(enc));
		detect();
		if (V)
			encLoad();
		memset(&st, 0, sizeof(st));
		st.started = true;
		st.unknown = true;
		st.mode = M_CONTROLLER;
		st.lastShown = M_WILD;
	}
	st.onGBA = -1;
}

void gblStatusStop(void) {
	st.started = false;
	free(places);
	places = NULL;
	V = NULL;
	core = NULL;
}

bool gblStatusSupported(void) { return V != NULL; }

void gblStatusFrame(struct mCore* c) {
	if (!V || !c || c != core || c->platform(c) != mPLATFORM_GBA)
		return;
	rngFrame();
	encFrame();
}

/* ------------------------------------------------------------------------ buttons */
static bool statusKeys(int keys);

static bool encounterKeys(int pressed) {
	if (!enc.edit) {
		if (pressed & K_START) {
			enc.tracking = !enc.tracking;
			encSave();
		} else if (pressed & K_A) {
			enc.edit = true;
			enc.val = enc.count;
			enc.digit = 0;
		} else {
			return false;
		}
		return true;
	}
	unsigned pow = 1;
	for (unsigned i = 0; i < enc.digit; ++i)
		pow *= 10;
	const unsigned digit = enc.val / pow % 10;
	if (pressed & K_LEFT)
		enc.digit = enc.digit < 5 ? enc.digit + 1 : 5;
	else if (pressed & K_RIGHT)
		enc.digit = enc.digit ? enc.digit - 1 : 0;
	else if (pressed & K_UP)
		enc.val = enc.val - digit * pow + ((digit + 1) % 10) * pow;
	else if (pressed & K_DOWN)
		enc.val = enc.val - digit * pow + ((digit + 9) % 10) * pow;
	else if (pressed & K_A) {
		enc.count = enc.val;
		enc.edit = false;
		encSave();
	} else if (pressed & K_B) {
		enc.edit = false;
	}
	return true;
}

static bool mapFilled(int x, int y) {
	return x >= 0 && y >= 0 && x < scr.grid.w && y < scr.grid.h && scr.grid.cells[y * scr.grid.w + x] != 0;
}

static bool mapKeys(int pressed) {
	if (!scr.haveGrid)
		return false;
	if (!cursor.on && (pressed & K_A)) {
		cursor.on = true;
		cursor.x = scr.grid.px;
		cursor.y = scr.grid.py;
		if (!mapFilled(cursor.x, cursor.y)) {
			for (int i = 0; i < scr.grid.w * scr.grid.h; ++i)
				if (scr.grid.cells[i]) {
					cursor.x = i % scr.grid.w;
					cursor.y = i / scr.grid.w;
					break;
				}
		}
		return true;
	}
	if (!cursor.on)
		return false;
	if (pressed & K_B) {
		cursor.on = false;
		return true;
	}
	if (pressed & (K_UP | K_DOWN | K_LEFT | K_RIGHT)) {
		const int dx = pressed & K_LEFT ? -1 : pressed & K_RIGHT ? 1 : 0;
		const int dy = pressed & K_UP ? -1 : pressed & K_DOWN ? 1 : 0;
		int bx = -1, by = -1, bestD = 1 << 30;
		for (int step = 1; step < 32 && bx < 0; ++step)
			for (int side = -step; side <= step; ++side) {
				const int x = cursor.x + dx * step + dy * side, y = cursor.y + dy * step + dx * side;
				if (mapFilled(x, y) && step * step * 4 + side * side < bestD) {
					bestD = step * step * 4 + side * side;
					bx = x;
					by = y;
				}
			}
		if (bx >= 0) {
			cursor.x = bx;
			cursor.y = by;
		}
	}
	return true;
}

static bool statusKeys(int keys) {
	const uint64_t now = nowMs();
	if (keys != st.prevKeys) {
		st.held = now;
		st.repeatAt = now + 350;
	}
	int pressed = keys & ~st.prevKeys;
	if (keys == st.prevKeys && keys && now > st.repeatAt) {
		pressed |= keys & (K_UP | K_DOWN | K_L | K_R);
		st.repeatAt = now + 90;
	}
	st.prevKeys = keys;
	if (st.suppress) {
		if (!keys)
			st.suppress = false;
		return false;
	}
	if (!pressed)
		return false;
	enum Mode list[8];
	const int n = items(list);
	if (st.mode == M_MENU) {
		if (st.menuSel >= n)
			st.menuSel = n - 1;
		if (pressed & K_UP)
			st.menuSel = (st.menuSel + n - 1) % n;
		else if (pressed & K_DOWN)
			st.menuSel = (st.menuSel + 1) % n;
		else if (pressed & (K_A | K_START))
			setMode(list[st.menuSel]);
		else
			return false;
		return true;
	}
	if (st.mode == M_MAP && mapKeys(pressed))
		return true;
	if (st.mode == M_ENCOUNTERS && encounterKeys(pressed))
		return true;
	if (pressed & K_B)
		setMode(M_MENU);
	else if (pressed & K_UP)
		--st.scroll;
	else if (pressed & K_DOWN)
		++st.scroll;
	else if (pressed & K_L)
		st.scroll -= BODY_ROWS - 1;
	else if (pressed & K_R)
		st.scroll += BODY_ROWS - 1;
	else if (pressed & (K_LEFT | K_RIGHT)) { // the next or previous screen
		const int d = pressed & K_LEFT ? -1 : 1;
		int i = 0;
		for (int k = 1; k < n; ++k)
			if (list[k] == st.mode)
				i = k - 1;
		setMode(list[1 + (i + d + (n - 1)) % (n - 1)]);
	} else
		return false;
	return true;
}

/* holding SELECT on its own for half a second on a status screen: the GBA's buttons play too */
static bool selectHold(int keys) {
	const uint64_t now = nowMs();
	if (!keys) {
		if (st.selDown && !st.selDone && st.passthru)
			st.selTap = now + 100;
		st.selDown = 0;
		st.selDone = false;
		return false;
	}
	if (keys != K_SELECT) {
		st.selDown = 0;
		st.selDone = true;
		return false;
	}
	if (st.selDone)
		return false;
	if (!st.selDown)
		st.selDown = now;
	if (now - st.selDown > 500) {
		st.selDone = true;
		st.passthru = !st.passthru;
		st.suppress = !st.passthru;
		st.prevKeys = keys;
		return true;
	}
	return false;
}

/* in controller mode, holding SELECT on its own opens the menu; a quick press reaches the game */
static int controllerSelect(int keys, bool* menu) {
	const uint64_t now = nowMs();
	*menu = false;
	if (keys == K_SELECT) {
		if (!st.selDown)
			st.selDown = now;
		if (now - st.selDown > 500) {
			st.selDown = 0;
			*menu = true;
		}
		return 0;
	}
	if (st.selDown && !keys)
		st.selTap = now + 100;
	if (keys != K_SELECT)
		st.selDown = 0;
	if (!keys && now < st.selTap)
		return K_SELECT;
	return keys;
}

/* --------------------------------------------------------------------- drawing */
typedef uint16_t Text[ROWS][COLS];

static void put(Text t, int row, int col, int color, const char* s) {
	if (row < 0 || row >= ROWS)
		return;
	for (int i = 0; s[i] && col + i < COLS; ++i)
		if (col + i >= 0)
			t[row][col + i] = (uint8_t) s[i] | color << 8;
}

static void right(Text t, int row, int color, const char* s) { put(t, row, COLS - (int) strlen(s), color, s); }

static uint64_t hashBytes(const void* data, size_t n) {
	uint64_t h = 1469598103934665603ULL;
	const uint8_t* p = data;
	for (size_t i = 0; i < n; ++i) {
		h ^= p[i];
		h *= 1099511628211ULL;
	}
	return h;
}

struct Want {
	bool on;
	int x, y, w, h;
	uint64_t hash;
	const struct Sprite* sprite;
};

static void compose(Text t, struct Want want[SPRITES], bool* grid) {
	for (int r = 0; r < ROWS; ++r)
		for (int c = 0; c < COLS; ++c)
			t[r][c] = ' ';
	memset(want, 0, sizeof(struct Want) * SPRITES);
	*grid = false;
	char line[64];
	if (st.mode == M_MENU) {
		put(t, 0, 0, C_CYAN, "GB-LINK STATUS");
		right(t, 0, C_CYAN, gameName);
		enum Mode list[8];
		const int n = items(list);
		for (int i = 0; i < n; ++i) {
			if (i == st.menuSel) {
				snprintf(line, sizeof(line), "> %s", labelOf(list[i]));
				put(t, 2 + i * 2, 1, C_YELLOW, line);
			} else {
				put(t, 2 + i * 2, 3, C_WHITE, labelOf(list[i]));
			}
		}
		put(t, 15, 0, C_GREY, "Up/Down + A: choose. In a screen: B back");
		put(t, 16, 0, C_GREY, "Controller: hold SELECT for the menu");
		return;
	}
	if (st.mode == M_ENCOUNTERS) {
		put(t, 0, 0, C_CYAN, "ENCOUNTER TRACKER");
		right(t, 0, C_CYAN, gameName);
		put(t, 2, 0, C_WHITE, "Encounters");
		put(t, 2, 16, C_YELLOW, commas(enc.count));
		put(t, 3, 0, enc.tracking ? C_GREEN : C_GREY,
		    enc.tracking ? "Counting every wild Pokemon" : "Not counting - START to begin");
		put(t, 5, 0, C_WHITE, "This session");
		put(t, 5, 16, C_WHITE, commas(enc.session));
		if (!enc.last[0]) {
			put(t, 6, 0, C_GREY, "No wild Pokemon yet");
		} else {
			snprintf(line, sizeof(line), "Last  %s%s", enc.last, enc.lastShiny ? "  SHINY!" : "");
			put(t, 6, 0, enc.lastShiny ? C_YELLOW : C_WHITE, line);
		}
		if (enc.edit) {
			snprintf(line, sizeof(line), "%06u", enc.val);
			put(t, 9, 0, C_CYAN, "Set the count:");
			put(t, 9, 16, C_WHITE, line);
			put(t, 10, 16 + 5 - enc.digit, C_YELLOW, "^");
			put(t, 15, 0, C_GREY, "<>: digit  ^v: change  A: set  B: cancel");
		} else {
			put(t, 15, 0, C_GREY, "START: count on/off   A: set the count");
		}
		if (st.passthru)
			put(t, 16, 0, C_YELLOW, "Playing in mGBA - hold SELECT to stop");
		else if (!enc.edit)
			put(t, 16, 0, C_GREY, "B:menu  <>:screens  hold SELECT:play");
		return;
	}
	scr.count = scr.sprites = 0;
	scr.haveGrid = false;
	switch (st.mode) {
	case M_RNG:
		rngScreen();
		break;
	case M_WILD:
		wildScreen();
		break;
	case M_TRAINER:
		trainerScreen();
		break;
	case M_MAP:
		mapScreen();
		break;
	default:
		break;
	}
	if (!scr.count)
		return;
	put(t, 0, 0, scr.lines[0].color, scr.lines[0].text);
	const struct Line* body = scr.lines + 1;
	const int bodyCount = scr.count - 1;
	if (st.mode == M_MAP) {
		for (int i = 0; i < bodyCount && i < 2; ++i)
			put(t, 1 + i, 0, body[i].color, body[i].text);
		if (st.passthru)
			right(t, 2, C_YELLOW, " playing");
		else if (cursor.on)
			right(t, 1, C_GREY, "  B:back");
		else
			right(t, 2, C_GREY, " A:look");
		*grid = scr.haveGrid;
		return;
	}
	const int maxScroll = bodyCount > BODY_ROWS ? bodyCount - BODY_ROWS : 0;
	st.scroll = st.scroll < 0 ? 0 : st.scroll > maxScroll ? maxScroll : st.scroll;
	for (int i = 0; i < BODY_ROWS && st.scroll + i < bodyCount; ++i)
		put(t, 1 + i, 0, body[st.scroll + i].color, body[st.scroll + i].text);
	const char* hint = "B:menu  <>:screens  hold SELECT:play";
	if (maxScroll > 0) {
		hint = "B:menu ^v:scroll  hold SELECT:play";
		char more[3] = {0};
		int k = 0;
		if (st.scroll > 0)
			more[k++] = '^';
		if (st.scroll < maxScroll)
			more[k++] = 'v';
		right(t, 16, C_YELLOW, more);
	}
	put(t, 16, 0, st.passthru ? C_YELLOW : C_GREY, st.passthru ? "Playing in mGBA - hold SELECT to stop" : hint);
	for (int i = 0; i < scr.sprites; ++i) {
		const struct Sprite* sp = &scr.sprite[i];
		int row = 0;
		if (sp->line > 1)
			row = 1 + (sp->line - 2) - st.scroll;
		const int x = sp->col * 6, y = 3 + row * 9;
		if ((sp->line > 1 && row < 1) || y + sp->h > 3 + 16 * 9 || x + sp->w > 240 || sp->slot >= SPRITES)
			continue;
		want[sp->slot] = (struct Want) {true, x, y, sp->w, sp->h, hashBytes(sp->data, sp->size), sp};
	}
}

static void rowWords(int row, const uint16_t* cells, uint32_t* w) {
	memset(w, 0, 16 * sizeof(*w));
	w[0] = row;
	for (int c = 0; c < COLS; ++c) {
		w[1 + c / 4] |= (uint32_t) (cells[c] & 0xFF) << (8 * (c & 3));
		w[11 + c / 8] |= (uint32_t) ((cells[c] >> 8) & 7) << (4 * (c & 7));
	}
}

static bool status(struct GBLLink* link, const uint32_t* extra, size_t n, unsigned op, const uint32_t* data, size_t count) {
	uint32_t args[8] = {op, count};
	memcpy(args + 2, extra, n * sizeof(*extra));
	return gblStatus(&link->wire, args, 2 + n, data, count);
}

static bool drawStatus(struct GBLLink* link) {
	static Text t;
	struct Want want[SPRITES];
	bool grid;
	compose(t, want, &grid);
	if (st.onGBA != (int) st.mode || st.onGBAMap != grid) {
		if (!status(link, NULL, 0, OP_CLEAR, NULL, 0))
			return false;
		st.onGBA = st.mode;
		st.onGBAMap = grid;
		st.mapHash = 0;
		st.mark[0] = st.mark[1] = -1;
		st.cmark[0] = st.cmark[1] = -1;
		memset(st.sprites, 0, sizeof(st.sprites));
		for (int r = 0; r < ROWS; ++r)
			for (int c = 0; c < COLS; ++c)
				st.rows[r][c] = ' ';
	}
	static uint32_t data[ROWS * 16];
	size_t words = 0;
	const int limit = grid ? 3 : ROWS; // the map covers the rest
	for (int r = 0; r < limit; ++r) {
		if (memcmp(t[r], st.rows[r], sizeof(t[r]))) {
			rowWords(r, t[r], data + words);
			words += 16;
		}
	}
	if (words) {
		if (!status(link, NULL, 0, OP_ROWS, data, words))
			return false;
		memcpy(st.rows, t, sizeof(uint16_t) * COLS * limit);
	}
	for (int slot = 0; slot < SPRITES; ++slot) { // pictures that went away
		if (st.sprites[slot].on && !want[slot].on) {
			const uint32_t e[] = {slot, 0, 0, 0, 0};
			if (!status(link, e, 5, OP_SPRITE, NULL, 0))
				return false;
			st.sprites[slot].on = false;
		}
	}
	for (int slot = SPRITES - 1; slot >= 0; --slot) { // new or changed ones, the top one last
		const struct Want* p = &want[slot];
		if (!p->on || (st.sprites[slot].on && st.sprites[slot].hash == p->hash && st.sprites[slot].x == p->x &&
		               st.sprites[slot].y == p->y))
			continue;
		static uint32_t pic[(32 + 2048) / 4];
		const size_t n = p->sprite->size / 4;
		for (size_t i = 0; i < n; ++i) {
			const uint8_t* b = p->sprite->data + 4 * i;
			pic[i] = b[0] | b[1] << 8 | b[2] << 16 | (uint32_t) b[3] << 24;
		}
		const uint32_t e[] = {slot, p->x, p->y, p->w, p->h, 0};
		if (!status(link, e, 6, OP_SPRITE, pic, n))
			return false;
		st.sprites[slot].on = true;
		st.sprites[slot].hash = p->hash;
		st.sprites[slot].x = p->x;
		st.sprites[slot].y = p->y;
	}
	if (grid) {
		const struct Grid* g = &scr.grid;
		const uint64_t h = hashBytes(g->cells, g->w * g->h) ^ (uint64_t) g->w << 40;
		if (h != st.mapHash) {
			static uint32_t cells[(28 * 15 + 3) / 4];
			memset(cells, 0, sizeof(cells));
			for (int i = 0; i < g->w * g->h; ++i)
				cells[i / 4] |= (uint32_t) g->cells[i] << (8 * (i & 3));
			const uint32_t e[] = {g->w, g->h, (240 - g->w * MAP_CELL) / 2, MAP_TOP};
			if (!status(link, e, 4, OP_MAP, cells, (g->w * g->h + 3) / 4))
				return false;
			st.mapHash = h;
			st.mark[0] = st.mark[1] = -1;
			st.cmark[0] = st.cmark[1] = -1;
		}
		const int cm[3] = {cursor.on ? cursor.x : 255, cursor.on ? cursor.y : 255, cursor.on};
		if (memcmp(cm, st.cmark, sizeof(cm))) {
			const uint32_t e[] = {cm[0], cm[1], cm[2], 1};
			if (!status(link, e, 4, OP_MARK, NULL, 0))
				return false;
			memcpy(st.cmark, cm, sizeof(cm));
		}
		if (g->px < g->w && g->py < g->h) {
			const int mk[3] = {g->px, g->py, st.blinkOn};
			if (memcmp(mk, st.mark, sizeof(mk))) {
				const uint32_t e[] = {mk[0], mk[1], mk[2], 0};
				if (!status(link, e, 4, OP_MARK, NULL, 0))
					return false;
				memcpy(st.mark, mk, sizeof(mk));
			}
		}
	}
	return true;
}

static void showControllerHint(struct GBLLink* link, bool hint) {
	if (gblShow(&link->wire, GBL_MSG_CONTROLLER, hint ? 1 : 0))
		st.onGBA = M_CONTROLLER;
}

uint16_t gblStatusTick(struct GBLLink* link, struct mCore* c, int keys) {
	if (!st.started || c != core)
		return gblSettings.controller ? keys : 0;
	if (st.unknown) {
		st.unknown = false;
		st.supported = V && status(link, NULL, 0, OP_CLEAR, NULL, 0);
		st.mode = M_CONTROLLER;
		st.onGBA = -1;
	}
	if (!st.supported || st.mode == M_CONTROLLER) {
		int fwd = keys;
		if (st.supported) {
			bool menu;
			fwd = controllerSelect(keys, &menu);
			if (menu) {
				setMode(M_MENU);
				drawStatus(link);
				return 0;
			}
		}
		if (st.onGBA != M_CONTROLLER)
			showControllerHint(link, st.supported);
		if (st.suppress) {
			if (!keys)
				st.suppress = false;
			return 0;
		}
		return gblSettings.controller ? fwd : 0;
	}
	const uint64_t now = nowMs();
	bool changed = false;
	int fwd = 0;
	if (st.mode != M_MENU && selectHold(keys))
		changed = true;
	if (st.passthru && st.mode != M_MENU) {
		fwd = keys;
		if (keys == K_SELECT && st.selDown)
			fwd = 0;
		if (!keys && now < st.selTap)
			fwd = K_SELECT;
		st.prevKeys = keys;
	} else if (!changed) {
		changed = statusKeys(keys);
	}
	if (st.mode == M_CONTROLLER) { // just chosen
		showControllerHint(link, true);
		return 0;
	}
	if (now - st.lastBlink > 450) {
		st.blinkOn = !st.blinkOn;
		st.lastBlink = now;
	}
	if (changed || st.onGBA != (int) st.mode || now - st.lastSend > 200) {
		if (!drawStatus(link))
			st.onGBA = -1;
		st.lastSend = nowMs();
	}
	return gblSettings.controller ? fwd : 0;
}

const char* gblStatusProblem(void) { return problem; }

/* the Pokemon Bank's ROM tables for a game (code + revision), from the same version list */
bool gblG3Tables(const char* key, uint32_t out[6]) {
	for (size_t i = 0; i < sizeof(versions) / sizeof(*versions); ++i) {
		const struct Ver* v = &versions[i];
		if (strcmp(v->key, key) || v->custom)
			continue;
		const uint32_t t[6] = {v->speciesNames, v->speciesInfo, v->abilityNames, v->icons, v->iconPalIdx, v->iconPals};
		memcpy(out, t, sizeof(t));
		return true;
	}
	return false;
}

const char* gblCharset(uint8_t c) { return charsetIntl[c]; }
