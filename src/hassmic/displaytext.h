/* Free text on the Echo Dot 5 with clock's LED matrix (display.c): glyphs from stock's LEDSegmentConfig.json, UTF-8
 * safe, scrollable.  Pure: no display, no settings, no lock; held by tests/unit/displaytext_test.c and display_test.c.
 *
 * The glyph map (LEDSegmentConfig.json, mounted by our bundle over /system/etc's): one entry per character, the dots
 * it lights in the 5-row, 21-column grid (index = column * 5 + row, top to bottom within a column, as the display's
 * chain runs), each glyph starting at column 0 with the width its rightmost dot takes; a space is two columns wide.
 * Text is laid out left to right with one empty column between glyphs, centred when the line fits the 21 columns and
 * scrolled left when it does not (a marquee, four empty columns between the end and the next copy). */
#ifndef DISPLAYTEXT_H
#define DISPLAYTEXT_H
#include <stddef.h>
#include <stdint.h>

#define DISPLAY_TEXT_COLS 21
#define DISPLAY_TEXT_ROWS 5
#define DISPLAY_TEXT_MAX 256                 /* bytes of a text as the settings' and the web API's limit: 255 + NUL */
#define DISPLAY_LINE_MAX 256                 /* one glyph per input byte at the most */
#define DISPLAY_SCROLL_GAP 4                 /* empty columns between the text's end and its next copy */

struct display_glyph {
    char ch[8];                              /* UTF-8 of one code point */
    unsigned char width;                     /* columns, 1..DISPLAY_TEXT_COLS */
    unsigned char cols[DISPLAY_TEXT_COLS];   /* per column: 5 bits, row 0 (top) in bit 0 */
};

struct display_font {
    struct display_glyph *g;
    int n, cap;
};

/* A laid-out line: each glyph and its column from the line's left edge (0); width the whole line */
struct display_line {
    const struct display_glyph *g[DISPLAY_LINE_MAX];
    int x[DISPLAY_LINE_MAX];
    int n, width;
};

/* Parses a LEDSegmentConfig.json: 0 ok, -1 not one (nothing kept).  Single-code-point characters only (the file's
 * multi-code-point picture names are skipped); a map without a space gets a two-column one.  display_font_free always. */
int display_font_load(struct display_font *f, const char *json, size_t len);
void display_font_free(struct display_font *f);
/* The few digits and units for a missing map (a fallback; letters become '?') */
int display_font_builtin(struct display_font *f);
const struct display_glyph *display_font_glyph(const struct display_font *f, uint32_t cp);

/* UTF-8: strict validation (no overlong, no surrogates, nothing past U+10FFFF), as displayd_text_valid always did:
 * at most 255 bytes, no control bytes but '\n'.  *bytes gets the length.  1 valid, 0 not */
int display_utf8_valid(const char *s, size_t *bytes);
/* Decodes the next code point: the bytes taken (>= 1), 0 at the end, -1 malformed */
int display_utf8_next(const char **p, const char *end, uint32_t *cp);
/* Auto-generated text in capitals: ASCII and Latin-1 lower case with a capital glyph in the map, ß -> "SS", ÿ -> Ÿ;
 * everything else unchanged (displayd_upper's rules).  Length written (bytes), or -1 when out is too small */
int display_upper(char *out, size_t outsz, const char *in);

/* Lays TEXT out in F: 0 ok, -1 when the text is not UTF-8, too long or has more glyphs than a line holds.
 * UPPERCASE: display_upper first (manual text passes 0).  Variation selectors U+FE0E/U+FE0F are skipped (the map has
 * one glyph per code point); a glyph the map lacks is tried as its upper case, else drawn as '?' (or a blank).
 * Spacing: one empty column between glyphs and a two-column space; when that is wider than the 21 columns, a compact
 * layout (no column between glyphs, a one-column space) is tried, so a line that still fits is shown statically
 * instead of scrolling.  Only a line too wide for both scrolls. */
int display_line_build(const struct display_font *f, const char *text, int uppercase, struct display_line *out);

/* Draws LINE into CANVAS (display.c's 5 x 21 picture): centred when it fits (and SHIFT is 0), else the marquee's
 * window SHIFT columns into its cycle (text + DISPLAY_SCROLL_GAP empty columns, starting over). */
void display_line_draw(const struct display_line *l, int shift, unsigned char canvas[DISPLAY_TEXT_ROWS][DISPLAY_TEXT_COLS]);
int display_line_scrolls(const struct display_line *l);
/* How long a text left to the display's own timing stays, from its width: 3 s when it fits, one full pass (MS_PER_COL
 * a column) when it scrolls */
long long display_line_auto_ms(int width, int ms_per_col);

#endif
