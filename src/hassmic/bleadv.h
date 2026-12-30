/* BLE Advertising Proxy, compatible with Home Assistant's ha-ble-adv integration and ESPHome's ble_adv_proxy component.
 * Translates the ESPHome custom services (setup_svc_v0, adv_svc, adv_svc_v1) into raw advertisements queued through
 * ble.c, and filters received advertisements into the event esphome.ble_adv.raw_adv (raw, orig).  Lamp protocol
 * logic stays in ha-ble-adv; nothing here knows any device.  All functions: core_lock held. */
#ifndef BLEADV_H
#define BLEADV_H
#include <stddef.h>
#include <stdint.h>
#include "ble.h"

#define BLEADV_MAX_CIDS 128
#define BLEADV_MAX_MACS 64
#define BLEADV_MAX_DUPES 64
#define BLEADV_MAX_STR 64
#define BLEADV_MAX_ADV 31

/* Feature off (or before setup): drop filters, duplicate state and queued/playing raw advertisements. */
void bleadv_reset(void);

/* setup_svc_v0: duplicate suppression window (ms), ignored 16-bit IDs and MAC addresses ("AA:BB:CC:DD:EE:FF"). */
void bleadv_setup(float ign_duration_ms, const float *cids, int ncids, const char *const *macs, int nmacs);

/* adv_svc_v1 / adv_svc: raw hex (1..31 bytes), per-packet duration (ms), repeat count, advertisements to suppress for
 * ign_duration_ms (the sent one itself, so the Echo does not report its own transmission), and that window.  0 ok,
 * -1 refused (bad hex/length/duration/repeat or queue full). */
int  bleadv_advertise(const char *raw_hex, float duration_ms, float repeat, const char *const *ignored_advs,
                      int nignored, float ign_duration_ms);
/* adv_svc (v0): three repeats of duration/3 ms, the packet itself suppressed as above for the setup window. */
int  bleadv_advertise_v0(const char *raw_hex, float duration_ms);

/* A received advertisement (controller thread, core_lock held): returns 1 and fills raw (lower-case hex) and orig
 * (upper-case "AA:BB:CC:DD:EE:FF") when it is to be fired as esphome.ble_adv.raw_adv; 0 when not set up, too short,
 * ignored by MAC/ID or filtered as a duplicate. */
int  bleadv_filter(const struct ble_adv *a, char *raw, size_t rawcap, char *orig, size_t origcap);
#endif
