/* SPDX-License-Identifier: GPL-3.0-only */
#include "gblink-ui.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>

#define COLOR(r,g,b) (0xff000000u | (uint32_t)(r) | (uint32_t)(g) << 8 | (uint32_t)(b) << 16)

typedef struct {
    uint32_t *pixels;
    unsigned stride;
} Canvas;

typedef struct {
    unsigned offset;
    int left, top, width, height, advance;
} Glyph;

typedef struct {
    const Glyph *glyphs;
    const uint8_t *bitmap;
} Font;

#include "gblink-font-data.h"

static void rect(Canvas c, int x, int y, int w, int h, uint32_t color)
{
    int end_x = x + w < GBL_MENU_WIDTH ? x + w : GBL_MENU_WIDTH;
    int end_y = y + h < GBL_MENU_HEIGHT ? y + h : GBL_MENU_HEIGHT;
    for (int row = y < 0 ? 0 : y; row < end_y; ++row) {
        uint32_t *line = c.pixels + row * c.stride;
        for (int col = x < 0 ? 0 : x; col < end_x; ++col)
            line[col] = color;
    }
}

static void rounded(Canvas c, int x, int y, int w, int h, int radius, uint32_t color)
{
    rect(c, x, y + radius, w, h - radius * 2, color);
    for (int i = 0; i < radius; ++i) {
        const double distance = radius - i - 0.5;
        const int inset = radius - (int)sqrt(radius * radius - distance * distance);
        rect(c, x + inset, y + i, w - inset * 2, 1, color);
        rect(c, x + inset, y + h - i - 1, w - inset * 2, 1, color);
    }
}

static uint32_t blend(uint32_t under, uint32_t over, unsigned alpha)
{
    const unsigned inverse = 15 - alpha;
    const unsigned r = ((under & 255) * inverse + (over & 255) * alpha + 7) / 15;
    const unsigned g = (((under >> 8) & 255) * inverse + ((over >> 8) & 255) * alpha + 7) / 15;
    const unsigned b = (((under >> 16) & 255) * inverse + ((over >> 16) & 255) * alpha + 7) / 15;
    return COLOR(r, g, b);
}

static const Glyph *get_glyph(const Font *font, unsigned char ch)
{
    return &font->glyphs[(ch >= 32 && ch <= 126 ? ch : '?') - 32];
}

static int text_width(const Font *font, const char *string)
{
    int width = 0;
    for (; *string; ++string)
        width += get_glyph(font, *string)->advance;
    return width;
}

static void draw_text(Canvas c, int x, int y, const Font *font, uint32_t color,
                      const char *string)
{
    for (; *string; ++string) {
        const Glyph *glyph = get_glyph(font, *string);
        const uint8_t *bitmap = font->bitmap + glyph->offset;
        for (int row = 0; row < glyph->height; ++row) {
            const int py = y + glyph->top + row;
            if (py < 0 || py >= GBL_MENU_HEIGHT)
                continue;
            for (int col = 0; col < glyph->width; ++col) {
                const int px = x + glyph->left + col;
                if (px < 0 || px >= GBL_MENU_WIDTH)
                    continue;
                const unsigned index = row * glyph->width + col;
                const unsigned alpha = (bitmap[index / 2] >> (4 * (index % 2))) & 15;
                uint32_t *pixel = &c.pixels[py * c.stride + px];
                if (alpha)
                    *pixel = blend(*pixel, color, alpha);
            }
        }
        x += glyph->advance;
    }
}


/* ------------------------------------------------------------------- the public canvas API */
static uint32_t canvasPixels[GBL_MENU_WIDTH * GBL_MENU_HEIGHT];

uint32_t* gblCanvasPixels(void) { return canvasPixels; }

static Canvas canvas(void) { return (Canvas) {canvasPixels, GBL_MENU_WIDTH}; }

static uint32_t rgbColor(uint32_t rgb) { return COLOR((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255); }

static const Font* fontOf(enum GBLFont f) {
    return f == GBL_TITLE ? &title : f == GBL_LABEL ? &label : &small;
}

void gblClear(uint32_t rgb) { rect(canvas(), 0, 0, GBL_MENU_WIDTH, GBL_MENU_HEIGHT, rgbColor(rgb)); }
void gblFill(int x, int y, int w, int h, uint32_t rgb) { rect(canvas(), x, y, w, h, rgbColor(rgb)); }

void gblRounded(int x, int y, int w, int h, int radius, uint32_t rgb) {
    if (radius * 2 > h)
        radius = h / 2;
    if (radius * 2 > w)
        radius = w / 2;
    rounded(canvas(), x, y, w, h, radius, rgbColor(rgb));
}

void gblCard(int x, int y, int w, int h, uint32_t fill, uint32_t border) {
    gblRounded(x, y, w, h, 18, border);
    gblRounded(x + 1, y + 1, w - 2, h - 2, 17, fill);
}

void gblText(int x, int y, enum GBLFont f, uint32_t rgb, const char* text) {
    draw_text(canvas(), x, y, fontOf(f), rgbColor(rgb), text);
}

int gblTextWidth(enum GBLFont f, const char* text) { return text_width(fontOf(f), text); }

static bool measuring; /* gblTextWrap only works out where the text ends */

int gblTextWrap(int x, int y, int width, enum GBLFont f, uint32_t rgb, const char* text, int lineHeight) {
    while (*text) {
        char line[256];
        size_t length = strcspn(text, "\n");
        if (length >= sizeof(line))
            length = sizeof(line) - 1;
        memcpy(line, text, length);
        line[length] = '\0';
        while (length > 1 && gblTextWidth(f, line) > width)
            line[--length] = '\0';
        if (text[length] && text[length] != ' ' && text[length] != '\n') {
            char* space = strrchr(line, ' ');
            if (space && space > line) {
                length = space - line;
                *space = '\0';
            }
        }
        if (!measuring)
            gblText(x, y, f, rgb, line);
        y += lineHeight;
        text += length;
        if (*text == '\n')
            ++text;
        else
            while (*text == ' ')
                ++text;
    }
    return y;
}

int gblTextHeight(int width, enum GBLFont f, const char* text, int lineHeight) {
    measuring = true;
    const int h = gblTextWrap(0, 0, width, f, 0, text, lineHeight);
    measuring = false;
    return h;
}

static int wrapEnd(int y, int width, enum GBLFont f, const char* text, int lineHeight) {
    measuring = true;
    y = gblTextWrap(0, y, width, f, 0, text, lineHeight);
    measuring = false;
    return y;
}

void gblImage(int x, int y, const uint32_t* pixels, int w, int h, int scale) {
    if (scale < 1)
        scale = 1;
    for (int row = 0; row < h; ++row) {
        for (int col = 0; col < w; ++col) {
            const uint32_t p = pixels[row * w + col];
            if (!(p >> 24))
                continue;
            gblFill(x + col * scale, y + row * scale, scale, scale, p & 0xFFFFFF);
        }
    }
}

void gblScreen(const char* titleText, const char* subtitle, const char* hints, const char* back) {
    gblClear(GBL_BG);
    gblRounded(62, 49, 7, 65, 3, GBL_ACCENT);
    gblText(90, 33, GBL_TITLE, GBL_INK, titleText);
    if (subtitle)
        gblText(92, 98, GBL_SMALL, GBL_MUTED, subtitle);
    gblFill(62, 140, 1156, 1, GBL_EDGE);
    gblFill(62, 664, 1156, 1, GBL_EDGE);
    if (hints)
        gblText(62, 678, GBL_SMALL, GBL_MUTED, hints);
    if (back)
        gblText(1218 - gblTextWidth(GBL_SMALL, back), 678, GBL_SMALL, GBL_MUTED, back);
}

enum { MENU_ROWS = 6 };

void gblPaintMenu(const struct GBLMenu* m) {
    gblScreen(m->title, m->subtitle, "D-pad  Move     A  Select", m->back ? m->back : "B  Back");
    unsigned first = 0;
    if (m->count > MENU_ROWS && m->selected >= MENU_ROWS / 2)
        first = m->selected - MENU_ROWS / 2;
    if (first + MENU_ROWS > m->count)
        first = m->count > MENU_ROWS ? m->count - MENU_ROWS : 0;
    for (unsigned i = first; i < m->count && i < first + MENU_ROWS; ++i) {
        const int y = 161 + (int) (i - first) * 81;
        const bool on = i == m->selected;
        gblCard(62, y, 704, 70, on ? GBL_ACCENT_BG : GBL_PANEL, on ? GBL_ACCENT : GBL_EDGE);
        gblText(86, y + 6, GBL_LABEL, on ? GBL_ACCENT : GBL_INK, m->items[i].title);
        if (m->items[i].description)
            gblText(86, y + 40, GBL_SMALL, GBL_MUTED, m->items[i].description);
    }
    if (first > 0)
        gblText(740, 146, GBL_SMALL, GBL_MUTED, "^");
    if (first + MENU_ROWS < m->count)
        gblText(740, 640, GBL_SMALL, GBL_MUTED, "v");
    int below = 179;
    if (m->panelTitle) {
        // the card grows with its text, so nothing spills out of it
        const char* value = m->panelValue ? m->panelValue : "";
        const int valueEnd = wrapEnd(214, 365, GBL_LABEL, value, 34);
        const int rule = valueEnd + 14;
        const int noteEnd = m->panelNote ? wrapEnd(rule + 15, 365, GBL_SMALL, m->panelNote, 28) : valueEnd;
        int height = (m->panelNote ? noteEnd : valueEnd) + 18 - 161;
        if (height < 150)
            height = 150;
        gblCard(802, 161, 416, height, GBL_PANEL, GBL_EDGE);
        gblText(828, 179, GBL_SMALL, GBL_MUTED, m->panelTitle);
        gblTextWrap(828, 214, 365, GBL_LABEL, GBL_ACCENT, value, 34);
        if (m->panelNote) {
            gblFill(828, rule, 365, 1, GBL_EDGE);
            gblTextWrap(828, rule + 15, 365, GBL_SMALL, GBL_INK, m->panelNote, 28);
        }
        below = 161 + height + 22;
    }
    if (m->hint && *m->hint)
        gblTextWrap(828, below, 380, GBL_SMALL, GBL_MUTED, m->hint, 28);
}
