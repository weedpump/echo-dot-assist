#!/usr/bin/env python3
"""The Cheesecake fog glyph and the way an update carries the glyph map.

U+1F32B (fog) is the only weather glyph assistreply.c draws that the stock map lacks, so it lives in
devices/cheesecake/LEDSegmentConfig.json: five rows, column-major, index = column * 5 + row, the same layout as
every other glyph there.  The same file checks that the renderer emits exactly the map's codepoint, and that an
update installs it: scripts/bundle.sh packs the map, scripts/system/boot.sh calls display-map.sh at every satellite
start, and display-map.sh bind-mounts it over /system/etc/LEDSegmentConfig.json before display.c reads it.
"""
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MAP = os.path.join(ROOT, "devices", "cheesecake", "LEDSegmentConfig.json")
FOG = "\U0001F32B"
fails = 0


def check(ok, what):
    global fails
    if not ok:
        fails += 1
        print("FAIL %s" % what)


def read(rel):
    with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
        return f.read()


def main():
    with open(MAP, encoding="utf-8") as f:
        profiles = json.load(f)
    check(isinstance(profiles, list) and len(profiles) == 1, "one profile")
    profile = profiles[0]
    segments = profile.get("NumberOfSegments")
    check(segments == 105, "105 segments, got %r" % (segments,))
    chars = profile.get("Characters")
    check(isinstance(chars, dict) and len(chars) > 300, "the Characters map")

    # every glyph is a list of LED indices inside the panel; a phrase key (the map's smileys) spans one
    # five-column cell per character
    for key, leds in chars.items():
        check(isinstance(leds, list), "%r: a list" % (key,))
        limit = 105 * max(1, len(key))
        check(all(isinstance(i, int) and 0 <= i < limit for i in leds), "%r: indices within 0..%d" % (key, limit - 1))

    leds = chars.get(FOG)
    check(leds is not None, "the fog glyph U+1F32B is in the map")
    if leds is None:
        return
    check(leds == sorted(set(leds)), "fog: indices sorted and unique")
    check(len(leds) >= 12, "fog: enough pixels, got %d" % len(leds))

    # five rows, column-major: the lit rows are the three dotted lines, the two rows between them stay dark
    rows = {}
    for i in leds:
        rows.setdefault(i % 5, set()).add(i // 5)
    check(set(rows) == {0, 2, 4}, "fog: three lines on rows 0/2/4, got %r" % (sorted(rows),))
    for row, cols in rows.items():
        check(len(cols) >= 4, "fog row %d: a dotted line, got %d pixels" % (row, len(cols)))
        # dotted, not solid: every lit column has a neighbour gap inside the line's span
        span = range(min(cols), max(cols) + 1)
        check(len(cols) < len(span), "fog row %d: has gaps" % row)
    check(min(rows[0]) != min(rows[2]) or max(rows[0]) != max(rows[2]), "fog: lines staggered")
    width = max(i // 5 for i in leds) + 1
    check(6 <= width <= 12, "fog: a sensible width, got %d" % width)

    # the renderer draws exactly this codepoint: assistreply.c's ICON_FOG is the map's key
    src = read("src/hassmic/assistreply.c")
    check("\\xf0\\x9f\\x8c\\xab" in src, "assistreply.c emits U+1F32B for fog")

    # an update carries the map: packed by bundle.sh, mounted by display-map.sh from boot.sh
    bundle = read("scripts/bundle.sh")
    check("$DDIR/LEDSegmentConfig.json" in bundle, "bundle.sh packs the glyph map")
    boot = read("scripts/system/boot.sh")
    check('display-map.sh" "$MAP_DIR/LEDSegmentConfig.json"' in boot, "boot.sh mounts the bundle's map")
    dm = read("devices/cheesecake/display-map.sh")
    check("TARGET=/system/etc/LEDSegmentConfig.json" in dm, "display-map.sh's target")
    check('mount -o bind "$MAP" "$TARGET"' in dm, "display-map.sh bind-mounts the map")


if __name__ == "__main__":
    main()
    if fails:
        print("%d failures" % fails)
        sys.exit(1)
    print("ok")
