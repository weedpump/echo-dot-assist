/* The Assist reply's facts on the Cheesecake matrix display (the display_assist_replies setting).
 * The reply text Home Assistant's pipeline speaks (proto_esphome.c on_event, EV_TTS_START) is read
 * for the few things the display can show as one line: a temperature with its weather symbol, a
 * day's high and low, a humidity or a battery level — in German and English.  The reading is
 * conservative on purpose: a number is only taken when the reply itself ties it to the fact (a
 * temperature needs "Grad"/"degrees"/"°" beside it, a percentage needs its subject — "Akku"/
 * "battery"/"Luftfeuchtigkeit"/"humidity" — near the number itself, the question asked deciding
 * only when nothing is near it), so a reply about anything else — a timer, a light, a recipe —
 * shows nothing and the display keeps its clock.  What is shown is only symbols, digits, the point,
 * the degree sign, '%' and the arrows, all in devices/cheesecake/LEDSegmentConfig.json's glyph
 * map, so no uppercasing is needed here.  Numbers show as written but for a decimal comma, which
 * becomes a point (the font has it, and one form reads the same in German and English); a spoken
 * ("minus") or Unicode minus becomes "-".  The extraction is a pure function, held to those
 * examples by tests/unit/assistreply_test.c. */
#include "assistreply.h"
#include "display.h"
#include "displayd.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* The symbols the display has for this (LEDSegmentConfig.json): ☀ ☁ ⛅ 🌧 🌨 🌩 🌬 🌫 ↑ ↓ ° % */
#define ICON_PART  "\xe2\x9b\x85"     /* ⛅ partly cloudy */
#define ICON_SUN   "\xe2\x98\x80"     /* ☀ */
#define ICON_CLOUD "\xe2\x98\x81"     /* ☁ */
#define ICON_RAIN  "\xf0\x9f\x8c\xa7" /* 🌧 */
#define ICON_SNOW  "\xf0\x9f\x8c\xa8" /* 🌨 */
#define ICON_STORM "\xf0\x9f\x8c\xa9" /* 🌩 */
#define ICON_WIND  "\xf0\x9f\x8c\xac" /* 🌬 */
#define ICON_FOG   "\xf0\x9f\x8c\xab" /* 🌫 U+1F32B, the map's own fog glyph */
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

/* Whether needle occurs in hay that a negation does not precede: "kein Regen", "keinen Regen",
 * "ohne Regen", "nicht", "no rain", "not", "without rain" do not count as the thing named.  The
 * negation is the word just before the occurrence (word-boundary checked on both sides); an
 * occurrence elsewhere that nothing negates still counts. */
static int kwn(const char *hay, const char *needle)
{
    static const char *const neg[] = { "kein", "keine", "keiner", "keines", "keinen", "keinem", "keins",
                                       "ohne", "nicht", "no", "not", "without", NULL };
    size_t nl = strlen(needle);
    for (const char *p = hay; (p = strstr(p, needle)); p += nl) {
        if (p != hay && isalnum((unsigned char)p[-1])) continue;
        const char *q = p;
        while (q > hay && q[-1] == ' ') q--;                    /* q sits before the word before it */
        int negated = 0;
        for (int i = 0; neg[i]; i++) {
            size_t wl = strlen(neg[i]);
            if (q >= hay + wl && !memcmp(q - wl, neg[i], wl) &&
                (q - wl == hay || !isalnum((unsigned char)q[-(long)wl - 1]))) { negated = 1; break; }
        }
        if (!negated) return 1;
    }
    return 0;
}

/* The text before a number (at most 40 bytes of it): 1 when it says "high" (höchst, maximal, …),
 * 2 when it says "low" (tiefst, minimal, …), the keyword nearest the number winning, 0 when it
 * says neither.  A keyword at the very start of the window counts too ("Höchstwert 12 Grad"). */
static int before_kind(const char *w)
{
    static const char *const highs[] = { "h\u00f6chst", "maximal", "maximum", "highest", "high", NULL };
    static const char *const lows[] = { "tiefst", "minimal", "minimum", "lowest", "low", NULL };
    int best = 0; size_t bestpos = 0; int have = 0;
    for (int k = 0; k < 2; k++) {
        const char *const *list = k ? lows : highs;
        for (int i = 0; list[i]; i++) {
            size_t nl = strlen(list[i]);
            const char *p = w;
            while ((p = strstr(p, list[i]))) {
                size_t pos = (size_t)(p - w);
                if ((p == w || !isalnum((unsigned char)p[-1])) && (!have || pos > bestpos)) { bestpos = pos; best = k + 1; have = 1; }
                p += nl;
            }
        }
    }
    return best;
}

/* The ~48 bytes of folded text before the number at ps_i: high/low, direction and subject words
 * are read from this window, never from the reply as a whole. */
static void window_before(const char *folded, int ps_i, char *buf, size_t cap)
{
    size_t len = (size_t)ps_i; if (len > cap - 1) len = cap - 1;
    memcpy(buf, folded + ps_i - len, len); buf[len] = 0;
}

/* A degree number whose window names a direction, a course or a turning angle is no weather
 * temperature ("Windrichtung 270 Grad", "Kurs 45 Grad", "Drehe das Bild um 45 Grad"): a whole-word
 * keyword in the ~40 bytes before it refuses it.  "wind" alone does not guard — "Windig, 10 Grad."
 * is a temperature — and neither does "aus": it is a common preposition ("Die Temperatur aus dem
 * Büro beträgt 21°C") and no direction word by itself. */
static int deg_guard(const char *w)
{
    static const char *const dirs[] = { "windrichtung", "richtung", "kompass", "compass", "azimut",
                                        "azimuth", "course", "kurs", "bearing", "direction",
                                        "winkel", "angle", "drehe", "drehen", "dreht", "drehte",
                                        "gedreht", "drehung", "rotation", "rotate", "rotated", NULL };
    for (int i = 0; dirs[i]; i++)
        if (kwb(w, dirs[i])) return 1;
    return 0;
}

/* A percentage's subject, found near the number itself: the keyword closest to it in the ~40 bytes
 * before it and the ~48 after it decides.  "Akku"/"Batterie"/"battery" and "Luftfeuchtigkeit"/
 * "humidity" are subjects; "Regen"/"rain"/"Schnee"/"chance" and the rest refuse (a rain chance is
 * no battery or humidity).  A keyword in the post window that stands right before the next number
 * is that number's subject, not this one's ("40 Prozent und die Luftfeuchtigkeit 70 Prozent": the
 * humidity belongs to 70, so the rain chance at 40 refuses it).  The question asked decides only
 * when nothing is near the number, and an exclusion anywhere in the reply beats the question. */
static int pct_subject(const char *folded, size_t ps_i, size_t pe_i, const char *asked)
{
    static const char *const subs[] = { "akku", "batterie", "battery", "luftfeuchtigkeit", "humidity", NULL };
    static const char *const excl[] = { "regen", "rain", "schauer", "shower", "niederschlag", "chance",
                                        "schnee", "snow", "gewitter", "thunder", NULL };
    size_t prelen = ps_i < 40 ? ps_i : 40;
    const char *pre = folded + ps_i - prelen;
    char post[49];
    size_t postlen = strlen(folded + pe_i); if (postlen > 48) postlen = 48;
    memcpy(post, folded + pe_i, postlen); post[postlen] = 0;
    int bestsub = -1; size_t bestdist = (size_t)-1;
    for (int s = 0; s < 2; s++) {
        const char *const *list = s ? excl : subs;
        for (int i = 0; list[i]; i++) {
            size_t nl = strlen(list[i]);
            const char *p = pre;
            while ((p = strstr(p, list[i]))) {
                /* a window that begins mid-word is no word boundary: only the reply's start is one */
                if (p == folded || !isalnum((unsigned char)p[-1])) {
                    size_t dist = prelen - ((size_t)(p - pre) + nl);
                    if (dist < bestdist || (dist == bestdist && s)) { bestdist = dist; bestsub = s; }
                }
                p += nl;
            }
            p = post;
            while ((p = strstr(p, list[i]))) {
                if (p == post || !isalnum((unsigned char)p[-1])) {
                    const char *a = p + nl;
                    while (*a == ' ') a++;
                    if (*a >= '0' && *a <= '9') { p += nl; continue; }   /* the next number's subject */
                    size_t dist = (size_t)(p - post);
                    if (dist < bestdist || (dist == bestdist && s)) { bestdist = dist; bestsub = s; }
                }
                p += nl;
            }
        }
    }
    if (bestsub == 0) return 1;
    if (bestsub == 1) return 0;
    /* nothing near the number: the question decides, unless the reply excludes itself anywhere */
    for (int i = 0; excl[i]; i++) if (kw(folded, excl[i])) return 0;
    for (int i = 0; subs[i]; i++) if (kw(asked, subs[i])) return 1;
    return 0;
}

/* The numbers in s: a sign ('-', U+2212, or the word "minus" just before them, word-boundary
 * checked), digits, an optional ',' or '.' and digits after it (the fraction kept, its mark
 * normalized to '.').  Their text (any sign normalized to '-'), positions, value and whether they
 * had a fraction; at most max.  The value is signed and fractional, so sorting and bounds see what
 * the text says ("-8" sorts below "-2", "3,9" above "3,1", "100,9" over 100) while the text stays
 * as written for display.  The integer part is converted with a bound: past 100000 the number
 * counts as far out of range as anything gets (100001), never overflows a conversion. */
static int scan_nums(const char *s, char vals[MAXNUMS][24], int *ps, int *pe, double *val, int *frac, int max)
{
    int n = 0;
    for (const char *p = s; *p && n < max;) {
        if (*p < '0' || *p > '9') { p++; continue; }
        const char *st = p;
        int neg = 0;
        if (st > s && st[-1] == '-') neg = 1;                                   /* '-' right before */
        else if (st >= s + 3 && !memcmp(st - 3, "\xe2\x88\x92", 3)) neg = 1;   /* U+2212 */
        else {
            const char *q = st;
            while (q > s && q[-1] == ' ') q--;
            if (q >= s + 5 && !memcmp(q - 5, "minus", 5) &&
                (q - 5 == s || !isalnum((unsigned char)q[-6]))) neg = 1;       /* the word "minus" */
        }
        const char *d0 = p;
        while (*p >= '0' && *p <= '9') p++;
        const char *d1 = p;
        int f = 0;
        if ((*p == ',' || *p == '.') && p[1] >= '0' && p[1] <= '9') { f = 1; p++; while (*p >= '0' && *p <= '9') p++; }
        double v = 0; int over = 0;
        for (const char *d = d0; d < d1; d++) { v = v * 10 + (*d - '0'); if (v > 100000) { over = 1; break; } }
        if (!over && f) {
            double scale = 1;
            for (const char *d = d1 + 1; *d >= '0' && *d <= '9'; d++) { scale /= 10; v += (*d - '0') * scale; }
        }
        if (!over && neg) v = -v;
        size_t len = (size_t)(p - st) + (neg ? 1 : 0);
        ps[n] = (int)(st - s); pe[n] = (int)(p - s); frac[n] = f;
        if (!over && len < sizeof vals[n]) {
            char *o = vals[n];
            if (neg) *o++ = '-';
            for (const char *d = st; d < p; d++) *o++ = *d == ',' ? '.' : *d;   /* one decimal mark on the display */
            *o = 0;
            val[n] = v;
        } else { vals[n][0] = 0; val[n] = 100001; }                            /* out of every range */
        n++;
    }
    return n;
}

/* Whether the number ending at pe_i is tied to a temperature, and in which unit: "°C"/"°F" (either
 * case) right after it, or "grad"/"grade"/"degree"/"degrees" after it — "fahrenheit" within the
 * words after it, and never beyond the next number (a later number's unit marks that number, not
 * this one), makes it Fahrenheit, never the value's height.  *is_f gets the unit of this number
 * alone.  1 when tied and within its unit's weather range, 0 when not tied, -1 when tied but out
 * of range: an explicitly marked number is never read as the other unit.  Temperatures outside
 * -60..60 Celsius (-76..140 Fahrenheit) are not weather and are refused. */
static int temp_kind(const char *folded, int pe_i, double v, int *is_f)
{
    const char *q = folded + pe_i;
    while (*q == ' ') q++;
    int f = 0;
    if (q[0] == '\xc2' && q[1] == '\xb0') {                          /* ° */
        if (q[2] == 'f' || q[2] == 'F') f = 1;
        else if (q[2] == 'c' || q[2] == 'C') f = 0;
        else if (isalpha((unsigned char)q[2])) return 0;             /* ° followed by another letter: not a unit */
    } else if (!strncmp(q, "grad", 4) || !strncmp(q, "degree", 6)) {
        /* "fahrenheit" in the words after this number, up to the next one */
        char tail[25]; size_t tl = 0;
        for (const char *r = q; *r && !(*r >= '0' && *r <= '9') && tl < sizeof tail - 1; r++) tail[tl++] = *r;
        tail[tl] = 0;
        if (kw(tail, "fahrenheit")) f = 1;
    } else return 0;
    if (f ? (v < -76 || v > 140) : (v < -60 || v > 60)) return -1;   /* Fahrenheit reads higher; both bounds are weather */
    *is_f = f;
    return 1;
}

int assist_reply_extract(const char *reply, const char *question, char *out, size_t cap)
{
    char folded[1200], asked[600];
    if (!reply || !*reply) return 0;
    if (!fold(folded, sizeof folded, reply)) return 0;
    if (question && *question) fold(asked, sizeof asked, question); else asked[0] = 0;

    char vals[MAXNUMS][24]; int ps[MAXNUMS], pe[MAXNUMS], frac[MAXNUMS], used[MAXNUMS] = { 0 };
    double val[MAXNUMS];
    int nn = scan_nums(folded, vals, ps, pe, val, frac, MAXNUMS);

    /* The weather symbol, the most specific first ("teilweise bewölkt" before "bewölkt", "gewitter"
     * before "regen"): the reply's own words only, and a condition a negation precedes ("kein
     * Regen", "no rain") is no condition.  Fog comes before the generic cloudy words: "neblig und
     * bewölkt" is fog, and "Nebel" covers "Nebelbildung", "fog" "foggy", "mist" "misty". */
    const char *icon = NULL;
    if (kwn(folded, "gewitter") || kwn(folded, "thunder")) icon = ICON_STORM;
    else if (kwn(folded, "schnee") || kwn(folded, "snow")) icon = ICON_SNOW;
    else if (kwn(folded, "regen") || kwn(folded, "rain") || kwn(folded, "schauer") || kwn(folded, "shower")) icon = ICON_RAIN;
    else if (kwn(folded, "wind") || kwn(folded, "st\u00fcrm") || kwn(folded, "sturm")) icon = ICON_WIND;
    else if (kwn(folded, "nebel") || kwn(folded, "neblig") || kwn(folded, "dunstig") ||
             kwn(folded, "fog") || kwn(folded, "mist")) icon = ICON_FOG;
    else if (kwn(folded, "teilweise bew\u00f6lkt") || kwn(folded, "partly cloudy")) icon = ICON_PART;
    else if (kwn(folded, "bew\u00f6lkt") || kwn(folded, "cloudy") || kwn(folded, "bedeckt") || kwn(folded, "overcast") ||
             kwn(folded, "tr\u00fcb") || kwn(folded, "wolkig") || kwn(folded, "grau") || kwn(folded, "gray")) icon = ICON_CLOUD;
    else if (kwn(folded, "sonnig") || kwn(folded, "sunny") || kwn(folded, "sonne") || kwn(folded, "klar") || kwn(folded, "clear")) icon = ICON_SUN;

    /* "zwischen 3 und 12 Grad" / "between 3 and 12 degrees": one pair.  The values decide which is
     * the high and which the low ("zwischen 12 und 3" is the same day as "zwischen 3 und 12"), and
     * both numbers must be in the same unit: a first number marked Celsius refuses a pair whose
     * second says Fahrenheit, an unmarked one takes the second's unit, and a number explicitly
     * marked out of its own unit's range is no temperature at all (never read as the other unit).
     * A direction or angle before either number refuses the pair as it does a single reading. */
    int hi_i = -1, lo_i = -1, temp_i = -1;
    int hi_f = 0, lo_f = 0, temp_f = 0;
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
        if (first >= 0 && second >= 0) {
            int f1 = 0, f2 = 0;
            int k1 = temp_kind(folded, pe[first], val[first], &f1);
            int k2 = temp_kind(folded, pe[second], val[second], &f2);
            char w1[48], w2[48];
            window_before(folded, ps[first], w1, sizeof w1);
            window_before(folded, ps[second], w2, sizeof w2);
            if (k2 == 1 && (k1 == 0 || (k1 == 1 && f1 == f2)) && !deg_guard(w1) && !deg_guard(w2)) {
                /* the two must be joined by "und" or "and" ("zwischen 3 und 12", "between 3 and 12") */
                int f = f2;
                int ok = k1 == 1 || (val[first] >= (f ? -76 : -60) && val[first] <= (f ? 140 : 60));
                const char *gap = folded + pe[first];
                size_t gl = (size_t)(ps[second] - pe[first]);
                char g[64]; if (gl > sizeof g - 1) gl = sizeof g - 1;
                memcpy(g, gap, gl); g[gl] = 0;
                if (ok && (kw(g, "und") || kw(g, "and"))) {
                    if (val[first] <= val[second]) { lo_i = first; hi_i = second; }
                    else { lo_i = second; hi_i = first; }
                    used[first] = used[second] = 1;
                    hi_f = lo_f = f;
                }
            }
        }
    }

    /* Every other number tied to a temperature: high, low, or the temperature itself.  Each number
     * keeps its own unit — a reply naming both Celsius and Fahrenheit shows its first temperature
     * in that temperature's unit, not the other's. */
    for (int i = 0; i < nn && (hi_i < 0 || lo_i < 0); i++) {
        if (used[i]) continue;
        int f = 0;
        if (temp_kind(folded, pe[i], val[i], &f) != 1) continue;
        char wbuf[48];
        window_before(folded, ps[i], wbuf, sizeof wbuf);
        if (deg_guard(wbuf)) continue;
        int kind = before_kind(wbuf);
        if (kind == 1 && hi_i < 0) { hi_i = i; hi_f = f; }
        else if (kind == 2 && lo_i < 0) { lo_i = i; lo_f = f; }
        else if (kind == 0 && temp_i < 0) { temp_i = i; temp_f = f; }
        used[i] = 1;
    }

    /* A percentage: only one whose subject the reply names near the number itself — a battery or
     * the humidity.  A rain chance, a score or anything else's percentage shows nothing. */
    int pct_i = -1;
    for (int i = 0; i < nn && pct_i < 0; i++) {
        if (used[i]) continue;
        const char *q = folded + pe[i];
        while (*q == ' ') q++;
        int is_pct = *q == '%' || !strncmp(q, "prozent", 7) || !strncmp(q, "percent", 7);
        if (!is_pct || val[i] < 0 || val[i] > 100) continue;
        if (pct_subject(folded, (size_t)ps[i], (size_t)pe[i], asked)) { pct_i = i; used[i] = 1; }
    }

    /* One line: the pair, else one temperature (with its arrow when it is a high or a low), else
     * the percentage.  Only symbols, digits, the comma and the degree sign, all in the font's map.
     * A high and a low in two different units are never one pair: the high shows alone. */
    char buf[64]; int n = 0;
    if (hi_i >= 0 && lo_i >= 0 && hi_f != lo_f) lo_i = -1;
    if (hi_i >= 0 && lo_i >= 0) {
        const char *u = hi_f ? DEGREE_F : DEGREE_C;
        if (icon) n += snprintf(buf + n, sizeof buf - n, "%s ", icon);
        n += snprintf(buf + n, sizeof buf - n, ARROW_UP "%s%s " ARROW_DOWN "%s%s", vals[hi_i], u, vals[lo_i], u);
    } else if (hi_i >= 0 || lo_i >= 0 || temp_i >= 0) {
        int i = hi_i >= 0 ? hi_i : lo_i >= 0 ? lo_i : temp_i;
        int f = hi_i >= 0 ? hi_f : lo_i >= 0 ? lo_f : temp_f;
        const char *arrow = hi_i >= 0 ? ARROW_UP : lo_i >= 0 ? ARROW_DOWN : "";
        if (icon) n += snprintf(buf + n, sizeof buf - n, "%s ", icon);
        n += snprintf(buf + n, sizeof buf - n, "%s%s%s", arrow, vals[i], f ? DEGREE_F : DEGREE_C);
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
    /* the active display.c where the Echo has the clock display; the retired DisplayD backend on a PC test that
     * stands it in (displayd_test / assistreply_test) */
    if (display_present()) return display_assist_show(text, -1) == 0 ? 1 : -1;   /* held while the reply plays */
    return displayd_render(text, timeout_seconds) == 0 ? 1 : -1;
}