/* displaytext.c: the font from an independently created test fixture (the stock map's role at runtime), our own
 * additional glyphs, UTF-8 validation and upper casing, line layout around the colon-free width, the marquee
 * window, missing-glyph fallbacks and the built-in fallback font.  Pure: no display. */
#include "displaytext.h"
#include "json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
static void check(int ok, const char *what)
{
    printf(ok ? "ok   " : "FAIL "); puts(what); fails += !ok;
}

static char *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); rewind(f);
    char *b = malloc((size_t)l + 1);
    if (b) { *n = fread(b, 1, (size_t)l, f); b[*n] = 0; }
    fclose(f);
    return b;
}

static int dots_of(const struct display_glyph *g, int r, int c) { return c < g->width && (g->cols[c] >> r) & 1; }

/* the map's own list of dots, as the picture: 5 rows x width columns */
static int glyph_matches_json(const struct json *j, int chars, const char *ch, const struct display_glyph *g)
{
    int v = json_get(j, chars, ch);
    if (json_type(j, v) != J_ARR) return 0;
    int want[5][21]; memset(want, 0, sizeof want); int maxc = -1;
    JSON_EACH(j, v, d) {
        int idx = (int)json_int(j, d, -1);
        if (idx < 0 || idx >= 105) return 0;
        int c = idx / 5, r = idx % 5;
        want[r][c] = 1; if (c > maxc) maxc = c;
    }
    if (g->width != (unsigned char)(maxc + 1)) return 0;
    for (int r = 0; r < 5; r++) for (int c = 0; c < 21; c++) if (dots_of(g, r, c) != want[r][c]) return 0;
    return 1;
}

static void render(const struct display_font *f, const char *text, int upper, int shift, unsigned char canvas[5][21])
{
    struct display_line l;
    memset(canvas, 0, 5 * 21);
    if (display_line_build(f, text, upper, &l)) { canvas[0][0] = 255; return; }
    display_line_draw(&l, shift, canvas);
}

int main(void)
{
    size_t n = 0; char *js = slurp("tests/unit/display_font.json", &n);
    if (!js) { printf("cannot read tests/unit/display_font.json\n"); return 1; }
    struct display_font f;
    check(!display_font_load(&f, js, n), "the font loads from the independent fixture");
    check(f.n >= 80, "its single-code-point glyphs (the fixture plus our own extras)");
    struct json jr; json_parse(&jr, js, n); int chars = json_get(&jr, json_first(&jr, 0), "Characters");
    check(glyph_matches_json(&jr, chars, "A", display_font_glyph(&f, 'A'))
          && glyph_matches_json(&jr, chars, "a", display_font_glyph(&f, 'a'))
          && glyph_matches_json(&jr, chars, "\xc3\xa4", display_font_glyph(&f, 0xe4))
          && glyph_matches_json(&jr, chars, "\xe2\x98\x80", display_font_glyph(&f, 0x2600))
          && glyph_matches_json(&jr, chars, "%", display_font_glyph(&f, '%')),
          "fixture glyphs A, a, ä, ☀, % are loaded dot for dot; the fixture's % is not replaced by our own");
    check(display_font_glyph(&f, 0x1f32b) && display_font_glyph(&f, 0x1f32b)->width == 7
          && display_font_glyph(&f, 0x2191) && display_font_glyph(&f, 0x2191)->width == 3
          && display_font_glyph(&f, 0x2193) && display_font_glyph(&f, 0x2193)->width == 3
          && display_font_glyph(&f, 0x23f8) && display_font_glyph(&f, 0x23f8)->width == 5,
          "our own fog, up/down arrow and pause glyphs are added when the map lacks them");
    check(display_font_glyph(&f, ' ') && display_font_glyph(&f, ' ')->width == 2, "space is two columns");
    check(display_font_glyph(&f, '1') && display_font_glyph(&f, '1')->width == 3
          && display_font_glyph(&f, 0xb0) && display_font_glyph(&f, 0xb0)->width == 2,
          "stock widths: the 1 three columns, the degree two");
    check(!display_font_glyph(&f, 0x1f600), "an emoji the map lacks: none");
    json_free(&jr); free(js);

    /* layout */
    struct display_line l;
    check(!display_line_build(&f, "21\xc2\xb0" "C", 0, &l) && l.width == 16 && l.n == 4
          && l.x[0] == 0 && l.x[1] == 5 && l.x[2] == 9 && l.x[3] == 12,
          "21°C: 4 + 1 + 3 + 1 + 2 + 1 + 4 = 16 columns, glyphs a blank column apart");
    /* 21.6°C keeps the normal glyph gaps: 4+1+3+1+1+1+4+1+2+1+4 = 23 columns, so it scrolls rather than
     * squeezing glyphs together */
    check(!display_line_build(&f, "21.6\xc2\xb0" "C", 0, &l) && l.width == 23 && l.n == 6 && display_line_scrolls(&l)
          && l.x[0] == 0 && l.x[1] == 5 && l.x[2] == 9 && l.x[3] == 11 && l.x[4] == 16 && l.x[5] == 19,
          "21.6°C: normal spacing (23 columns), scrolls");
    unsigned char cv[5][21];
    render(&f, "21\xc2\xb0" "C", 0, 0, cv);
    /* 21°C from column 2 (centred): the picture display_test.c has for the stock wide font */
    static const char *const want[5] = { "  ####   # ##  ##    ", "     #   # ## #  #   ", "  ####   #    #      ", "  #      #    #  #   ", "  ####   #     ##    " };
    int same = 1;
    for (int r = 0; r < 5; r++) for (int c = 0; c < 21; c++) if ((cv[r][c] ? '#' : ' ') != want[r][c]) same = 0;
    check(same, "21°C drawn centred from column 2, dot for dot as the stock font");
    check(!display_line_build(&f, "Caf\xc3\xa9 \xe2\x98\x81\xef\xb8\x8f", 0, &l) && l.n == 6, "Café ☁ + variation selector: 6 glyphs");
    struct display_line l2;
    check(!display_line_build(&f, "Caf\xc3\xa9 \xe2\x98\x81", 0, &l2) && l2.width == l.width, "the variation selector is skipped");
    check(!display_line_build(&f, "\xf0\x9f\x8c\xab 5.5\xc2\xb0" "C", 0, &l) && l.n == 7,
          "fog and a point: 7 glyphs (🌫, space, 5, ., 5, °, C)");
    check(display_line_build(&f, "HELLO", 1, &l2) == 0 && display_line_build(&f, "hello", 1, &l) == 0 && l.width == l2.width
          && l.g[0] == display_font_glyph(&f, 'H'), "uppercase option lays out capitals");
    check(display_line_build(&f, "\xc3\xa4\xc3\xbc\xc3\x9f", 1, &l) == 0 && l.g[0] == display_font_glyph(&f, 0xc4)
          && l.g[1] == display_font_glyph(&f, 0xdc) && l.g[2] == display_font_glyph(&f, 'S'),
          "uppercase: ä -> Ä, ü -> Ü, ß -> S (of SS)");

    /* missing glyphs: tried as its capital, else '?' */
    check(display_line_build(&f, "\xf0\x9f\x98\x80", 0, &l) == 0 && l.g[0] == display_font_glyph(&f, '?'), "a glyph not in the map draws as ?");

    /* scrolling */
    const char *long_text = "THIS IS A TITLE LONGER THAN THE MATRIX";
    check(display_line_build(&f, long_text, 0, &l) == 0 && display_line_scrolls(&l) && l.width > 21, "a long line scrolls");
    int cycle = l.width + DISPLAY_SCROLL_GAP;
    unsigned char a[5][21], b[5][21], a0[5][21];
    render(&f, long_text, 0, 0, a); render(&f, long_text, 0, 1, b); render(&f, long_text, 0, cycle, a0);
    check(!memcmp(a, a0, sizeof a), "one full cycle later: the same picture");
    int moved = 1;                       /* shift by one: each column of the line moved left one */
    for (int r = 0; r < 5; r++) for (int c = 0; c < 20; c++) if (b[r][c] != a[r][c + 1]) moved = 0;
    check(moved, "shift 1: every column moved one to the left");
    int visible = 0; for (int r = 0; r < 5; r++) for (int c = 0; c < 21; c++) visible += a[r][c] != 0 || b[r][c] != 0;
    check(visible > 0, "the window shows dots");
    render(&f, "HI", 0, 3, a);           /* fits: centred regardless of shift */
    render(&f, "HI", 0, 0, b);
    check(!memcmp(a, b, sizeof a), "a line that fits does not scroll");

    /* auto duration: 3 s when it fits, one full pass at the column time when it scrolls */
    check(display_line_auto_ms(16, 200) == 3000 && display_line_auto_ms(22, 200) == 22 * 200 + 100
          && display_line_auto_ms(22, 50) == 22 * 50 + 25 && display_line_auto_ms(22, 0) == 22 + 0,
          "auto duration from the width and the column time");

    /* UTF-8: strict validation */
    check(display_utf8_valid("Caf\xc3\xa9 \xe2\x98\x81\xef\xb8\x8f", &n) && n == 12, "valid UTF-8, bytes counted");
    check(display_utf8_valid("line\nbreak", NULL), "a newline is allowed");
    check(!display_utf8_valid("\x01", NULL) && !display_utf8_valid("\xff\xfe\xfd", NULL) && !display_utf8_valid("\xe2\x98", NULL)
          && !display_utf8_valid("\xc0\x80", NULL) && !display_utf8_valid("\xed\xa0\x80", NULL) && !display_utf8_valid("\xf4\x90\x80\x80", NULL),
          "control bytes, malformed, truncated, overlong, surrogate and past U+10FFFF are refused");
    { char big[300]; memset(big, 'a', 255); big[255] = 0; check(display_utf8_valid(big, NULL), "255 bytes valid");
      big[255] = 'a'; big[256] = 0; check(!display_utf8_valid(big, NULL), "256 bytes refused"); }
    check(display_line_build(&f, "\xff", 0, &l) && display_line_build(&f, "\xe2\x98", 0, &l), "line build refuses invalid UTF-8");
    { char big[256]; memset(big, 'a', 255); big[255] = 0; check(!display_line_build(&f, big, 0, &l) && l.n == 255, "255 glyphs fit a line"); }

    /* upper casing rules: the table */
    char out[400];
    check(display_upper(out, sizeof out, "hello world") > 0 && !strcmp(out, "HELLO WORLD"), "ASCII goes up");
    check(display_upper(out, sizeof out, "gro\xc3\x9f") > 0 && !strcmp(out, "GROSS"), "ß becomes SS");
    check(display_upper(out, sizeof out, "\xc3\xa4\xc3\xb6\xc3\xbc") > 0 && !strcmp(out, "\xc3\x84\xc3\x96\xc3\x9c"), "ä ö ü go up");
    check(display_upper(out, sizeof out, "\xc3\xa0\xc3\xaf\xc3\xb1\xc3\xb8") > 0 && !strcmp(out, "\xc3\x80\xc3\x8f\xc3\x91\xc3\x98"), "à ï ñ ø go up");
    check(display_upper(out, sizeof out, "\xc3\xbf") > 0 && !strcmp(out, "\xc5\xb8"), "ÿ becomes Ÿ");
    check(display_upper(out, sizeof out, "\xc3\xb0\xc3\xbd\xc3\xbe") > 0 && !strcmp(out, "\xc3\xb0\xc3\xbd\xc3\xbe"), "ð ý þ stay");
    check(display_upper(out, sizeof out, "\xc4\x87\xc5\x82") > 0 && !strcmp(out, "\xc4\x87\xc5\x82"), "ć ł stay");
    check(display_upper(out, sizeof out, "45% -3\xc2\xb0" "c \xe2\x98\x80 12\xc2\xb0" "c \xe2\x86\x91") > 0
          && !strcmp(out, "45% -3\xc2\xb0" "C \xe2\x98\x80 12\xc2\xb0" "C \xe2\x86\x91"), "numbers, punctuation, symbols survive");
    check(display_upper(out, 3, "abc") < 0, "too small a buffer refused");

    /* the built-in fallback: digits and units, the width as stock's */
    struct display_font bf;
    display_font_free(&f); check(display_font_load(&f, "{}", 2) < 0 && !f.n, "not a glyph map: refused");
    check(!display_font_builtin(&bf) && display_font_glyph(&bf, '2') && !display_font_glyph(&bf, 'A')
          && display_line_build(&bf, "21\xc2\xb0" "C", 0, &l) == 0 && l.width == 16, "builtin: digits and units, 21°C 16 columns");
    check(display_line_build(&bf, "A", 0, &l) == 0 && l.g[0] == display_font_glyph(&bf, '?'), "builtin: a letter falls back to ?");
    display_font_free(&bf);
    display_font_free(&f);

    printf("displaytext_test: %s\n", fails ? "FAILED" : "all ok");
    return fails != 0;
}
