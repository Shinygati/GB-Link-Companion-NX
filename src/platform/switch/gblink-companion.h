/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef GBLINK_COMPANION_H
#define GBLINK_COMPANION_H

#include "feature/gui/gui-runner.h"

void gblMenu(struct mGUIRunner*);
bool gblPrepareGame(struct mGUIRunner*, const char* path);
void gblReset(struct mGUIRunner*);
void gblFrame(struct mGUIRunner*);
void gblFinish(struct mGUIRunner*);
void gblSyncGame(struct mGUIRunner*);
/* the buttons for mGBA: the Switch's, plus the GBA's when it's a controller */
uint16_t gblGameKeys(struct mGUIRunner*, uint16_t keys);
/* the ROM picker in the app's style */
bool gblSelectRom(struct mGUIRunner*, char* path, size_t size, const char* lastGame);
/* the online Game Boy session beside the game (gblink-gbonline.c) */
void gblGbOnlineOverlay(struct mGUIRunner*);
#endif
