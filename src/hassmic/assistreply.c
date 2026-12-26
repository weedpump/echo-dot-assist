/* The Assist reply's facts on the Cheesecake matrix display (the display_assist_replies setting).
 * The reply text Home Assistant's pipeline speaks (proto_esphome.c on_event, EV_TTS_START) is read
 * for the few things the display can show as one line: a temperature with its weather symbol, a
 * day's high and low, a humidity or a battery level — in German and English.  The reading is
 * conservative on purpose: a number is only taken when the reply itself ties it to the fact (a
 * temperature needs "Grad"/"degrees"/"°" beside it, a percentage needs "Akku"/"battery" or
 * "Luftfeuchtigkeit"/"humidity" in the reply or in the question asked), so a reply about anything
 * else — a timer, a light, a recipe — shows nothing and the display keeps its clock.  What is
 * shown is only symbols, digits and the degree sign, all in devices/cheesecake/LEDSegmentConfig
 * .json's glyph map, so no uppercasing is needed here.  The extraction is a pure function, held to
 * those examples by tests/unit/assistreply_test.c. */
#include "assistreply.h"
#include "displayd.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The symbols the display has for this (LEDSegmentConfig.json): ☀ ☁ ⛅ 🌧 🌨 🌩 🌬 ↑ ↓ ° % */
#define ICON_PART  "\xe2\x9b\x85"     /* ⛅ partly cloudy */
#define ICON_SUN   "\xe2\x98\x80"     /* ☀ */
#define ICON_CLOUD "\xe2\x98\x81"     /* ☁ */
#define ICON_RAIN  "\xf0\x9f\x8c\xa7" /* 🌧 */
#define ICON_SNOW  "\xf0\x9f\x8c\xa8" /* 🌨 */
#define ICON_STORM "\xf0\x9f\x8c\xa9" /* 🌩 */
#define ICON_WIND  "\xf0\x9f\x8c\xac" /* 🌬 */
#define ARROW_UP   "\xe2\x86\x91"     /* ↑ */
#define ARROW_DOWN "\xe2\x86\x93"     /* ↓ */
#define DEGREE_C   "\xc2\xb0" "C"     /* split: the hex escape would swallow the C */
#define DEGREE_F   "\xc2\xb0" "F"

#define MAXNUMS 12

/* Lower-case for matching: ASCII letters, À..Þ to à..þ (ß and × stay), Ÿ to ÿ.  Enough for the
 * German and English words below; anything else is copied.  A text too long for dst folds to
 * nothing, which shows nothing — the conservative way out. */
static size_t fold(char *dst, size_t cap, const char *src)
{
    size_t n = 0;
    const unsigned char *p = (const unsigned char *)src;
    for (; *p;) {
        unsigned char c = *p, out[4];
        unsigned len = 1;
        if (c < 0x80) { if (c >= 'A' && c <= 'Z') c += 32; out[0] = c; }
        else if (c == 0xc3 && p[1] >= 0x80 && p[1] <= 0xbf) {         /* U+00C0..U+00FF */
            unsigned s = p[1];
            if (s >= 0x80 && s <= 0x9e && s != 0x97) s += 0x20;       /* À..Þ to à..þ, × stays */
            out[0] = 0xc3; out[1] = (char)s; len = 2;
        } else if (c == 0xc5 && p[1] == 0xb8) {                       /* Ÿ to ÿ */
            out[0] = 0xc3; out[1] = 0xbf; len = 2;
        } else {
            len = c >= 0xc2 && c <= 0xdf ? 2 : c >= 0xe0 && c <= 0xef ? 3 : c >= 0xf0 && c <= 0xf4 ? 4 : 1;
            for (unsigned j = 1; j < len; j++) if ((p[j] & 0xc0) != 0x80) { len = 1; break; }
            memcpy(out, p, len);
        }
        if (n + len >= cap) { dst[0] = 0; return 0; }
        memcpy(dst + n, out, len); n += len; p += len;
    }
    dst[n] = 0;
    return n;
}

/* Whether needle occurs in hay with no letter or digit before it ("rain" is not found in "brain",
 * "low" not in "below"); it may end mid-word, so "grad" finds "grade" and "snow" finds "snowy". */
static int kw(const char *hay, const char *needle)
{
    size_t nl = strlen(needle);
    for (const char *p = hay; (p = strstr(p, needle)); p += nl)
        if (p == hay || !isalnum((unsigned char)p[-1])) return 1;
    return 0;
}

/* Whether needle occurs in hay as a whole word: no letter or digit before it and none after
 * ("sonne" is not found in "Sonntag", "clear" not in "clearly"). */
static int kwb(const char *hay, const char *needle)
{
    size_t nl = strlen(needle);
    for (const char *p = hay; (p = strstr(p, needle)); p += nl)
        if ((p == hay || !isalnum((unsigned char)p[-1])) && !isalnum((unsigned char)p[nl])) return 1;
    return 0;
}

/* The text before a number (at most 40 bytes of it): 1 when it says "high" (höchst, maximal, …),
 * 2 when it says "low" (tiefst, minimal, …), the keyword nearest the number winning, 0 when it
 * says neither. */
static int before_kind(const char *w)
{
    static const char *const highs[] = { "h\u00f6chst", "maximal", "maximum", "highest", "high", NULL };
    static const char *const lows[] = { "tiefst", "minimal", "minimum", "lowest", "low", NULL };
    int best = 0; size_t bestpos = 0;
    for (int k = 0; k < 2; k++) {
        const char *const *list = k ? lows : highs;
        for (int i = 0; list[i]; i++) {
            size_t nl = strlen(list[i]);
            const char *p = w;
            while ((p = strstr(p, list[i]))) {
                size_t pos = (size_t)(p - w);
                if ((p == w || !isalnum((unsigned char)p[-1])) && pos > bestpos) { bestpos = pos; best = k + 1; }
                p += nl;
            }
        }
    }
    return best;
}

/* The numbers in s: optional '-', digits, optional '.' digits.  Their text, positions, whole part
 * and whether they had a fraction; at most max.  A number too long to copy counts as far out of
 * range as anything gets. */
static int scan_nums(const char *s, char vals[MAXNUMS][12], int *ps, int *pe, int *val, int *frac, int max)
{
    int n = 0;
    for (const char *p = s; *p && n < max;) {
        if ((*p >= '0' && *p <= '9') || (*p == '-' && p[1] >= '0' && p[1] <= '9')) {
            const char *st = p;
            if (*p == '-') p++;
            while (*p >= '0' && *p <= '9') p++;
            int f = 0;
            if (*p == '.' && p[1] >= '0' && p[1] <= '9') { f = 1; p++; while (*p >= '0' && *p <= '9') p++; }
            size_t len = (size_t)(p - st);
            ps[n] = (int)(st - s); pe[n] = (int)(p - s); frac[n] = f;
            if (len < sizeof vals[n]) { memcpy(vals[n], st, len); vals[n][len] = 0; val[n] = atoi(vals[n]); }
            else { vals[n][0] = 0; val[n] = 100000; }
            n++;
            continue;
        }
        p++;
    }
    return n;
}

/* Whether the number at i is tied to a temperature: "°", "°C", "°F", "grad", "grade", "degree",
 * "degrees" beside it.  *unit_f gets Fahrenheit when the reply says so ("Grade Fahrenheit",
 * "°F").  Temperatures outside -60..60 are not weather and are refused. */
static int temp_kind(const char *folded, int i, const char vals[][12], const int pe[], int *unit_f)
{
    const char *q = folded + pe[i];
    while (*q == ' ') q++;
    int f = 0;
    if (q[0] == '\xc2' && q[1] == '\xb0') {                          /* ° */
        if (q[2] == 'f') f = 1;
        else if (isalpha((unsigned char)q[2])) return 0;             /* ° followed by another letter: not a unit */
    } else if (!strncmp(q, "grad", 4) || !strncmp(q, "degree", 6)) {
        /* "fahrenheit" in the few words after the number makes it Fahrenheit */
        char tail[32];
        size_t tl = strlen(q); if (tl > sizeof tail - 1) tl = sizeof tail - 1;
        memcpy(tail, q, tl); tail[tl] = 0;
        if (kw(tail, "fahrenheit")) f = 1;
    } else return 0;
    int v = atoi(vals[i]);
    if (f ? (v < -76 || v > 140) : (v < -60 || v > 60)) return 0;   /* Fahrenheit reads higher; both bounds are weather */
    *unit_f = f;
    return 1;
}

int assist_reply_extract(const char *reply, const char *question, char *out, size_t cap)
{
    char folded[1200], asked[600];
    if (!reply || !*reply) return 0;
    if (!fold(folded, sizeof folded, reply)) return 0;
    if (question && *question) fold(asked, sizeof asked, question); else asked[0] = 0;

    char vals[MAXNUMS][12]; int ps[MAXNUMS], pe[MAXNUMS], val[MAXNUMS], frac[MAXNUMS], used[MAXNUMS] = { 0 };
    int nn = scan_nums(folded, vals, ps, pe, val, frac, MAXNUMS);

    /* The weather symbol, the most specific first ("teilweise bewölkt" before "bewölkt", "gewitter"
     * before "regen"): the reply's own words only. */
    const char *icon = NULL;
    if (kw(folded, "gewitter") || kw(folded, "thunder")) icon = ICON_STORM;
    else if (kw(folded, "schnee") || kw(folded, "snow")) icon = ICON_SNOW;
    else if (kw(folded, "regen") || kw(folded, "rain") || kw(folded, "schauer") || kw(folded, "shower")) icon = ICON_RAIN;
    else if (kw(folded, "wind") || kw(folded, "st\u00fcrm") || kw(folded, "sturm")) icon = ICON_WIND;
    else if (kw(folded, "teilweise bew\u00f6lkt") || kw(folded, "partly cloudy")) icon = ICON_PART;
    else if (kw(folded, "bew\u00f6lkt") || kw(folded, "cloudy") || kw(folded, "bedeckt") || kw(folded, "overcast") ||
             kw(folded, "tr\u00fcb") || kw(folded, "wolkig") || kw(folded, "grau") || kw(folded, "gray")) icon = ICON_CLOUD;
    else if (kw(folded, "sonnig") || kw(folded, "sunny") || kwb(folded, "sonne") || kw(folded, "klar") || kwb(folded, "clear")) icon = ICON_SUN;

    /* "zwischen 3 und 12 Grad" / "between 3 and 12 degrees": one pair, the first the low. */
    int hi_i = -1, lo_i = -1, temp_i = -1, unit_f = 0;
    const char *zw = strstr(folded, "zwischen ");
    if (!zw || !kw(folded, "zwischen")) zw = NULL;
    const char *bw = strstr(folded, "between ");
    if (bw && !kw(folded, "between")) bw = NULL;
    const char *range = zw ? zw : bw;
    if (range) {
        int first = -1, second = -1;
        for (int i = 0; i < nn; i++) {
            if (ps[i] < (int)(range - folded)) continue;
            if (first < 0) { first = i; continue; }
            if (second < 0) { second = i; break; }
        }
        if (first >= 0 && second >= 0 && val[first] >= -60 && val[first] <= 60 && temp_kind(folded, second, vals, pe, &unit_f)) {
            /* the two must be joined by "und" or "and" ("zwischen 3 und 12", "between 3 and 12") */
            const char *gap = folded + pe[first];
            size_t gl = (size_t)(ps[second] - pe[first]);
            char g[64]; if (gl > sizeof g - 1) gl = sizeof g - 1;
            memcpy(g, gap, gl); g[gl] = 0;
            if (kw(g, "und") || kw(g, "and")) {
                lo_i = first; hi_i = second; used[first] = used[second] = 1;
            }
        }
    }

    /* Every other number tied to a temperature: high, low, or the temperature itself. */
    for (int i = 0; i < nn && (hi_i < 0 || lo_i < 0); i++) {
        if (used[i] || !temp_kind(folded, i, vals, pe, &unit_f)) continue;
        char wbuf[48];
        size_t wlen = (size_t)ps[i]; if (wlen > sizeof wbuf - 1) wlen = sizeof wbuf - 1;
        memcpy(wbuf, folded + ps[i] - wlen, wlen); wbuf[wlen] = 0;   /* the window ends at the number */
        int kind = before_kind(wbuf);
        if (kind == 1 && hi_i < 0) hi_i = i;
        else if (kind == 2 && lo_i < 0) lo_i = i;
        else if (kind == 0 && temp_i < 0) temp_i = i;
        used[i] = 1;
    }

    /* A percentage: only one whose subject the reply (or the question asked) names — a battery or
     * the humidity.  A rain chance, a score or anything else's percentage shows nothing. */
    int pct_i = -1;
    for (int i = 0; i < nn && pct_i < 0; i++) {
        if (used[i]) continue;
        const char *q = folded + pe[i];
        while (*q == ' ') q++;
        int is_pct = *q == '%' || !strncmp(q, "prozent", 7) || !strncmp(q, "percent", 7);
        if (!is_pct || val[i] < 0 || val[i] > 100) continue;
        /* "luftfeuchtigkeit" and not "feuchtigkeit": the latter is a letter-inside-word match nowhere
         * (kw refuses a letter before it) and compounds like "Niederschlagsfeuchtigkeit" would pass */
        if (kw(folded, "akku") || kw(folded, "batterie") || kw(folded, "battery") ||
            kw(folded, "luftfeuchtigkeit") || kw(folded, "humidity") ||
            kw(asked, "akku") || kw(asked, "batterie") || kw(asked, "battery") ||
            kw(asked, "luftfeuchtigkeit") || kw(asked, "humidity")) { pct_i = i; used[i] = 1; }
    }

    /* One line: the pair, else one temperature (with its arrow when it is a high or a low), else
     * the percentage.  Only symbols, digits and the degree sign, all in the font's map. */
    char buf[64]; int n = 0;
    const char *unit = unit_f ? DEGREE_F : DEGREE_C;
    if (hi_i >= 0 && lo_i >= 0) {
        if (icon) n += snprintf(buf + n, sizeof buf - n, "%s ", icon);
        n += snprintf(buf + n, sizeof buf - n, ARROW_UP "%s%s " ARROW_DOWN "%s%s", vals[hi_i], unit, vals[lo_i], unit);
    } else if (hi_i >= 0 || lo_i >= 0 || temp_i >= 0) {
        int i = hi_i >= 0 ? hi_i : lo_i >= 0 ? lo_i : temp_i;
        const char *arrow = hi_i >= 0 ? ARROW_UP : lo_i >= 0 ? ARROW_DOWN : "";
        if (icon) n += snprintf(buf + n, sizeof buf - n, "%s ", icon);
        n += snprintf(buf + n, sizeof buf - n, "%s%s%s", arrow, vals[i], unit);
    } else if (pct_i >= 0) {
        n = snprintf(buf, sizeof buf, "%s%%", vals[pct_i]);
    } else return 0;
    if (n <= 0 || (size_t)n >= sizeof buf || (size_t)n >= cap) return 0;
    memcpy(out, buf, (size_t)n + 1);
    return 1;
}

int assist_reply_render(const char *reply, const char *question, int timeout_seconds)
{
    char text[64];
    if (!assist_reply_extract(reply, question, text, sizeof text)) return 0;
    return displayd_render(text, timeout_seconds) == 0 ? 1 : -1;
}