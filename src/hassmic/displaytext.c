#include "displaytext.h"
#include "json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void glyph_from_rows(struct display_glyph *g, const char *cp, int width, const char *rows)
{
    memset(g, 0, sizeof *g);
    snprintf(g->ch, sizeof g->ch, "%s", cp);
    g->width = (unsigned char)width;
    for (int r = 0; r < DISPLAY_TEXT_ROWS; r++) for (int c = 0; c < width && c < DISPLAY_TEXT_COLS; c++)
        if (rows[r * width + c] == '#') g->cols[c] |= (unsigned char)(1u << r);
}

static int font_add(struct display_font *f, const struct display_glyph *g)
{
    if (f->n == f->cap) {
        int cap = f->cap ? f->cap * 2 : 64;
        struct display_glyph *n = realloc(f->g, (size_t)cap * sizeof *n);
        if (!n) return -1;
        f->g = n; f->cap = cap;
    }
    f->g[f->n++] = *g;
    return 0;
}

static int find_slot(const struct display_font *f, const char *ch)
{
    for (int i = 0; i < f->n; i++) if (!strcmp(f->g[i].ch, ch)) return i;
    return -1;
}


/* Additional glyphs we draw ourselves (not taken from the device's stock LEDSegmentConfig.json): the pause mark,
 * the up/down arrows, the fog symbol and a fallback percent sign.  They are only added when the loaded map lacks the
 * code point, so a stock glyph with the same character always wins. */
static int font_add_own(struct display_font *f)
{
    static const struct { const char *cp; int w; const char *rows; } own[] = {
        { "%", 5, "##..#" "#..##" "..#.." ".#.##" "#..##" },
        { "\xe2\x86\x91", 3, ".#." "###" ".#." ".#." ".#." },              /* ↑ */
        { "\xe2\x86\x93", 3, ".#." ".#." ".#." "###" ".#." },              /* ↓ */
        { "\xe2\x8f\xb8", 5, "##.##" "##.##" "##.##" "##.##" "##.##" },    /* ⏸ */
        { "\xf0\x9f\x8c\xab", 7, ".#.#.#." "......." "#.#.#.#" "......." ".#.#.#." }, /* 🌫 */
    };
    for (size_t i = 0; i < sizeof own / sizeof *own; i++) {
        if (find_slot(f, own[i].cp) >= 0) continue;
        struct display_glyph g;
        glyph_from_rows(&g, own[i].cp, own[i].w, own[i].rows);
        if (font_add(f, &g)) return -1;
    }
    return 0;
}

int display_font_load(struct display_font *f, const char *json, size_t len)
{
    struct json j = { 0 };
    memset(f, 0, sizeof *f);
    if (!json || !len || json_parse(&j, json, len)) { json_free(&j); return -1; }
    /* the file is a list of one object (stock's own); an object by itself is taken too */
    int root = 0;
    if (json_type(&j, 0) == J_ARR) root = json_first(&j, 0);
    int chars = json_get(&j, root, "Characters");
    if (json_type(&j, chars) != J_OBJ) { json_free(&j); return -1; }
    for (int k = json_first(&j, chars); k >= 0; ) {
        char key[16] = "";
        json_str(&j, k, key, sizeof key);
        int val = json_next(&j, chars, k);
        if (val < 0) break;
        const char *p = key, *e = key + strlen(key); uint32_t cp;
        int l = display_utf8_next(&p, e, &cp);
        if (l > 0 && p == e && cp != 0xfe0e && cp != 0xfe0f && find_slot(f, key) < 0 && json_type(&j, val) == J_ARR) {
            struct display_glyph g; memset(&g, 0, sizeof g);
            snprintf(g.ch, sizeof g.ch, "%s", key);
            int maxc = -1;
            JSON_EACH(&j, val, d) {
                long long idx = json_int(&j, d, -1);
                if (idx < 0 || idx >= DISPLAY_TEXT_COLS * DISPLAY_TEXT_ROWS) continue;
                int c = (int)idx / DISPLAY_TEXT_ROWS, r = (int)idx % DISPLAY_TEXT_ROWS;
                g.cols[c] |= (unsigned char)(1u << r);
                if (c > maxc) maxc = c;
            }
            g.width = (unsigned char)(maxc + 1);
            if (!g.width) g.width = cp == ' ' ? 2 : 1;
            if (font_add(f, &g)) { display_font_free(f); json_free(&j); return -1; }
        }
        k = json_next(&j, chars, val);
    }
    json_free(&j);
    if (!f->n) return -1;
    if (find_slot(f, " ") < 0) {
        struct display_glyph sp; glyph_from_rows(&sp, " ", 2, "..........");
        if (font_add(f, &sp)) { display_font_free(f); return -1; }
    }
    if (font_add_own(f)) { display_font_free(f); return -1; }
    return 0;
}

void display_font_free(struct display_font *f)
{
    free(f->g); memset(f, 0, sizeof *f);
}

int display_font_builtin(struct display_font *f)
{
    static const struct { const char *cp; int w; const char *rows; } tab[] = {
        { " ", 2, ".........." },
        { "0", 4, "####" "#..#" "#..#" "#..#" "####" },
        { "1", 3, "..#" "..#" "..#" "..#" "..#" },
        { "2", 4, "####" "...#" "####" "#..." "####" },
        { "3", 4, "####" "...#" "####" "...#" "####" },
        { "4", 4, "#..#" "#..#" "####" "...#" "...#" },
        { "5", 4, "####" "#..." "####" "...#" "####" },
        { "6", 4, "#..." "#..." "####" "#..#" "####" },
        { "7", 4, "####" "...#" "...#" "...#" "...#" },
        { "8", 4, "####" "#..#" "####" "#..#" "####" },
        { "9", 4, "####" "#..#" "####" "...#" "...#" },
        { "-", 3, "..." "..." "###" "..." "..." },
        { ".", 1, "." "." "." "." "#" },
        { "\xc2\xb0", 2, "##" "##" ".." ".." ".." },
        { "C", 4, ".##." "#..#" "#..." "#..#" ".##." },
        { "F", 4, "####" "#..." "###." "#..." "#..." },
        { "%", 5, "##..#" "#..##" "..#.." ".#.##" "#..##" },
        { "?", 3, "###" "..#" ".##" "..." ".#." },
    };
    memset(f, 0, sizeof *f);
    for (size_t i = 0; i < sizeof tab / sizeof *tab; i++) {
        struct display_glyph g;
        glyph_from_rows(&g, tab[i].cp, tab[i].w, tab[i].rows);
        if (font_add(f, &g)) { display_font_free(f); return -1; }
    }
    if (font_add_own(f)) { display_font_free(f); return -1; }
    return 0;
}

static int encode_cp(uint32_t cp, char ch[8])
{
    int n = 0;
    if (cp < 0x80) ch[n++] = (char)cp;
    else if (cp < 0x800) { ch[n++] = (char)(0xc0 | (cp >> 6)); ch[n++] = (char)(0x80 | (cp & 0x3f)); }
    else if (cp < 0x10000) { ch[n++] = (char)(0xe0 | (cp >> 12)); ch[n++] = (char)(0x80 | ((cp >> 6) & 0x3f)); ch[n++] = (char)(0x80 | (cp & 0x3f)); }
    else { ch[n++] = (char)(0xf0 | (cp >> 18)); ch[n++] = (char)(0x80 | ((cp >> 12) & 0x3f)); ch[n++] = (char)(0x80 | ((cp >> 6) & 0x3f)); ch[n++] = (char)(0x80 | (cp & 0x3f)); }
    ch[n] = 0;
    return n;
}

const struct display_glyph *display_font_glyph(const struct display_font *f, uint32_t cp)
{
    char ch[8];
    encode_cp(cp, ch);
    int i = find_slot(f, ch);
    return i >= 0 ? &f->g[i] : NULL;
}

int display_utf8_next(const char **pp, const char *end, uint32_t *cp)
{
    const unsigned char *p = (const unsigned char *)*pp;
    if (p >= (const unsigned char *)end) return 0;
    unsigned c = p[0];
    int len; uint32_t v;
    if (c < 0x80) { len = 1; v = c; }
    else if (c >= 0xc2 && c <= 0xdf) { len = 2; v = c & 0x1f; }
    else if (c >= 0xe0 && c <= 0xef) { len = 3; v = c & 0x0f; }
    else if (c >= 0xf0 && c <= 0xf4) { len = 4; v = c & 0x07; }
    else return -1;
    if (p + len > (const unsigned char *)end) return -1;
    for (int i = 1; i < len; i++) {
        if ((p[i] & 0xc0) != 0x80) return -1;
        v = (v << 6) | (p[i] & 0x3f);
    }
    if ((len == 3 && v < 0x800) || (len == 4 && (v < 0x10000 || v > 0x10ffff)) || (v >= 0xd800 && v <= 0xdfff)) return -1;
    *pp += len;
    if (cp) *cp = v;
    return len;
}

int display_utf8_valid(const char *s, size_t *bytes)
{
    size_t n, i = 0;
    if (!s || (n = strlen(s)) > 255) return 0;
    while (i < n) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 && c != '\n') return 0;
        if (c < 0x80) { i++; continue; }
        const char *p = s + i, *end = s + n; uint32_t cp;
        int l = display_utf8_next(&p, end, &cp);
        if (l <= 0) return 0;
        i = (size_t)(p - s);
    }
    if (bytes) *bytes = n;
    return 1;
}

int display_upper(char *out, size_t outsz, const char *in)
{
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p;) {
        unsigned c = *p, second = 0;
        if (c < 0x80) {
            if (c >= 'a' && c <= 'z') c -= 32;
            if (n + 2 > outsz) return -1;
            out[n++] = (char)c; p++;
        } else if (c == 0xc3 && p[1] >= 0x80 && p[1] <= 0xbf) {
            if (p[1] == 0x9f) {                                  /* ß -> "SS" */
                if (n + 3 > outsz) return -1;
                out[n++] = 'S'; out[n++] = 'S'; p += 2; continue;
            }
            if (p[1] == 0xbf) { c = 0xc5; second = 0xb8; }       /* ÿ -> Ÿ */
            else if (p[1] >= 0xa0 && p[1] <= 0xaf) second = p[1] - 0x20;
            else if (p[1] >= 0xb1 && p[1] <= 0xb6) second = p[1] - 0x20;
            else if (p[1] >= 0xb8 && p[1] <= 0xbc) second = p[1] - 0x20;
            else second = p[1];
            if (n + 3 > outsz) return -1;
            out[n++] = (char)c; out[n++] = (char)second; p += 2;
        } else {
            unsigned take = c >= 0xc2 && c <= 0xdf ? 2 : c >= 0xe0 && c <= 0xef ? 3 : c >= 0xf0 && c <= 0xf4 ? 4 : 0;
            if (take) for (unsigned j = 1; j < take; j++)
                if ((p[j] & 0xc0) != 0x80) { take = 1; break; }
            if (!take) take = 1;
            if (n + take + 1 > outsz) return -1;
            memcpy(out + n, p, take); n += take; p += take;
        }
    }
    out[n] = 0;
    return (int)n;
}

static const struct display_glyph *lookup_or_fallback(const struct display_font *f, uint32_t cp, char cbuf[8])
{
    const struct display_glyph *g = display_font_glyph(f, cp);
    if (g) return g;
    encode_cp(cp, cbuf);
    char up[8]; if (display_upper(up, sizeof up, cbuf) > 0) {
        const char *p = up; uint32_t ucp;
        if (display_utf8_next(&p, up + strlen(up), &ucp) > 0 && *p == 0) {
            g = display_font_glyph(f, ucp);
            if (g) return g;
        }
    }
    g = display_font_glyph(f, '?');
    if (g) return g;
    return display_font_glyph(f, ' ');
}

int display_line_build(const struct display_font *f, const char *text, int uppercase, struct display_line *out)
{
    char tmp[DISPLAY_TEXT_MAX];
    out->n = 0; out->width = 0;
    if (!f || !text) return -1;
    if (!display_utf8_valid(text, NULL)) return -1;
    if (uppercase) {
        if (display_upper(tmp, sizeof tmp, text) < 0) return -1;
        text = tmp;
    }
    const char *p = text, *end = text + strlen(text);
    while (p < end) {
        uint32_t cp;
        int l = display_utf8_next(&p, end, &cp);
        if (l <= 0) return -1;
        if (cp == 0xfe0e || cp == 0xfe0f) continue;               /* emoji presentation selectors: one glyph per point */
        if (cp == '\n' || cp == '\r' || cp == '\t') cp = ' ';
        char cbuf[8] = { 0 };
        const struct display_glyph *g = lookup_or_fallback(f, cp, cbuf);
        if (!g) continue;
        if (out->n >= DISPLAY_LINE_MAX) return -1;
        if (out->n) out->width++;                                  /* one empty column between glyphs */
        out->g[out->n] = g; out->x[out->n] = out->width; out->n++;
        out->width += g->width;
    }
    return 0;
}

int display_line_scrolls(const struct display_line *l) { return l->width > DISPLAY_TEXT_COLS; }

void display_line_draw(const struct display_line *l, int shift, unsigned char canvas[DISPLAY_TEXT_ROWS][DISPLAY_TEXT_COLS])
{
    int centered = l->width <= DISPLAY_TEXT_COLS;
    int cycle = l->width + DISPLAY_SCROLL_GAP;
    int pos = centered || shift <= 0 ? 0 : shift % cycle;
    int base = centered ? (DISPLAY_TEXT_COLS - l->width) / 2 : 0;
    for (int i = 0; i < l->n; i++) {
        const struct display_glyph *g = l->g[i];
        int x0 = base + l->x[i] - pos;
        for (int copy = 0; copy < (centered ? 1 : 2); copy++) {
            int gx = x0 + (centered ? 0 : copy * cycle);
            for (int c = 0; c < g->width; c++) {
                int cx = gx + c;
                if (cx < 0 || cx >= DISPLAY_TEXT_COLS) continue;
                unsigned char bits = g->cols[c];
                for (int r = 0; r < DISPLAY_TEXT_ROWS; r++)
                    if (bits & (1u << r)) canvas[r][cx] = 1;
            }
            if (centered) break;
        }
    }
}

long long display_line_auto_ms(int width, int ms_per_col)
{
    if (ms_per_col < 1) ms_per_col = 1;
    if (width <= DISPLAY_TEXT_COLS) return 3000;
    return (long long)width * ms_per_col + ms_per_col / 2;    /* one full pass; the expiry falls before the wrap */
}
