/* SPDX-License-Identifier: GPL-3.0-only
 * GB-Link Companion's screens on Switch 2: a 1280x720 software canvas (Inter font) shown with GL.
 */
#pragma once
#include <mgba-util/gui.h>
#include <stdbool.h>
#include <stdint.h>

/* the Switch 1 build (GB-Link Companion NX) */
#ifdef __SWITCH2__
#define GBL_SWITCH1 0
#define GBL_APP_NAME "GB-Link Companion"
#else
#define GBL_SWITCH1 1
#define GBL_APP_NAME "GB-Link Companion NX"
#endif

enum { GBL_MENU_WIDTH = 1280, GBL_MENU_HEIGHT = 720 };
enum GBLFont { GBL_SMALL, GBL_LABEL, GBL_TITLE };

/* colours: 0xRRGGBB */
enum {
	GBL_BG = 0x0E161F, GBL_PANEL = 0x182733, GBL_EDGE = 0x334C58, GBL_INK = 0xF0F7FA,
	GBL_MUTED = 0xA7BBC6, GBL_ACCENT = 0x7CE0CB, GBL_ACCENT_BG = 0x173A3A, GBL_WARN = 0xF2C46D,
	GBL_BAD = 0xF07C7C, GBL_GOOD = 0x8CE07C, GBL_PURPLE = 0xB49CF0, GBL_BLUE = 0x7CB4F0,
};

/* drawing on the canvas */
void gblClear(uint32_t rgb);
void gblFill(int x, int y, int w, int h, uint32_t rgb);
void gblRounded(int x, int y, int w, int h, int radius, uint32_t rgb);
void gblCard(int x, int y, int w, int h, uint32_t fill, uint32_t border);
void gblText(int x, int y, enum GBLFont, uint32_t rgb, const char* text);
int gblTextWidth(enum GBLFont, const char* text);
/* text wrapped to a width; returns the y below it */
int gblTextWrap(int x, int y, int width, enum GBLFont, uint32_t rgb, const char* text, int lineHeight);
/* how tall gblTextWrap's text would be */
int gblTextHeight(int width, enum GBLFont, const char* text, int lineHeight);
/* an image of 0xRRGGBB pixels (alpha in the top byte: 0 = transparent), scaled by a whole number */
void gblImage(int x, int y, const uint32_t* pixels, int w, int h, int scale);
/* the header, rule lines and the button hints at the bottom */
void gblScreen(const char* title, const char* subtitle, const char* hints, const char* back);
/* puts the canvas on the screen */
void gblPresent(struct GUIParams*);
void gblCloseMenuRenderer(void);

/* menus */
struct GBLMenuItem {
	const char* title;
	const char* description;
};

struct GBLMenu {
	const char* title;
	const char* subtitle;
	const struct GBLMenuItem* items;
	unsigned count;
	unsigned selected;
	const char* panelTitle;  /* the card on the right, e.g. "GB-Link USB" */
	const char* panelValue;
	const char* panelNote;
	const char* hint;        /* wrapped text under the card */
	const char* back;        /* "B  Back" */
};

void gblDrawMenu(struct GUIParams*, const struct GBLMenu*);
/* Runs a menu until A (returns the item) or B (returns -1). Keeps menu->selected. */
int gblRunMenu(struct GUIParams*, struct GBLMenu*);
void gblDrawProgress(struct GUIParams*, const char*, uint32_t done, uint32_t total);
/* a full-screen page of text (a summary, a log); B closes it */
void gblShowText(struct GUIParams*, const char* title, const char* text);

/* the input helpers every screen uses */
uint32_t gblPollKeys(struct GUIParams*);
bool gblBack(uint32_t keys);
