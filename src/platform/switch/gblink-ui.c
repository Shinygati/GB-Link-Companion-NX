/* SPDX-License-Identifier: GPL-3.0-only */
#include "gblink-ui.h"

#include <GLES3/gl3.h>
#include <mgba-util/gui/font.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>

uint32_t* gblCanvasPixels(void);
void gblPaintMenu(const struct GBLMenu*);

static struct {
	GLuint texture, framebuffer;
	bool failed;
	unsigned errors; /* frames in a row that failed: a few are tolerated */
} gl;

void gblCloseMenuRenderer(void) {
	if (gl.framebuffer)
		glDeleteFramebuffers(1, &gl.framebuffer);
	if (gl.texture)
		glDeleteTextures(1, &gl.texture);
	memset(&gl, 0, sizeof(gl));
}

void gblPresent(struct GUIParams* gui) {
	GLint texture, framebuffer;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &framebuffer);
	if (!gl.texture && !gl.failed) {
		glGenTextures(1, &gl.texture);
		glBindTexture(GL_TEXTURE_2D, gl.texture);
		glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, GBL_MENU_WIDTH, GBL_MENU_HEIGHT);
		glGenFramebuffers(1, &gl.framebuffer);
		glBindFramebuffer(GL_READ_FRAMEBUFFER, gl.framebuffer);
		glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gl.texture, 0);
		gl.failed = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE;
		glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
		glBindTexture(GL_TEXTURE_2D, texture);
	}
	gui->drawStart();
	if (gui->guiPrepare)
		gui->guiPrepare();
	if (!gl.failed) {
		// errors left over from the game's drawing aren't ours
		while (glGetError() != GL_NO_ERROR)
			;
		// on Switch 1 the game's frames go through a pixel buffer that stays bound: with it bound, the
		// canvas pointer would be read as an offset into it
		GLint unpack = 0;
		glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
		if (unpack)
			glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
		glBindTexture(GL_TEXTURE_2D, gl.texture);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, GBL_MENU_WIDTH, GBL_MENU_HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE,
		                gblCanvasPixels());
		glBindTexture(GL_TEXTURE_2D, texture);
		if (unpack)
			glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint) unpack);
		GLint viewport[4], drawFramebuffer = 0;
		glGetIntegerv(GL_VIEWPORT, viewport);
		glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer);
		const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
		if (scissor)
			glDisable(GL_SCISSOR_TEST);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0); // the screen, whatever the game's drawing left bound
		glBindFramebuffer(GL_READ_FRAMEBUFFER, gl.framebuffer);
		glBlitFramebuffer(0, GBL_MENU_HEIGHT, GBL_MENU_WIDTH, 0, viewport[0], viewport[1],
		                  viewport[0] + viewport[2], viewport[1] + viewport[3], GL_COLOR_BUFFER_BIT, GL_LINEAR);
		glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint) drawFramebuffer);
		if (scissor)
			glEnable(GL_SCISSOR_TEST);
		if (glGetError() != GL_NO_ERROR) {
			// start over with a new texture; give up only if it keeps failing
			if (++gl.errors >= 30) {
				gl.failed = true;
			} else if (gl.errors == 10) {
				gblCloseMenuRenderer();
				gl.errors = 10;
			}
		} else {
			gl.errors = 0;
		}
	} else if (gui->font) {
		GUIFontPrint(gui->font, 40, 60, GUI_ALIGN_LEFT, 0xFFFFFFFF, "GB-Link Companion: display unavailable");
	}
	if (gui->guiFinish)
		gui->guiFinish();
	gui->drawEnd();
}

uint32_t gblPollKeys(struct GUIParams* gui) {
	uint32_t keys = 0;
	GUIPollInput(gui, &keys, NULL);
	return keys;
}

bool gblBack(uint32_t keys) {
	return keys & ((1 << GUI_INPUT_BACK) | (1 << GUI_INPUT_CANCEL));
}

void gblDrawMenu(struct GUIParams* gui, const struct GBLMenu* menu) {
	gblPaintMenu(menu);
	gblPresent(gui);
}

int gblRunMenu(struct GUIParams* gui, struct GBLMenu* menu) {
	GUIInvalidateKeys(gui);
	bool dirty = true;
	while (appletMainLoop()) {
		const uint32_t keys = gblPollKeys(gui);
		if (gblBack(keys))
			return -1;
		if (keys & (1 << GUI_INPUT_UP)) {
			menu->selected = (menu->selected + menu->count - 1) % menu->count;
			dirty = true;
		}
		if (keys & (1 << GUI_INPUT_DOWN)) {
			menu->selected = (menu->selected + 1) % menu->count;
			dirty = true;
		}
		if (keys & (1 << GUI_INPUT_SELECT))
			return menu->selected;
		if (dirty) {
			gblPaintMenu(menu);
			dirty = false;
		}
		gblPresent(gui);
	}
	return -1;
}

void gblDrawProgress(struct GUIParams* gui, const char* labelText, uint32_t done, uint32_t total) {
	gblClear(GBL_BG);
	const int x = 290, y = 266;
	gblCard(x, y, 700, 188, GBL_PANEL, GBL_EDGE);
	gblTextWrap(x + 30, y + 30, 640, GBL_LABEL, GBL_INK, labelText, 34);
	if (total) {
		gblRounded(x + 30, y + 120, 640, 10, 5, GBL_EDGE);
		const uint32_t width = done >= total ? 640 : (uint64_t) done * 640 / total;
		if (width)
			gblRounded(x + 30, y + 120, width, 10, 5, GBL_ACCENT);
		char pct[16];
		snprintf(pct, sizeof(pct), "%u%%", (unsigned) ((uint64_t) done * 100 / total));
		gblText(x + 670 - gblTextWidth(GBL_SMALL, pct), y + 142, GBL_SMALL, GBL_ACCENT, pct);
	}
	gblPresent(gui);
}

void gblShowText(struct GUIParams* gui, const char* titleText, const char* text) {
	int scroll = 0;
	GUIInvalidateKeys(gui);
	bool dirty = true;
	while (appletMainLoop()) {
		const uint32_t keys = gblPollKeys(gui);
		if (gblBack(keys) || (keys & (1 << GUI_INPUT_SELECT)))
			break;
		if (keys & (1 << GUI_INPUT_DOWN)) {
			scroll += 4;
			dirty = true;
		}
		if ((keys & (1 << GUI_INPUT_UP)) && scroll) {
			scroll = scroll >= 4 ? scroll - 4 : 0;
			dirty = true;
		}
		if (dirty) {
			gblScreen(titleText, GBL_APP_NAME, "Up/Down  Scroll", "B  Back");
			// skip `scroll` lines
			const char* t = text;
			for (int i = 0; i < scroll && *t; ++i) {
				const char* nl = strchr(t, '\n');
				t = nl ? nl + 1 : t + strlen(t);
			}
			char clip[4096];
			snprintf(clip, sizeof(clip), "%s", t);
			// keep what fits between the rules
			int lines = 0;
			for (char* p = clip; *p; ++p) {
				if (*p == '\n' && ++lines >= 17) {
					*p = '\0';
					break;
				}
			}
			gblTextWrap(70, 156, 1140, GBL_SMALL, GBL_INK, clip, 29);
			dirty = false;
		}
		gblPresent(gui);
	}
	GUIInvalidateKeys(gui);
}
