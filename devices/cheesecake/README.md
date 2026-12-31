# Echo Dot 5th gen with clock, 2022 (`cheesecake`)

Model C4E8S3 (`AEOCZ`), MediaTek MT8519, Fire OS 6.5.7.5 (`NS6575`/8349), `ro.product.device` = `cheesecake`.
This fork's port is pinned to **Fire OS 8349** (`update-kindle-cheesecake-NS6575_user_8349_0013323246980.bin`); the
upstream profile is 8888 (`NS65751`) and differs only in the firmware pin, the `PuffinApp` hash and the kernel's
`CONFIG_LOCALVERSION` (see "Reference: the profile" below).

It is installed the way the [Echo Dot 5](../cannoli/README.md) is: you solder three wires and run gamer-firebreak
([Gamer92000's unofficial fork](https://github.com/Gamer92000/gamer-firebreak) of [firebreak](https://github.com/bboe/firebreak)),
which builds nothing and downloads the few pieces it needs, and you hand it this port's **layer**, a file of about
7 MB from this fork's releases. What it installs is **rooted stock Fire OS with TWRP and this port on it**:
gamer-firebreak makes the rooted system image on your computer from Amazon's stock one and bakes the layer in. Without
`--overlay` the Dot is plain rooted stock. The commands are on this page to run by hand, or the
[guided setup](#the-guided-setup) runs them with you.

- **Platform**: the Echo Dot 5's: the same chip, kernel (5.4.86), microphones, amplifier, light ring, light sensor and NAND
  storage, and the same boot chain. `scripts/otatool.py`'s remount path does not apply.
- **Clock display**: 107 dots behind the front fabric, on three LED driver chips. Amazon builds this Echo with one of
  three kinds of them (TI LP5036, ISSI IS31FL3246 or Awinic AW21036); the port finds which, as stock does. It has
  only been tried on the AW21036 ([more](#reference-the-clock-display)). Hassmic draws the display itself
  ([`display.c`](../../src/hassmic/display.c)); this fork's additions (music titles, scrolling text, volume, Assist
  replies) run on it too ([Matrix display](../../docs/wiki/Matrix-display.md)).
- **USB**: no connector. It comes out on the 3×3 matrix of gold test pads in a recess behind the base's rubber foot,
  and one of the nine carries 12 V: wired up in [the first step](#1-open-the-dot-and-wire-usb) below.

## Read this first

- **Pad 6 of the USB pads, right of the centre, carries 12 V.** Tape over it before you solder anything
  ([step 1](#1-open-the-dot-and-wire-usb)). On a USB wire it can damage the Dot and the computer.
- **The port is made for Fire OS 8349.** The release's layer names that build from the bundle's `device.conf`
  `FIRMWARE_FILE`, and gamer-firebreak puts the build a layer names on the Echo before it bakes the layer in, whatever
  the Echo held — so a unit on another listed build comes out on 8349. Keep the Echo **off Wi-Fi and out of the Alexa
  app** until it is rooted, so an Amazon update cannot move it off a build this route knows.
- **gamer-firebreak's route has run on a few of these Dots, in parts and in several versions**, by their owners'
  reports: the unlock on a Dot on firmware 8349 from a Mac; back to stock 8888 and then the unlock with a layer from
  Windows ([gamer-firebreak #12][gf12]); the upgrade of older firmware and then the unlock from a Mac (there too).
  Nobody has reported a run from Linux, or all of it with today's gamer-firebreak ([its own list][firebreak-guide]).
  Keep the wires on and expect to run a command again. Read gamer-firebreak's own guide before you start, and where it
  and this page disagree, believe gamer-firebreak.
- **Take this model's layer, not the Dot 5's.** gamer-firebreak cannot tell them apart and would take either.
- **Never let the Echo update.** Every unlock uses a hole in Amazon's software, and updates close such holes. Do not set
  it up with the Alexa app, and keep it off Wi-Fi until the install is done.
- **Never connect +5 V to the test pads.** The Dot keeps running on its own power adapter; the USB wires carry data and
  ground only.
- **Do not use TWRP's generic wipe, format or ZIP-install menus** on this Dot's NAND: only the commands this route uses.
- **Keep the wires soldered.** They are the only way back if both system slots are ever broken
  ([why](../cannoli/README.md#reference-the-boot-chain-and-the-unlock)). gamer-firebreak also keeps a backup of slot A,
  slot B and the boot metadata on the PC, under `~/.local/share/firebreak-backups/` on Linux and macOS.
- A Dot that still holds its 2022 launch firmware needs one **one-way step** during the install: gamer-firebreak upgrades the
  firmware of its small processors, which can burn an anti-rollback fuse that never comes back. It asks first
  ([details](#a-dot-on-its-launch-firmware)).

## The guided setup

`scripts/setup.sh cheesecake`, on Linux, goes through this page with you: it installs gamer-firebreak and its USB rules,
takes the newest release's layer or builds one from your checkout, shows the wiring, tries the wires without writing
anything (`unlock --check`), runs gamer-firebreak (which asks its own questions, as [below](#3-unlock-and-install)), then
puts the Dot on your Wi-Fi, typed on the PC or given from your phone, and takes your settings. It can be stopped and run
again at any point, and `--dry-run` shows the steps without doing any.

**It has not run on a real Dot with clock yet**, and neither has gamer-firebreak's `--check` on this model. Nobody has
reported this Dot rooted from Linux either, only from a Mac and from Windows. If the wires
are right and only that step fails, skip it: the unlock asks the Dot the same before it writes anything. Read this page
first, and [report](https://github.com/weedpump/echo-dot-assist/issues) what the setup did. On a Mac and on Windows,
gamer-firebreak is run by hand.

## What you need

Besides the [general requirements](../../README.md#requirements) of the project:

- A T6 Torx screwdriver, a fine-tip soldering iron, flux, thin wire (26–30 AWG), heat-proof tape for the 12 V pad, a
  multimeter, and a USB cable to sacrifice or a USB breakout board: only its data and ground wires are used
- `adb`/`fastboot` (platform-tools), `uv`, and Python 3.12+; a Linux host, a Mac, or Windows with gamer-firebreak run
  natively ([gamer-firebreak's guide][firebreak-guide] has the drivers it needs). On Windows, switch off Git's change of
  line endings before you clone: `git config --global core.autocrlf false`

This repository is only needed for a layer or updates of your own. Commands here that start with `cd ../echo-dot-assist`
or `cd ../gamer-firebreak` assume the two checkouts beside each other.

### gamer-firebreak

gamer-firebreak runs from its checkout: the official `firebreak` on PyPI has no cheesecake, whatever its "outdated"
notice says. Set it up once:

```sh
git clone https://github.com/Gamer92000/gamer-firebreak
cd gamer-firebreak
uv sync
```

On Linux, let your account reach the Echo over USB:

```sh
sudo groupadd -f plugdev
sudo install -m 644 contrib/73-cheesecake.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
sudo usermod -aG plugdev,dialout "$USER"
```

Log out and back in if your account was added to either group. A Mac needs no rule and no driver.

### The layer

This port's **layer** is the file `hassmic-cheesecake-overlay.zip`, in the releases of this fork beside
`hassmic-cheesecake.bundle`. It is this port as gamer-firebreak installs it: everything an update of this port would put
on the Dot, in the form gamer-firebreak bakes into the system image while it makes it. Take it from the newest release,
beta or not:

```sh
curl -fsS "https://api.github.com/repos/weedpump/echo-dot-assist/releases?per_page=1" |
python3 -c 'import json, sys; a = [a for a in json.load(sys.stdin)[0]["assets"] if a["name"] == "hassmic-cheesecake-overlay.zip"]
sys.exit("the newest release carries no layer yet: see the releases page") if not a else print(a[0]["browser_download_url"])' |
xargs curl -LO
```

GitHub lists the newest release first, betas included; by hand, it is the top one on the [releases page][releases].
Note where you put it: [step 3 of the install](#3-unlock-and-install) takes its path. Leave the file as it is:
gamer-firebreak reads it the moment the command starts, and stops before the Echo is touched if it is missing or is not
a layer.

## Install

### 1. Open the Dot and wire USB

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="../../docs/img/cheesecake-pads-dark.svg">
  <img src="../../docs/img/cheesecake-pads-light.svg" alt="Wiring diagram, the board as printed with FLEX SIDE at the top: nine gold pads in three rows of three, in a printed outline between the two large gold screw holes, a round pad just above it. GND on the centre pad, D− on the pad straight below it, D+ on the corner pad left of D−. The pad right of the centre is ringed in red: it carries 12 V, no wire goes there, tape over it before soldering. The USB cable's +5 V wire stays unconnected.">
</picture>

Unplug the Dot's power cable first, and leave it out while the board is open. Peel the rubber foot off the base and undo
the four T6 Torx screws. The USB pads are in the recess behind the foot: nine gold pads, three by three, in a printed
outline between the two large gold screw holes, with a single round pad just above them. Hold the board as the diagram
draws it, with `FLEX SIDE` printed at the top: upside down the pads look much the same, and the 12 V pad is on the other
side. If you do not find those marks, stop and ask, with a photo.

With a multimeter, before anything else: the centre pad is connected to the metal shield; the pad right of the centre,
the pad straight below the centre and the bottom left corner pad are not. Anything else: stop, these are not the pads.
Tape over the pad right of the centre (12 V) and the one left of the centre before you solder.

| Pad | Where | USB wire |
|---|---|---|
| GND | centre pad of the nine, or the metal shield | black (or shield) |
| D− | straight below GND | white |
| D+ | corner pad left of D− | green |

With the multimeter again, before any power: each wire is connected to its own contact of the USB plug, and none of the
three to another or to the 12 V pad (lift a corner of its tape for this, and press it back down).

Soldering to the GND pad can be hard. Ground does not have to be the pad: tape the cable's ground wire onto the Dot's
metal shield instead.

Leave the cable's +5 V (red) wire unconnected and insulated. Insulate the joints, route the wires out through the
recess, put the screws back in, stick the foot loosely back on, and plug the USB end into the PC.

### 2. Connect the Dot

Plug the USB cable into the PC. Leave the Dot's own power cable out: the next step says when it goes in. If another device is on adb (a phone counts), unplug it for the install, or set
`ANDROID_SERIAL` to the Dot's.

### 3. Unlock and install

The Dot keeps two system slots: A runs Fire OS, B holds the recovery this install puts there. In the gamer-firebreak
checkout, with the path of the layer from [The layer](#the-layer):

```sh
cd gamer-firebreak
uv run firebreak unlock --device cheesecake --overlay ~/Downloads/hassmic-cheesecake-overlay.zip
```

What you do, and what it does, in order. It is the Dot 5's sequence; where gamer-firebreak's words differ from these,
believe them:

1. **The questions.** gamer-firebreak checks the layer and Amazon's pinned update, and asks before the first write.
   It also asks about the build it roots, which it does until it knows that build restored and unlocked on this model.
   Answer `yes`.
2. **The first power cycle.** When it asks for the Echo's power to be cut, unplug the Dot's power cable, wait 5 s and
   press Enter; when it asks for the power again, plug it back in. The boot loader answers on USB for under a second
   after power-on, so it only works in that order; if it says *did not answer*, cut the power and connect it again.
   Then it writes TWRP to slot B.
3. **The second power cycle**, the same way: it selects slot B, and the Dot restarts into TWRP. The clock stays dark in
   TWRP. The light ring should fill in orange once TWRP is up, which has not been seen on this model yet; a ring that
   keeps turning instead is no sign of a failure. On a Dot with older
   low-level firmware it asks one question more here, the one-way upgrade ([details](#a-dot-on-its-launch-firmware)).
4. **The backup and the image.** It backs up slot A, slot B and the boot metadata to the PC, patches the SELinux policy
   in the recovery's memory, and builds the rooted system image **on the computer**: Amazon's stock 8349 image with
   gamer-firebreak's edits and this port's files and policy rules from the layer baked in. The Dot's own kernel reads
   every file it changed back before anything is written.
5. **The writes.** The image, the stock boot image and the rooted boot loader go to slot A, each read back and compared. Where the
   Dot's own boot loader differs from the update's, it asks before it writes that too.
6. **The third power cycle**, the same way: it selects slot A, and the Dot reboots into the new system. gamer-firebreak
   waits for its adb, for up to ten minutes; a first boot after a new image is slow. When adb answers it checks the Dot
   and says it is rooted.

The Dot then runs this port on rooted stock Fire OS 8349 with TWRP in slot B. No button is pressed at any point:
gamer-firebreak catches the boot loader in the second after power-on. A run that stops is resumed by running the same
command again; it carries on from wherever the Dot is.

### Do I have to restore stock 8349 first?

Usually **no**. The release's layer names 8349, and `unlock` puts the build a layer names on the Echo before it bakes
the layer in, whatever the Echo held:

| The Echo is on | What to do |
|---|---|
| 8349 (Fire OS 6.5.7.5) | Nothing before the install. Go on with [step 3](#3-unlock-and-install). |
| Another listed build: 8888, 8344, 8338, 8149 or 6562 | Nothing before the install: the layer names 8349, and `unlock` installs it first. |
| The 2022 launch firmware (`NS6555`/4302N) or firmware no listed build ships | Nothing before the install, but firebreak first asks about a one-way upgrade of nine volumes (the eFuse commit an Amazon update would make), then goes on. Treat it as the riskier first run. |
| A half-written slot A, an unknown build, or a run that stopped without a usable backup | Restore stock first, or when firebreak tells you to: `uv run firebreak stock --device cheesecake 8349` |
| Stock again, permanently | Restore stock: `uv run firebreak stock --device cheesecake 8349` (or without the build for 8888) |

`firebreak stock --device cheesecake 8349` puts stock 8349's system and boot image back on both slots, its U-Boot where
the Echo's differs, its TEE, SCP and MCU firmware where the Echo's differ, each read back and compared, and selects
slot A. Userdata is not touched. `stock` has not yet run on a Cheesecake here, and its write of the bootloader or a
firmware volume may be one-way — the [official guide][firebreak-guide] says when it asks. Do not run it "just in case":
on a unit already on a listed build it only costs time, and on this route the layer installs 8349 by itself.

## How the layer works

This model's `device.conf` selects `INSTALL=cheesecake-ubi`: `/system` is a read-only SquashFS image and
`scripts/install-system.sh`, the installer other models use, refuses this device, so the port goes into the image while
it is made. The layer is the port's own update bundle (every file of it under `/system/hassmic`, plus `update.pub`,
`VERSION`, and `hassmic.rc` as `/init.hassmic.rc`) and the SELinux chain: this model's
[`sepolicy.rules`](sepolicy.rules) and hassmic's own, with the mirror script's rules after each.
`scripts/overlay.py` packs it; it takes the model from the bundle's `device.conf` (`PRODUCT=cheesecake`, `LAYER=1`) and
the Fire OS build the layer names from its `FIRMWARE_FILE`, 8349. gamer-firebreak puts that build on the Dot before it
bakes the layer in, whatever the Dot held.

**The update key.** The released layer carries the release key's public half, the key `hassmic-cheesecake.bundle` is
signed with: updates from a channel work on every Dot, and a pushed bundle has to be signed with the release key. In
this fork that is the fork's own release key (`secrets/release.pub`, named by `secrets/fork.conf`). A bundle of your
own, signed with your `secrets/update.key`, gives a layer with your `secrets/update.pub` in it:

```sh
cd ../echo-dot-assist
[ -f secrets/update.pub ] || python3 scripts/otatool.py keygen secrets/update.key secrets/update.pub
DEVICE=cheesecake STUBS=1 make all
DEVICE=cheesecake scripts/bundle.sh secrets/update.key "$(DEVICE=cheesecake make -s version)"
scripts/overlay.py pack build/cheesecake/hassmic.bundle hassmic-cheesecake-mine.zip
```

**What a layer may do.** gamer-firebreak bakes what the manifest names into the image and runs a mirror script on the
computer it runs on. Take a layer from a release you trust, as you take the bundle.

## After the install

The Echo boots into this port on rooted stock Fire OS 8349: Amazon's system apart from root adb over USB, no updates, and
`/system/hassmic` holding the port. Put the Dot on your Wi-Fi [from your phone](../../docs/wiki/Setting-up-from-a-phone.md)
(the guided setup has done that by now), then add it in Home Assistant.

adb over USB takes only the computer the install ran on, by its key (`~/.android/adbkey`): keep a copy of that key if you
change computers.

**The clock** shows the time by itself once Home Assistant has told the Echo the time and your time zone. Its settings are on
the settings page under **Lights**, and in Home Assistant: on or off, brightness, automatic brightness, 12-hour clock,
timers and the action `clock_show` for a temperature or a weather icon of your own. The wiki has them all:
[the clock display](../../docs/wiki/Light-ring.md#echo-dot-with-clock-the-clock-display).

**Signed updates** arrive over Wi-Fi: pick a channel under **System › Online updates** on the settings page (release or
beta); Home Assistant then offers the Echo's firmware update entity, and an update installs only if it is signed with
this fork's release key. A pushed update has to verify against `update.pub` ([above](#how-the-layer-works)):

```sh
DEVICE=cheesecake scripts/ota-push.sh <echo-ip>
```

Installed updates live under `/data/local/hassmic/ota`, not in the system image. An update that passes its self test
becomes the factory copy the Echo falls back to; one that does not is dropped and the previous version runs again.
Volume Up held while the power goes on still enters TWRP in slot B.

## Going back to stock

```sh
cd ../gamer-firebreak
uv run firebreak stock --device cheesecake 8349
```

This puts the stock 8349 system, boot image and bootloader back on both slots from Amazon's update, with readback
verification, and selects slot A; afterwards the Dot is Amazon's own, and the only way back in is the boot loader's USB
loader over the wires. The Dot's data is not touched, so this port's files under `/data` stay with nothing to start them.
One owner has run `stock` on a Dot with clock, with a gamer-firebreak of 2026-12-17 or before, and it started in stock
Fire OS ([#12][gf12]).

## Troubleshooting

### A Dot on its launch firmware

The six Fire OS builds gamer-firebreak lists for this model (6562, 8149, 8338, 8344, 8349 and 8888) all ship the same
low-level firmware. A Dot that still has another, such as that of the 2022 launch build (`NS6555`/4302N), is upgraded
during the install, whatever Fire OS it runs: gamer-firebreak sees it from the recovery it just installed, asks once, writes
nine volumes from Amazon's 8888 and the boot loader, and goes on. **That is one-way**: it can burn an anti-rollback fuse, after
which older firmware never starts again. One owner reported it done on a Dot with clock (2026-12-20, [#12][gf12]).

### The light ring stays dark

The launch firmware's LED co-processor has no program for the ring. One of the Dots with this port came from that
firmware and was brought to 8888 before gamer-firebreak did the [upgrade above](#a-dot-on-its-launch-firmware): the clock works,
the ring stays dark. The way out is to update gamer-firebreak (`git pull`, `uv sync`) and run the install command again, with
the layer: it then asks for the upgrade. Whether that brought this Dot's ring back has not been reported yet.

### The clock stays dark, or shows Amazon's clock

The wiki says what to look for in the log:
[the clock display](../../docs/wiki/Light-ring.md#echo-dot-with-clock-the-clock-stays-dark-or-shows-amazons-clock). If your
Dot has one of the two LED drivers nobody has tried, please open an issue with those lines, also when it works.

### The layer is refused, or the image does not fit

As on the Echo Dot 5: [the layer is refused](../cannoli/README.md#the-layer-is-refused),
[the image does not fit its volume](../cannoli/README.md#the-image-does-not-fit-its-volume). gamer-firebreak says so before
anything is written.

### A firebreak run stops, or rooted Fire OS does not start

Run the same command again with the same `--overlay` and path. It carries on from what the Echo is doing and rewrites
what it was writing. If the Echo does not come up on USB, run the same command again — it starts the Echo in its
bootloader and puts TWRP back. The soldered wires are the way in; the [official guide][firebreak-guide] and
firebreak's troubleshooting name each case.

## How the port runs

**Worked out from the firmware and checked against it:**

- **Audio, wake word, mixer**: `libmixerAPI.so`, `libpryon.so` and `libasp.so` are byte for byte the Echo Dot 5's
  ([`probe.md5`](probe.md5)); `bin/mixer` is the same build; `PuffinApp` is this firmware's own build.
- **SELinux**: every type and attribute the rules name is in this firmware's policy. The rules follow the Echo Dot 5's
  current permissive root model; privilege reduction is a later hardening pass.
- **Kernel**: the configuration in `boot.img` is the Dot 5's but for the local version, the stack protector and the system
  keyring ([`kconfig`](kconfig)). The symbol CRCs, read from `boot.img` with `tools/kcrc.py`, are the Dot 5's for every
  symbol Wi-Fi motion's module imports ([`Module.symvers`](Module.symvers)).
- **Services and paths**: every stock service [`device.conf`](device.conf) names, the Alexa start trigger, the wake word
  manifest and the sounds' folder are there. The device trees name the same buttons, mute switch, amplifier, light sensor
  and ring as the Dot 5's.

**What differs from the Dot 5's files**: the product's names, model number and firmware in `device.conf` and
[`board.c`](board.c); this firmware's own [`kconfig`](kconfig), `probe.md5` and `stubs/`; and the clock display
(`display_chips` in `board.c`, `DISPLAY_LEDS` and `DISPLAY_SERVICE` in `device.conf`, `CLOCK_DISPLAY` in
[`device.mk`](device.mk)). The speaker gain, light sensor, thermal zone, call microphone, music latency and SCO routes in
`board.c` are the Dot 5's measurements; the volume curve is still the Dot 2's placeholder. Wi-Fi motion's module builds
and has not been loaded.

**Updates and rollback (this fork's `cheesecake-ubi`).** `/system` is an immutable SquashFS image, so the port is baked in
while gamer-firebreak makes it. Cheesecake's persistent ring set lives under `/data/local/hassmic/leds/etc`; the bootstrap
exports that path as `HASSMIC_LED_ROOT`, so ring generation and status use its saved stock config and digest. Signed
updates and promotion pointers live under `/data/local/hassmic/ota`: a self-tested update becomes the data-backed
factory version (`main.sh promote_data_factory`), and a boot that is not reached from the network rolls back to the
previous reached version or the image copy. This is the same model an existing 8349 installation already runs, so its
updates stay compatible across this change.

## Reference: the clock display

hassmic draws it itself ([`display.c`](../../src/hassmic/display.c)). At each start root's `main.sh` gives it the chips' files
(`DISPLAY_LEDS`), and only then stops Amazon's `displayd`, which would draw its own clock over ours and blank the display in a
dark room. Amazon's software starts `displayd` again now and then, so `main.sh` keeps it down.

**The dots.** Three chips of 36 channels behind Linux's LED class: `frame_0` left, `frame_1` middle, `frame_2` right, as the
clock stands upright. They carry one chain of dots in turn, column by column from the left, each column top to bottom:

- 21 columns of 5 dots, then two dots at the far right: the upper shows that a timer runs, the lower is stock's for alarms.
- The left chip's channel 0 is wired to nothing.
- The chips change over in the middle of a column: the top dot of the right block's first column is the middle chip's
  channel 35.

This was measured dot by dot on an AW21036 Dot (2026-12-08). The first reading was half a turn around, which the digits 0, 1,
2, 5 and 8 do not show; measure with a 3 or a 7. The device trees give all three drivers the same `frame-channel-map`, so one
map serves them. Fire OS 8349's boot image carries the same three drivers and map, and its `led_display_config.json`,
`LEDSegmentConfig.json` and `init.displayd.rc` are byte for byte 8888's.

**The driver.** The boot loader enables the one the board has; the name in `/sys/class/leds` (`aw21036:frame_0`) tells which.
The LP5036 and the IS31FL3246 are supported from the firmware alone (`led_display_config.json`, `libdisplay_hal.so`, the
device trees).

**The brightness** goes by the table stock uses, `/system/etc/led_display_config.json`: per driver and colour of the cover,
133 steps of the value in the frame, the `brightness` file and a global one (`whitebalance`, `global_current`). Stock lowers
the top step while the Echo is hot; hassmic does not. Writing the brightness latches a chip anew, so the level is written only
when it changes, and a picture only when its dots do.

**Settings and Home Assistant**: `clock_display`, `clock_brightness`, `clock_face`, `clock_timers`,
`clock_auto_brightness`, `clock_darkest` (page only) and `clock_12h` in the settings page's **Lights › Clock display**
card; the matching switches, numbers, select and the action `clock_show` in Home Assistant
([the clock display](../../docs/wiki/Light-ring.md#echo-dot-with-clock-the-clock-display)). An Echo that ran this fork's
earlier DisplayD build carries its `display_on`, `display_brightness`, `display_adaptive_brightness` and
`display_clock_24h` over to `clock_display`, `clock_brightness`, `clock_auto_brightness` and `clock_12h` once, when the
new keys are not set yet.

## Reference: the fork's display features

The matrix is Hassmic's own (`display.c` + `displaytext.c`): free text in stock's glyph map
(`LEDSegmentConfig.json`, with the fork's fog and ↑ ↓ glyphs), centred when it fits (with compact spacing when that
makes a line fit) and scrolling one pass otherwise; music titles from Music Assistant / Sendspin and Bluetooth
AVRCP in capitals with the **Uppercase display text** switch (one source at a time, one full pass then back to the
clock, a new track shows it again, pause mark for two seconds); the volume level for three seconds; Assist replies
parsed by `assistreply.c` (German and English: temperature with weather symbol, high and low, humidity or battery
level, fog included, decimal comma as point) with **Show Assist replies**; and text from the **Matrix text** card,
Home Assistant's text entity or the `matrix_display_text` action, for **Display text timeout** seconds. **Scroll
speed** (`display_scroll_speed`, 1–20 columns/s, default 6; also a number entity in Home Assistant) sets how fast
long lines and titles move. Timers and `clock_show`'s hold stay above all of them. See
[Matrix display](../../docs/wiki/Matrix-display.md).

An Echo that ran this fork's earlier DisplayD build carries its `display_on`, `display_brightness`,
`display_adaptive_brightness` and `display_clock_24h` over to `clock_display`, `clock_brightness`,
`clock_auto_brightness` and `clock_12h` once, when the new keys are not set yet; `display_uppercase`,
`display_assist_replies` and `display_text_timeout` keep their values and appear again as before;
`display_scroll_speed` is new with this port. The old
`matrix_display`, `matrix_display_adaptive_brightness`, `matrix_display_brightness` and `matrix_display_24_hour_clock`
entities are replaced by the clock's entities of the same meaning (renamed in Home Assistant; automations on them need
the `clock_*` names). The retired DisplayD backend (`displayd.c`, `displayd_native.cpp`) stays in the tree for the host
tests only and is never started on the Echo; the research notes are in
[`docs/re-displayd-cheesecake.md`](../../docs/re-displayd-cheesecake.md).

[firebreak-guide]: https://github.com/Gamer92000/gamer-firebreak/blob/main/docs/cheesecake.md
[releases]: https://github.com/weedpump/echo-dot-assist/releases
[gf12]: https://github.com/Gamer92000/gamer-firebreak/issues/12
