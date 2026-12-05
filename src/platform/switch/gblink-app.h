/* SPDX-License-Identifier: GPL-3.0-only
 * What GB-Link Companion's modules share.
 */
#ifndef GBLINK_APP_H
#define GBLINK_APP_H

#include "feature/gui/gui-runner.h"
#include "gblink-link.h"
#include <stdbool.h>
#include <stdint.h>

enum GBLPlayMode { GBL_PLAY_NONE, GBL_PLAY_GBA, GBL_PLAY_GB, GBL_PLAY_CELIO, GBL_PLAY_GBONLINE };

struct GBLSettings {
	bool controller;     /* the GBA's buttons control mGBA */
	bool secondScreen;   /* the GBA's status screens (Pokemon games) */
	bool emeraldSeedFix; /* random starting seed for retail Emerald */
	bool autoWrite;      /* write a GBA save to the cartridge as soon as the game saves */
};
extern struct GBLSettings gblSettings;
void gblSaveSettings(void);

/* the connection kept open while a game is played */
extern struct GBLLink gblPlayLink;

/* dialogs */
void gblNotify(struct GUIParams*, const char* message);
bool gblConfirm(struct GUIParams*, const char* message);
int gblAsk(struct GUIParams*, const char* message, const char* yes, const char* no); /* 0 = yes */
bool gblNeedHelper(struct GBLLink*, struct GUIParams*);

/* while playing (gblink-play.c): the controller and the GBA's status screens */
void gblPlayStarted(struct mGUIRunner*, const uint8_t* header);
void gblPlayResumed(struct mGUIRunner*);
void gblPlayStopped(struct mGUIRunner*);
void gblPlayFrame(struct mGUIRunner*);
uint16_t gblPlayKeys(struct mGUIRunner*, uint16_t keys);
/* while a save is written to the cartridge in the background: leave the link alone */
void gblPlaySetBusy(bool busy);
/* the GBA is answering (not switched off) */
bool gblPlayGBAReady(void);
/* the GBA stopped answering (switched off); gblPlayRejoined once its helper runs again */
bool gblPlayGBALost(void);
void gblPlayRejoined(struct mGUIRunner*);
void gblPlayOverlay(struct mGUIRunner*);

/* the Pokemon status screens (gblink-status.c) */
struct mCore;
void gblStatusStart(struct mCore*);
void gblStatusStop(void);
/* called while the GBA's buttons are polled: returns the buttons to give mGBA */
uint16_t gblStatusTick(struct GBLLink*, struct mCore*, int gbaKeys);
bool gblStatusSupported(void);
/* why the status screens can't work with this game */
const char* gblStatusProblem(void);
/* the ROM's path: a pokeemerald/pokefirered/pokeruby .sym beside it makes a ROM hack work */
void gblStatusSetRom(const char* path);
/* follows the game every frame (RNG, encounters, Emerald's seed) */
void gblStatusFrame(struct mCore*);

/* Game Boy and Game Boy Color cartridges (gblink-gb.c) */
bool gblPrepareGB(struct mGUIRunner*, const char* path);
void gblCheckpointGB(struct mGUIRunner*);
void gblSyncGB(struct mGUIRunner*);
void gblFinishGB(struct mGUIRunner*);

/* the ROM picker (gblink-romlist.c): which games it lists, then picking one */
void gblSetRomListMode(enum GBLPlayMode);
bool gblSelectRom(struct mGUIRunner*, char* path, size_t size, const char* lastGame);
/* the next gblSelectRom call returns this path, and the one after it closes the list */
void gblSelectRomOnce(const char* path);

/* installs GB-Link firmware 3.0.0 (it comes with the app) over USB */
void gblFirmwareUpdate(struct GUIParams*);
/* menus of the other modules */
void gblCelioMenu(struct mGUIRunner*);
/* plays one ROM through mGBA as an online-link game (the Celio session is already running) */
void gblPlayCelioRom(struct mGUIRunner*, const char* path);
/* Online link with the GBA cartridge: its save (read over the GB-Link) in mGBA, linked through Celio */
void gblPlayCelioCart(struct mGUIRunner*, const char* path);
bool gblCelioCartReady(struct GUIParams*);
/* Game Boy games online (gblink-gbonline.c) */
unsigned gblGbOnlineGames(void);
const char* gblGbOnlineName(unsigned);
const char* gblGbOnlineDescription(unsigned);
void gblGbOnlineMenu(struct mGUIRunner*, unsigned game);
void gblPlayGbOnlineRom(struct mGUIRunner*, const char* path);
bool gblGbOnlinePrepare(struct mGUIRunner*);
void gblGbOnlineFrame(struct mGUIRunner*);
void gblGbOnlineFinish(struct mGUIRunner*);
void gblGbOnlineOverlay(struct mGUIRunner*);
bool gblGbOnlineActive(void);
void gblToolsMenu(struct GUIParams*);
void gblBankMenu(struct GUIParams*);
void gblGBBankMenu(struct GUIParams*);

/* files */
bool gblMakeDirs(const char* path);  /* makes every folder in path */
bool gblWriteFile(const char* path, const void* data, size_t size); /* through a temp file */
uint8_t* gblReadFile(const char* path, size_t* size);
/* picks a file under a folder; returns false if cancelled */
bool gblPickFile(struct GUIParams*, const char* title, const char* folder, const char* const* extensions,
                 char* out, size_t size);
#endif
