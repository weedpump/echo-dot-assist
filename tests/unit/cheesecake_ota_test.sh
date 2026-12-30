#!/bin/bash
# Cheesecake (Echo Dot 5 with clock) on Fire OS 8349 (INSTALL=cheesecake-ubi): an installation already running this
# fork's data-backed updates stays updateable and rollback-safe after the port adopted upstream's display.c (direct LED
# drivers) and merged the upstream 8888 profile.  The boot chain (boot.sh, prepare.sh, ota/factory and ota/current under
# /data/local/hassmic, ROLLBACK=/data/local/hassmic/rollback) is this fork's and did not change with the merge; this
# test holds the tree's files to that and runs the promotion and rollback functions against the old layout.
cd "$(dirname "$0")/../.." || exit 1
fail=0
ok() { if [ "$1" = 0 ]; then echo "ok   $2"; else echo "FAIL $2"; fail=1; fi; }

conf=$( . devices/cheesecake/device.conf && printf '%s\n' "INSTALL=$INSTALL|PRODUCT=$PRODUCT|LAYER=$LAYER|ROLLBACK=$ROLLBACK|FIRMWARE_FILE=$FIRMWARE_FILE|FIRMWARE_ID=$FIRMWARE_ID|DISPLAY_LEDS=$DISPLAY_LEDS|DISPLAY_SERVICE=$DISPLAY_SERVICE|GROUPS=$DAEMON_GROUPS" )
case "$conf" in *"INSTALL=cheesecake-ubi|"*) ok 0 "device.conf: INSTALL=cheesecake-ubi (the 8349 data-backed OTA model)";; *) ok 1 "device.conf: INSTALL=cheesecake-ubi";; esac
case "$conf" in *"|PRODUCT=cheesecake|LAYER=1|"*) ok 0 "device.conf: PRODUCT=cheesecake, LAYER=1 (the layer bakes the bundle)";; *) ok 1 "device.conf: PRODUCT/LAYER";; esac
case "$conf" in *"|ROLLBACK=/data/local/hassmic/rollback|"*) ok 0 "device.conf: ROLLBACK under /data/local/hassmic (what installed copies already use)";; *) ok 1 "device.conf: ROLLBACK path";; esac
case "$conf" in *"_user_8349_"*) ok 0 "device.conf: FIRMWARE_FILE names Fire OS 8349 (no upgrade assumed)";; *) ok 1 "device.conf: FIRMWARE_FILE 8349";; esac
grep -q '^FIRMWARE_SHA256=[0-9a-f]\{64\}$' devices/cheesecake/device.conf && ok 0 "device.conf: FIRMWARE_SHA256 pinned" || ok 1 "device.conf: FIRMWARE_SHA256"
case "$conf" in *"|DISPLAY_LEDS=lp5036 is31fl3246:device/global_current aw21036:device/whitebalance|DISPLAY_SERVICE=displayd|"*) ok 0 "device.conf: DISPLAY_LEDS/DISPLAY_SERVICE (display.c's direct LED driver files)";; *) ok 1 "device.conf: DISPLAY_LEDS/DISPLAY_SERVICE";; esac
case "${conf#*|GROUPS=}" in *drmrpc*keystore*) ok 0 "device.conf: DAEMON_GROUPS keeps aipc (mixer) and drmrpc,keystore (DHA)";; *) ok 1 "device.conf: DAEMON_GROUPS";; esac
case "${conf#*|GROUPS=}" in aipc,*|aipc) ok 0 "device.conf: aipc first in DAEMON_GROUPS (mixer records only for it)";; *) ok 1 "device.conf: aipc first";; esac

# the flashed boot chain (SquashFS) is the one the old installation has: boot.sh selects factory/current under ota,
# prepare.sh accepts the old rollback path and mounts the ring resources, and both belong to the bundle unchanged
grep -q 'INSTALL" = cheesecake-ubi' scripts/system/boot.sh && ok 0 "boot.sh: cheesecake-ubi factory/current selection kept" || ok 1 "boot.sh: cheesecake-ubi selection"
grep -q 'HASSMIC_LED_ROOT=/data/local/hassmic/leds/etc' scripts/system/boot.sh && ok 0 "boot.sh: persistent ring resources (/data/local/hassmic/leds/etc) kept" || ok 1 "boot.sh: ring resources"
grep -q 'INSTALL" = cheesecake-ubi \] && \[ "\$ROLLBACK" = "\$B/rollback" \]' devices/cheesecake/prepare.sh && ok 0 "prepare.sh: accepts INSTALL=cheesecake-ubi with the rollback path under /data/local/hassmic" || ok 1 "prepare.sh: rollback mode check"
grep -q 'cheesecake-initialized\|cannoli-initialized' devices/cheesecake/prepare.sh && ok 0 "prepare.sh: first-boot hassmic.conf marker kept" || ok 1 "prepare.sh: first-boot marker"
grep -q 'sysinstall.sh factory\|sysinstall.sh install' scripts/system/boot.sh devices/cheesecake/prepare.sh && ok 1 "cheesecake-ubi never writes the read-only SquashFS through install-system.sh" || ok 0 "cheesecake-ubi never writes the read-only SquashFS through install-system.sh"

# upstream's clock display is wired into main.sh beside this fork's cheesecake-ubi code
grep -q 'display_frame$' scripts/system/main.sh && grep -q 'displayd_watch &' scripts/system/main.sh && grep -q '^display_frame() {' scripts/system/main.sh &&
    ok 0 "main.sh: display_frame and displayd_watch (display.c) in the satellite start" || ok 1 "main.sh: display_frame/displayd_watch"
grep -q 'DISPLAY_LEDS:+,$LED_GID' scripts/system/main.sh && ok 0 "main.sh: runas grants group LED_GID to hassmic for the clock's LED files" || ok 1 "main.sh: DISPLAY_LEDS group"
grep -q 'INSTALL" = cheesecake-ubi \] && out=$(promote_data_factory' scripts/system/main.sh && grep -q '^promote_data_factory() {' scripts/system/main.sh &&
    ok 0 "main.sh: factory() promotes through promote_data_factory for cheesecake-ubi" || ok 1 "main.sh: factory() promotion"
grep -q 'INSTALL" = cheesecake-ubi \] && LEDDIGEST=' scripts/system/main.sh && ok 0 "main.sh: ring resources digest stays in /data/local/hassmic/leds/etc for cheesecake-ubi" || ok 1 "main.sh: ring digest"
grep -q 'DISPLAY_SERVICE' scripts/device/alexa-on.sh && ok 0 "alexa-on.sh: starts stock displayd again" || ok 1 "alexa-on.sh: DISPLAY_SERVICE"

# scripts/bundle.sh packs the display map and script with the bundle (the old install's files, unchanged)
grep -q 'display-map.sh' scripts/bundle.sh && grep -q 'LEDSegmentConfig.json' scripts/bundle.sh && ok 0 "bundle.sh: display-map.sh and LEDSegmentConfig.json still packed" || ok 1 "bundle.sh: display files"

# the promotion and rollback functions, against the layout an existing installation has
T=$(mktemp -d); trap 'rm -rf $T' EXIT
R=$T/data; OTA=$R/ota; ROLLBACK=$R/rollback; SYS=$T/system; mkdir -p $OTA/v1 $OTA/v2 $ROLLBACK $SYS
printf '1.0\n' > $OTA/v1/VERSION; printf '2.0\n' > $OTA/v2/VERSION; printf '0.9\n' > $SYS/VERSION
: > $OTA/v1/main.sh; : > $OTA/v2/main.sh
ln -s $OTA/v1 $OTA/factory; printf '1.0\n' > $ROLLBACK/reached
sed -n '/^data_link() {/,/^}/p;/^promote_data_factory() {/,/^}/p' scripts/system/main.sh > $T/promote.sh
( OTA=$OTA ROLLBACK=$ROLLBACK . $T/promote.sh; promote_data_factory "$OTA/v2" > $T/out 2>&1 ); r=$?
[ $r = 0 ] && [ "$(readlink $OTA/factory)" = "$OTA/v2" ] && [ "$(readlink $OTA/previous)" = "$OTA/v1" ] && grep -q 'v2 promoted' $T/out &&
    ok 0 "promotion of a new 8349 update: factory points at it, the reached old factory kept as previous" ||
    ok 1 "promotion of a new 8349 update (out: $(cat $T/out 2>/dev/null))"
# an old factory that was never reached is not kept as previous
rm -f $OTA/previous $OTA/factory; ln -s $OTA/v1 $OTA/factory; : > $ROLLBACK/reached
( OTA=$OTA ROLLBACK=$ROLLBACK . $T/promote.sh; promote_data_factory "$OTA/v2" > /dev/null 2>&1 )
[ -z "$(readlink $OTA/previous)" ] && [ "$(readlink $OTA/factory)" = "$OTA/v2" ] && ok 0 "an old factory never reached from the network is not kept as previous" || ok 1 "unreached old factory"

# prepare.sh's rollback(): two boots without the network drop an unpromoted update; a promoted copy steps back to
# previous, else to the flashed image copy — the same state an existing installation has
sed -n '/^rollback() {/,/^}/p' devices/cheesecake/prepare.sh > $T/rb.sh
rb_run() {  # $1 boot count, links prepared by caller
    ( B=$R STATE=$R/state WIFI=$R/wifi LOG=$R/boot.log LEDS=$R/leds ROLLBACK=$ROLLBACK
      say() { :; }; fail() { return 1; }
      link_data() { ln -sfn "$2" "$1"; }
      target_data() {
          [ -L "$1" ] || return 1
          p=$(readlink "$1" 2>/dev/null) || return 1
          case "$p" in "$B/ota"/v*) ;; *) return 1;; esac
          name=${p#"$B/ota"/v}
          case "$name" in ''|*[!0-9-]*) return 1;; esac
          [ -d "$p" ] && [ ! -L "$p" ] && [ -f "$p/main.sh" ] && [ -f "$p/VERSION" ] || return 1
          echo "$p"
      }
      refuse() { [ -n "$1" ] || return 0; grep -qxF "$1" "$B/ota/refused" 2>/dev/null || echo "$1" >> "$B/ota/refused"; }
      . $T/rb.sh
      echo "$1" > $ROLLBACK/boots; rollback >/dev/null 2>&1 )
}
mkdir -p $R/leds; printf '2.0\n' > $OTA/v2/VERSION; printf '1.0\n' > $OTA/v1/VERSION; printf '0.9\n' > $SYS/VERSION
rm -f $OTA/factory $OTA/previous $OTA/current $OTA/refused $OTA/boots; ln -s $OTA/v1 $OTA/factory; ln -s $OTA/v2 $OTA/current
rb_run 1; [ "$(cat $ROLLBACK/boots)" = 2 ] && [ -L $OTA/current ] && ok 0 "rollback: one boot without the network keeps the update" || ok 1 "rollback: first boot"
rb_run 2; [ ! -e $OTA/current ] && [ "$(readlink $OTA/factory)" = "$OTA/v1" ] && grep -qxF 2.0 $OTA/refused &&
    ok 0 "rollback: a second boot drops the unpromoted update, refuses its version, factory keeps running" || ok 1 "rollback: unpromoted update dropped"
rm -f $OTA/refused $OTA/boots $OTA/factory $OTA/current $OTA/previous; ln -s $OTA/v2 $OTA/current; printf '2.0\n' > $ROLLBACK/reached
ln -s $OTA/v2 $OTA/factory; ln -s $OTA/v1 $OTA/previous
rb_run 2; [ "$(readlink $OTA/factory)" = "$OTA/v1" ] && [ ! -e $OTA/previous ] && grep -qxF 2.0 $OTA/refused &&
    ok 0 "rollback: a promoted update that cuts the Echo off steps back to previous" || ok 1 "rollback: promoted update to previous"
rm -f $OTA/refused $OTA/boots $OTA/factory $OTA/current $OTA/previous; printf '2.0\n' > $ROLLBACK/reached; ln -s $OTA/v2 $OTA/factory; ln -s $OTA/v2 $OTA/current
rb_run 2; [ ! -e $OTA/factory ] && [ ! -e $OTA/current ] && [ ! -e $OTA/previous ] && grep -qxF 2.0 $OTA/refused &&
    ok 0 "rollback: with no previous the promoted copy is removed and the immutable image copy runs" || ok 1 "rollback: back to image copy"

# the clock display stops stock displayd only after granting the files; the old display map mount stays harmless
grep -q 'display-map.sh' scripts/system/boot.sh && grep -q 'display-map.sh' devices/cheesecake/prepare.sh && ok 0 "display-map mount (fork's LEDSegmentConfig font) still called from boot.sh/prepare.sh" || ok 1 "display-map call"

[ $fail = 0 ] && echo "cheesecake_ota_test: all ok"
exit $fail
