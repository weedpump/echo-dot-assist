/* BLE advertising proxy: the filtering and validation of ESPHome's ble_adv_proxy interface, compatible with
 * integrations such as ha-ble-adv, and the translation of its services to ble.c's raw advertiser.  The reference
 * component is NicoIIT/esphome-ble_adv_proxy:
 *   setup_svc_v0(ignored_duration, ignored_cids, ignored_macs)
 *   adv_svc(raw, duration)                    -> adv_svc_v1(raw, duration / 3, 3, [raw], ignored_duration)
 *   adv_svc_v1(raw, duration, repeat, ignored_advs, ignored_duration)
 * Each service call queues `repeat` advertisements of `duration` ms; the queue is ble.c's.  Received advertisements
 * keep the reference's duplicate rule (a stored packet whose bytes are a prefix of a new one, with an expiry that
 * slides on every repeat) and its MAC and 16-bit ID filters.  A received packet shorter than 5 bytes is ignored, as
 * the reference's scan handler does.  IDs are the first two bytes after the AD type of the first non-flag element
 * (0x03/0x05/0x07/0x16/0xFF), little endian: ha-ble-adv's ign_cids (its own coordinator does the same), matching
 * the service UUID in "02 01 06 16 <uuid lo> <uuid hi> ...". */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "bleadv.h"

#define BLEADV_MIN_ADV 5                /* esphome-ble_adv_proxy MIN_VIABLE_PACKET_LEN */

struct ba_dupe { uint8_t buf[BLEADV_MAX_ADV]; uint8_t len; long long expires; };
static struct {
    int active;                         /* setup called, or an advertisement sent: events flow */
    long long dupe_ms;                  /* default 20000, as the reference's dupe_ignore_duration_ */
    uint16_t cids[BLEADV_MAX_CIDS]; int ncids;
    char macs[BLEADV_MAX_MACS][24]; int nmacs;
    struct ba_dupe dupes[BLEADV_MAX_DUPES]; int ndupes;
} ba = { .dupe_ms = 20000 };

static long long mono_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000; }

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* strict hex: even length, 2..62 characters (1..31 bytes), nothing else.  0 ok, -1 refused */
static int parse_hex(const char *s, uint8_t out[BLEADV_MAX_ADV], size_t *len)
{
    if (!s) return -1;
    size_t n = strlen(s);
    if (n < 2 || (n & 1) || n > 2 * BLEADV_MAX_ADV) return -1;
    for (size_t i = 0; i < n; i += 2) {
        int hi = hexval(s[i]), lo = hexval(s[i + 1]);
        if (hi < 0 || lo < 0) return -1;
        out[i / 2] = (uint8_t)(hi << 4 | lo);
    }
    *len = n / 2;
    return 0;
}

static void mac_text(uint64_t a, char out[18])
{
    snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
             (unsigned)(a >> 40 & 0xff), (unsigned)(a >> 32 & 0xff), (unsigned)(a >> 24 & 0xff),
             (unsigned)(a >> 16 & 0xff), (unsigned)(a >> 8 & 0xff), (unsigned)(a & 0xff));
}

/* ha-ble-adv BleAdvAdvertisement.FromRaw's raw part: first non-flag AD element of 0x03/0x05/0x07/0x16/0xFF, else the
 * whole advertisement; its first two bytes little endian.  An AD length byte counts the type and payload that follow
 * it, not itself: reject zero lengths and any length or header that would run past the advertisement before reading
 * type or payload bytes.  A malformed advertisement falls back to the whole advertisement, as the reference does for
 * one with no matching element. */
static unsigned cid_of(const uint8_t *d, size_t n)
{
    size_t i = 0; const uint8_t *raw = d; size_t rl = n;
    while (i < n) {
        size_t pl = d[i];
        if (pl == 0 || i + 1 >= n || pl > n - i - 1) break;
        uint8_t type = d[i + 1];
        if (type == 0x01 && pl == 2) { /* AD flags: skipped like the reference */ }
        else if (type == 0x03 || type == 0x05 || type == 0x07 || type == 0x16 || type == 0xFF) {
            raw = d + i + 2;
            rl = pl - 1;
            break;
        }
        i += pl + 1;
    }
    unsigned c = 0;
    if (rl > 0) c = raw[0];
    if (rl > 1) c |= (unsigned)raw[1] << 8;
    return c;
}

/* Drop expired entries, then either extend the matching entry's expiry (0: duplicate) or store the packet (1: new).
 * Prefix match and sliding expiry are the reference component's check_add_dupe_packet. */
static int dupe_new(const uint8_t *buf, size_t len, long long expires)
{
    long long now = mono_ms(); int w = 0;
    for (int i = 0; i < ba.ndupes; i++)
        if (!(ba.dupes[i].expires > 0 && ba.dupes[i].expires < now)) ba.dupes[w++] = ba.dupes[i];
    ba.ndupes = w;
    for (int i = 0; i < ba.ndupes; i++) {
        if (ba.dupes[i].len <= len && !memcmp(ba.dupes[i].buf, buf, ba.dupes[i].len)) {
            if (ba.dupes[i].expires > 0) ba.dupes[i].expires = expires;
            return 0;
        }
    }
    if (ba.ndupes == BLEADV_MAX_DUPES) {
        memmove(&ba.dupes[0], &ba.dupes[1], (BLEADV_MAX_DUPES - 1) * sizeof ba.dupes[0]);
        ba.ndupes--;
    }
    struct ba_dupe *d = &ba.dupes[ba.ndupes++];
    memcpy(d->buf, buf, len); d->len = (uint8_t)len; d->expires = expires;
    return 1;
}

void bleadv_reset(void)
{
    memset(&ba, 0, sizeof ba);
    ba.dupe_ms = 20000;
    ble_raw_adv_clear();
}

void bleadv_setup(float ign_duration_ms, const float *cids, int ncids, const char *const *macs, int nmacs)
{
    if (!isfinite(ign_duration_ms) || ign_duration_ms < 0) ign_duration_ms = 0;
    if (ign_duration_ms > 600000) ign_duration_ms = 600000;
    ba.dupe_ms = (long long)ign_duration_ms;
    ba.ndupes = 0;
    ba.ncids = 0;
    for (int i = 0; i < ncids && ba.ncids < BLEADV_MAX_CIDS; i++) {
        float v = cids[i];
        if (!isfinite(v) || v < 0 || v > 65535) continue;
        ba.cids[ba.ncids++] = (uint16_t)v;
    }
    if (ncids > BLEADV_MAX_CIDS) fprintf(stderr, "bluetooth: BLE adv setup: %d ignored IDs, first %d kept\n", ncids, BLEADV_MAX_CIDS);
    ba.nmacs = 0;
    for (int i = 0; i < nmacs && ba.nmacs < BLEADV_MAX_MACS; i++) {
        if (!macs[i] || !macs[i][0]) continue;
        size_t l = strlen(macs[i]);
        if (l >= sizeof ba.macs[0]) { fprintf(stderr, "bluetooth: BLE adv setup: ignored MAC too long, left out\n"); continue; }
        memcpy(ba.macs[ba.nmacs], macs[i], l + 1); ba.nmacs++;
    }
    if (nmacs > BLEADV_MAX_MACS) fprintf(stderr, "bluetooth: BLE adv setup: %d ignored MACs, first %d kept\n", nmacs, BLEADV_MAX_MACS);
    ba.active = 1;
}

static int advertise(const char *raw_hex, float duration_ms, float repeat, const char *const *ignored_advs,
                     int nignored, float ign_duration_ms)
{
    uint8_t data[BLEADV_MAX_ADV]; size_t len;
    if (parse_hex(raw_hex, data, &len)) { fprintf(stderr, "bluetooth: BLE adv refused: invalid raw advertisement\n"); return -1; }
    if (!isfinite(duration_ms) || duration_ms < 1 || duration_ms > 60000) { fprintf(stderr, "bluetooth: BLE adv refused: duration %.3g ms out of range\n", duration_ms); return -1; }
    if (!isfinite(repeat) || repeat < 1 || repeat > 255) { fprintf(stderr, "bluetooth: BLE adv refused: repeat %.3g out of range\n", repeat); return -1; }
    unsigned dur = (unsigned)duration_ms, rep = (unsigned)repeat;
    if (dur < 1 || rep < 1) { fprintf(stderr, "bluetooth: BLE adv refused: duration or repeat 0\n"); return -1; }
    ba.active = 1;                      /* best effort, as the reference's setup_done_ */
    if (ble_raw_adv(data, len, dur, rep)) { fprintf(stderr, "bluetooth: BLE adv refused: invalid length or queue full\n"); return -1; }
    if (!isfinite(ign_duration_ms) || ign_duration_ms < 0) ign_duration_ms = 0;
    if (ign_duration_ms > 600000) ign_duration_ms = 600000;
    long long expires = mono_ms() + (long long)ign_duration_ms;
    for (int i = 0; i < nignored; i++) {
        uint8_t b[BLEADV_MAX_ADV]; size_t bl;
        if (!parse_hex(ignored_advs[i], b, &bl)) dupe_new(b, bl, expires);
        else fprintf(stderr, "bluetooth: BLE adv: ignored advertisement invalid, skipped\n");
    }
    return 0;
}

int bleadv_advertise(const char *raw_hex, float duration_ms, float repeat, const char *const *ignored_advs,
                     int nignored, float ign_duration_ms)
{
    return advertise(raw_hex, duration_ms, repeat, ignored_advs, nignored, ign_duration_ms);
}

int bleadv_advertise_v0(const char *raw_hex, float duration_ms)
{
    const char *ig[1] = { raw_hex };
    if (!isfinite(duration_ms) || duration_ms < 3) { fprintf(stderr, "bluetooth: BLE adv refused: duration %.3g ms out of range\n", duration_ms); return -1; }
    return advertise(raw_hex, duration_ms / 3.0f, 3, ig, 1, (float)ba.dupe_ms);
}

int bleadv_filter(const struct ble_adv *a, char *raw, size_t rawcap, char *orig, size_t origcap)
{
    if (!ba.active || !a || a->len < BLEADV_MIN_ADV || a->len > BLEADV_MAX_ADV) return 0;
    char mac[18]; mac_text(a->addr, mac);
    if (rawcap < (size_t)a->len * 2 + 1 || origcap < sizeof mac) return 0;
    for (int i = 0; i < ba.nmacs; i++) if (!strcasecmp(ba.macs[i], mac)) return 0;
    unsigned cid = cid_of(a->data, a->len);
    for (int i = 0; i < ba.ncids; i++) if (ba.cids[i] == cid) return 0;
    if (!dupe_new(a->data, a->len, mono_ms() + ba.dupe_ms)) return 0;
    static const char hx[] = "0123456789abcdef";
    for (unsigned i = 0; i < a->len; i++) { raw[2 * i] = hx[a->data[i] >> 4]; raw[2 * i + 1] = hx[a->data[i] & 15]; }
    raw[2 * a->len] = 0;
    memcpy(orig, mac, sizeof mac);
    return 1;
}
