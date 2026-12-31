/* bleadv.c: the BLE Advertising Proxy's ha-ble-adv compatibility without a controller.  Covers the AD element walk
 * behind the ignored-16-bit-ID filter (length bytes exclude themselves; zero lengths, truncated headers and
 * truncated payloads are refused before any read, valid flag/16-bit/company IDs still filter), duplicate and MAC
 * filtering, and the argument checks of setup/adv_svc/adv_svc_v0 including bounded duration/repeat and queue refusal.
 * Built with ASan/UBSan by unit-bleadv: every malformed advertisement is parsed under the sanitizers. */
#include "../../src/hassmic/bleadv.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ble.c stubs: record what bleadv.c queues. */
static int clears, adv_calls, adv_fail;
static unsigned char last_data[BLEADV_MAX_ADV]; static size_t last_len;
static unsigned last_dur, last_rep;
void ble_raw_adv_clear(void) { clears++; }
int ble_raw_adv(const void *data, size_t len, unsigned duration_ms, unsigned repeat)
{
    adv_calls++;
    if (adv_fail) return -1;
    if (len > sizeof last_data) return -1;
    memcpy(last_data, data, len); last_len = len; last_dur = duration_ms; last_rep = repeat;
    return 0;
}

static int fails;
static void ok(int cond, const char *what)
{
    if (!cond) { fails++; printf("FAIL %s\n", what); }
}

static struct ble_adv mkadv(uint64_t addr, const void *data, size_t len)
{
    struct ble_adv a = { .addr = addr, .rssi = -40, .addr_type = 0, .len = (unsigned)len };
    if (len > sizeof a.data) len = sizeof a.data;
    memcpy(a.data, data, len);
    return a;
}

static int filt(const struct ble_adv *a, char raw[64], char orig[24])
{
    raw[0] = orig[0] = 0;
    return bleadv_filter(a, raw, 64, orig, 24);
}

static void test_filter(void)
{
    char raw[64], orig[24];
    const float cid = 0x1234;
    const char *macs[] = { "aa:bb:cc:dd:ee:ff" };
    struct ble_adv a;
    static const unsigned char uuid_ign[] = { 2, 1, 6, 5, 0x16, 0x34, 0x12, 0xAA, 0xBB };
    static const unsigned char uuid_ok[]  = { 2, 1, 6, 5, 0x16, 0x78, 0x56, 0xBB, 0xCC };
    static const unsigned char company[]  = { 2, 1, 6, 4, 0xFF, 0x34, 0x12, 0x01 };
    static const unsigned char after_other[] = { 2, 1, 6, 3, 0x09, 0xAA, 0xBB, 5, 0x16, 0x34, 0x12, 0xCC, 0xDD };
    static const unsigned char svc32[] = { 2, 1, 6, 3, 0x03, 0x34, 0x12 };
    static const unsigned char boundary[] = { 4, 0x16, 0x34, 0x12, 0x00 };

    bleadv_reset();
    a = mkadv(0x112233445566, uuid_ign, sizeof uuid_ign);
    ok(!filt(&a, raw, orig), "not active: filter returns 0");

    bleadv_setup(1000.0f, &cid, 1, macs, 1);
    ok(!filt(&a, raw, orig), "flags skipped; 16-bit service-data ID 0x1234 filtered");
    a = mkadv(0x112233445566, uuid_ok, sizeof uuid_ok);
    ok(filt(&a, raw, orig), "another 16-bit ID passes");
    ok(!strcmp(raw, "02010605167856bbcc") && !strcmp(orig, "11:22:33:44:55:66"),
       "raw is lower-case hex of the whole advertisement, orig its upper-case MAC");
    a = mkadv(0x112233445566, company, sizeof company);
    ok(!filt(&a, raw, orig), "company ID (AD 0xFF) in little endian filtered");
    a = mkadv(0x112233445566, after_other, sizeof after_other);
    ok(!filt(&a, raw, orig), "first non-flag listed AD element is used after another AD type");
    a = mkadv(0x112233445566, svc32, sizeof svc32);
    ok(!filt(&a, raw, orig), "32-bit service UUID (AD 0x03) ID filtered");
    a = mkadv(0x112233445566, boundary, sizeof boundary);
    ok(!filt(&a, raw, orig), "AD length equal to the remaining type+payload bytes is valid and filtered");

    bleadv_setup(1000.0f, NULL, 0, macs, 1);
    a = mkadv(0xAABBCCDDEEFF, uuid_ok, sizeof uuid_ok);
    ok(!filt(&a, raw, orig), "ignored MAC is case-insensitive");
    a = mkadv(0x112233445566, uuid_ok, sizeof uuid_ok);
    ok(filt(&a, raw, orig), "same advertisement from another MAC passes");

    /* prefix duplicate with sliding expiry */
    static const unsigned char base[] = { 2, 1, 6, 3, 0xFF, 0x01, 0x02 };
    unsigned char longer[sizeof base + 4];
    memcpy(longer, base, sizeof base); longer[sizeof base] = 3; longer[sizeof base + 1] = 0x09;
    longer[sizeof base + 2] = 'x'; longer[sizeof base + 3] = 'y';
    bleadv_setup(1000.0f, NULL, 0, NULL, 0);
    a = mkadv(0x010203040506, base, sizeof base);
    ok(filt(&a, raw, orig), "first advertisement passes duplicate filter");
    ok(!filt(&a, raw, orig), "same advertisement again is a duplicate");
    a = mkadv(0x010203040506, longer, sizeof longer);
    ok(!filt(&a, raw, orig), "a packet whose prefix was just received is a duplicate");
    bleadv_setup(1000.0f, NULL, 0, NULL, 0);
    ok(filt(&a, raw, orig), "after a new setup the same longer packet passes");

    /* malformed AD frames: the off-by-one old walk read d[5] of a 5-byte frame here */
    static const unsigned char offbyone[] = { 1, 0x02, 3, 0x16, 0xAA };
    static const unsigned char trunc_payload[] = { 5, 0x16, 0x34, 0x12, 0x00 };
    static const unsigned char zero_len[] = { 0, 0x03, 0x34, 0x12, 0xAA };
    static const unsigned char zero_len_16[] = { 0, 0x16, 0x34, 0x12, 0xAA };
    static const unsigned char short_header[] = { 3, 0x09, 0xAA, 0xBB, 1 };
    bleadv_setup(1000.0f, &cid, 1, NULL, 0);
    a = mkadv(0x010203040507, offbyone, sizeof offbyone);
    ok(filt(&a, raw, orig), "truncated AD payload at the end is refused and falls back to the whole advertisement");
    bleadv_setup(1000.0f, &cid, 1, NULL, 0);
    a = mkadv(0x010203040507, trunc_payload, sizeof trunc_payload);
    ok(filt(&a, raw, orig), "a truncated payload's inner bytes are not read as an ID");
    bleadv_setup(1000.0f, NULL, 0, NULL, 0);
    {
        const float zero = 0.0f;
        bleadv_setup(1000.0f, &zero, 1, NULL, 0);
    }
    a = mkadv(0x010203040507, zero_len, sizeof zero_len);
    ok(filt(&a, raw, orig), "zero AD length does not match ignored ID 0 and stops the walk");
    bleadv_setup(1000.0f, NULL, 0, NULL, 0);
    {
        const float zero = 0.0f;
        bleadv_setup(1000.0f, &zero, 1, NULL, 0);
    }
    a = mkadv(0x010203040507, zero_len_16, sizeof zero_len_16);
    ok(filt(&a, raw, orig), "zero AD length with a listed type is not an AD element");
    bleadv_setup(1000.0f, NULL, 0, NULL, 0);
    a = mkadv(0x010203040507, short_header, sizeof short_header);
    ok(filt(&a, raw, orig), "AD header cut off by the end of the advertisement is refused");

    /* bounds and capacity checks before duplicate state */
    bleadv_setup(1000.0f, NULL, 0, NULL, 0);
    ok(!bleadv_filter(NULL, raw, sizeof raw, orig, sizeof orig), "NULL advertisement refused");
    a = mkadv(0x010203040508, uuid_ok, 4);
    ok(!bleadv_filter(&a, raw, sizeof raw, orig, sizeof orig), "shorter than 5 bytes ignored");
    a = mkadv(0x010203040508, uuid_ok, sizeof uuid_ok);
    ok(!bleadv_filter(&a, raw, 16, orig, sizeof orig), "too small raw buffer refused");
    ok(!bleadv_filter(&a, raw, sizeof raw, orig, 17), "too small orig buffer refused");
    ok(filt(&a, raw, orig), "the same packet still passes after buffer refusals");

    /* every possible first length byte and every byte mutated in a real frame: no out-of-bounds read under ASan */
    unsigned char fuzz[31];
    for (size_t len = 5; len <= sizeof fuzz; len++) {
        for (int b = 0; b < 256; b++) {
            memset(fuzz, 0x16, sizeof fuzz);
            fuzz[0] = (unsigned char)b; fuzz[1] = 0x16; fuzz[2] = 0x34; fuzz[3] = 0x12;
            a = mkadv(0x010203040509, fuzz, len);
            (void)filt(&a, raw, orig);
        }
    }
    static const unsigned char sample[] = { 2, 1, 2, 0x1b, 0x16, 0xf0, 0x08, 0x10, 0x00, 0xe9, 0xe8, 0xa4, 0x10, 0xe2, 0x20, 0x00,
                                            0xfa, 0x03, 0x83, 0xd2, 0xc6, 0x46, 0xef, 0x06, 0x37, 0x00, 0xf0, 0x37, 0x1e, 0x0e, 0xb7 };
    for (size_t i = 0; i < sizeof sample; i++) for (int v = 0; v < 256; v += 17) {
        memcpy(fuzz, sample, sizeof sample); fuzz[i] = (unsigned char)v;
        a = mkadv(0x01020304050A, fuzz, sizeof sample);
        (void)filt(&a, raw, orig);
    }
}

static void test_services(void)
{
    static const char *const sup_hex = "02010609aa";
    const char *ign[] = { sup_hex, "zz" };
    static const unsigned char sup[] = { 2, 1, 6, 9, 0xAA };
    static const unsigned char raw_pkt[] = { 2, 1, 6, 0x03, 0xAA, 0xBB };
    struct ble_adv a = mkadv(0x01020304050B, sup, sizeof sup);
    char raw[64], orig[24];
    char big[70]; memset(big, 'a', 66); big[66] = 0;

    bleadv_reset();
    ok(clears > 0, "bleadv_reset clears queued/playing raw advertisements");

    adv_calls = adv_fail = 0;
    ok(bleadv_advertise("02010609aa", 40.0f, 2.0f, ign, 2, 1000.0f) == 0,
       "valid adv_svc_v1 with one valid and one invalid ignored advertisement accepted");
    ok(adv_calls == 1 && last_len == 5 && !memcmp(last_data, sup, 5) && last_dur == 40 && last_rep == 2,
       "queued bytes, duration and repeats are passed through unchanged");
    ok(!filt(&a, raw, orig), "the ignored advertisement from adv_svc_v1 is suppressed");

    bleadv_setup(1000.0f, NULL, 0, NULL, 0);
    ok(filt(&a, raw, orig), "another setup clears ignored advertisements from earlier calls");

    adv_calls = 0;
    ok(bleadv_advertise_v0("020106", 120.0f) == 0 && adv_calls == 1 && last_dur == 40 && last_rep == 3 &&
       last_len == 3 && !memcmp(last_data, "\x02\x01\x06", 3),
       "adv_svc v0 queues three repeats of duration / 3");
    a = mkadv(0x01020304050B, raw_pkt, sizeof raw_pkt);
    ok(!filt(&a, raw, orig), "adv_svc v0 suppresses its own packet for the setup duplicate window");

    adv_fail = 1;
    ok(bleadv_advertise("020106", 40.0f, 1.0f, NULL, 0, 0.0f) == -1, "a full raw queue refuses the service call");
    adv_fail = 0;

    ok(bleadv_advertise(NULL, 40.0f, 1.0f, NULL, 0, 0.0f) == -1, "NULL raw refused");
    ok(bleadv_advertise("", 40.0f, 1.0f, NULL, 0, 0.0f) == -1, "empty raw refused");
    ok(bleadv_advertise("020", 40.0f, 1.0f, NULL, 0, 0.0f) == -1, "odd hex refused");
    ok(bleadv_advertise("zz", 40.0f, 1.0f, NULL, 0, 0.0f) == -1, "non-hex refused");
    ok(bleadv_advertise(big, 40.0f, 1.0f, NULL, 0, 0.0f) == -1, "over 31 bytes refused");
    ok(bleadv_advertise("020106", 0.0f, 1.0f, NULL, 0, 0.0f) == -1, "duration below 1 ms refused");
    ok(bleadv_advertise("020106", NAN, 1.0f, NULL, 0, 0.0f) == -1, "NaN duration refused");
    ok(bleadv_advertise("020106", INFINITY, 1.0f, NULL, 0, 0.0f) == -1, "infinite duration refused");
    ok(bleadv_advertise("020106", 60001.0f, 1.0f, NULL, 0, 0.0f) == -1, "duration over 60000 ms refused");
    ok(bleadv_advertise("020106", 40.0f, 0.0f, NULL, 0, 0.0f) == -1, "repeat below 1 refused");
    ok(bleadv_advertise("020106", 40.0f, 256.0f, NULL, 0, 0.0f) == -1, "repeat over 255 refused");
    ok(bleadv_advertise("020106", 40.0f, NAN, NULL, 0, 0.0f) == -1, "NaN repeat refused");
    ok(bleadv_advertise_v0("020106", 2.9f) == -1, "adv_svc v0 duration below 3 ms refused");
    ok(bleadv_advertise_v0("020106", 180001.0f * 3.0f) == -1, "adv_svc v0 effective duration over 60 s refused");
    ok(bleadv_advertise_v0("020106", NAN) == -1, "adv_svc v0 NaN duration refused");

    adv_calls = 0;
    ok(bleadv_advertise("020106", 60000.0f, 255.0f, NULL, 0, 0.0f) == 0 && adv_calls == 1 && last_dur == 60000 && last_rep == 255,
       "the maximum duration and repeat are still accepted");
}

int main(void)
{
    test_filter();
    test_services();
    if (fails) { printf("%d failures\n", fails); return 1; }
    printf("ok\n");
    return 0;
}
