#ifndef FONT5X7_H
#define FONT5X7_H

#include <stdint.h>

/*
 * Variable-width font for an 8 x 32 LED matrix.
 *
 * Each glyph is 1 to 5 columns wide. Each column is one byte:
 * bit 0 = top row ... bit 7 = bottom row.
 *
 * Capitals, digits and punctuation use rows 0-6 only, so with uppercase
 * text row 7 stays free for a time bar or other indicator.
 * Lowercase letters sit on the same baseline (row 6) with a 5-row
 * x-height (rows 2-6); only g, j, p, q and y descend into row 7.
 *
 * Covers printable ASCII, 32 (space) through 126 ('~').
 * Any other character is drawn as '?'.
 */

#define FONT_HEIGHT        8u   /* rows a glyph can use (row 7: descenders only) */
#define FONT_MAX_WIDTH     5u   /* widest glyph (M, O, T, W, V, X, Y, m, w, #, %, &, @) */
#define FONT_CHAR_SPACING  1u   /* blank columns between characters */
#define FONT_FIRST_CHAR    ' '
#define FONT_LAST_CHAR     '~'
#define FONT_NUM_GLYPHS    (FONT_LAST_CHAR - FONT_FIRST_CHAR + 1)

typedef struct {
    uint8_t width;                    /* columns actually used, 1..5 */
    uint8_t cols[FONT_MAX_WIDTH];     /* column bitmaps, left to right */
} FontGlyph_t;

extern const FontGlyph_t Font5x7[FONT_NUM_GLYPHS];

/* Width of one character in columns, not counting the spacing after it. */
uint8_t Font_GetWidth(char c);

/* Column bitmap of one character (bit 0 = top row). 0 if col >= width. */
uint8_t Font_GetColumn(char c, uint8_t col);

/* Total width of a string in columns, including the 1-column gaps between
 * characters but not after the last one. */
uint16_t Font_TextWidth(const char *s);

/* Column bitmap at position x of a whole string laid out left to right,
 * with gaps. Returns 0 for gaps and for x outside the string. Handy for
 * scrolling: display column c shows Font_TextColumn(msg, offset + c). */
uint8_t Font_TextColumn(const char *s, int16_t x);

#endif /* FONT5X7_H */
