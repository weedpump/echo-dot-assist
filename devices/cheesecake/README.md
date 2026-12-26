# Echo Dot 5th gen with clock, 2022 (`cheesecake`)

Model **C4E8S3**, the Echo Dot (5th Generation) with a clock: Amazon product `cheesecake`, board `AEOCZ`,
MediaTek MT8519. The 5 × 21 dot matrix behind the clock shows the clock, a running timer, the volume and the
current music title, and, if you like, what Assist answers — [the matrix display](../../docs/wiki/Matrix-display.md)
in the wiki has what it shows and its settings.

This port is pinned to **Fire OS 6.5.7.5 / build 8349**
(`update-kindle-cheesecake-NS6575_user_8349_0013323246980.bin`). It keeps Amazon's own display service, **DisplayD**,
so the clock, its brightness and its animations stay the Echo's; Hassmic only hands DisplayD text to render.

There is no guided setup: the port goes on through **gamer-firebreak**, as the Echo Dot 5's does, as a **layer** baked
into a rooted stock image. Nothing is compiled on your computer.

> [!IMPORTANT]
> **Status of this route.** gamer-firebreak's Cheesecake unlock has run once, on one Echo, on 8349, on 2026-12-16;
> `firebreak unlock --check` and this port's runtime — the matrix display, clock, timer, music titles and Assist
> replies — have run on hardware here as well. The layer route *with this port* and `firebreak stock` have not yet run
> on a Cheesecake (see [what has run](#what-has-run)). Treat your first layer run as a test on an Echo whose data is
> nothing to you.

- [Read this first](#read-this-first)
- [What you need](#what-you-need)
- [Install](#install)
- [Do I have to restore stock 8349 first?](#do-i-have-to-restore-stock-8349-first)
- [After the first boot](#after-the-first-boot)
- [Updating an existing installation](#updating-an-existing-installation)
- [Recovery](#recovery)
- [Reference (developers)](#reference-developers)

## Read this first

- **This is only the Echo Dot 5th gen with clock, C4E8S3.** The Echo Dot 5th gen without the clock (C2N6L4,
  [`cannoli`](../cannoli/README.md)) and the Dot 3rd gen with clock (36EBT3) are different models, and neither takes
  this port's files.
- **The port is made for Fire OS 8349.** The release's layer names that build, and gamer-firebreak puts the build a layer
  names on the Echo before it bakes the layer in, whatever the Echo held — so a unit on another listed build comes out
  on 8349. Keep the Echo **off Wi-Fi and out of the Alexa app** until it is rooted, so an Amazon update cannot move it
  off a build this route knows.
- **This is gamer-firebreak's route, run once so far.** `--check` has run here since; `firebreak stock`, a layer and a
  second unit have not run on a Cheesecake. Its [official Cheesecake guide][firebreak-guide] is the authority for the
  unlock itself, the boot chain and every case this page only names.
- **Never connect +5 V to the test pads.** The Echo keeps running on its own 15 V adapter; the USB wires carry data
  and ground only.
- **Keep the wires soldered.** They are the only way back in if both system slots are ever broken. gamer-firebreak
  also keeps a backup of both slots and the boot metadata on the PC, under `~/.local/share/firebreak-backups/` on
  Linux and macOS.
- **Do not use TWRP's generic wipe, format or ZIP-install menus** on this Echo's storage; only the commands this route
  uses have been looked at.
- **Only one Cheesecake has been opened so far.** Its USB pads were where the Echo Dot 5's are, and its route ran
  over them. Check yours against the USB connector with a meter before soldering.

## What you need

Besides the [general requirements](../../README.md#requirements) of the project:

- A T8 Torx screwdriver, a fine-tip soldering iron, flux, thin wire (26–30 AWG), and a USB cable to sacrifice or a
  USB breakout board — only its data and ground wires are used
- `adb`/`fastboot` (platform-tools), `uv`, and Python 3.12+; a Linux, macOS or Windows host
- A checkout of [gamer-firebreak][gamer-firebreak] — the `firebreak` on PyPI has no Cheesecake, whatever its
  "outdated" notice says
- This port's **layer**, `hassmic-cheesecake-overlay.zip`, from this fork's [releases][releases]

### gamer-firebreak

```sh
git clone https://github.com/Gamer92000/gamer-firebreak
cd gamer-firebreak
uv sync
```

On Linux, one udev rule lets firebreak reach the Echo's bootloader over USB, and your account needs the groups that
use it:

```sh
sudo groupadd -f plugdev
sudo install -m 644 contrib/73-cheesecake.rules /etc/udev/rules.d/73-cheesecake.rules
sudo udevadm control --reload-rules && sudo udevadm trigger
sudo usermod -aG plugdev,dialout "$USER"
```

Log out and back in. A local desktop session needs neither step in practice (`uaccess` in the rule covers it); they
matter over SSH. macOS needs no rule. On Windows, run `uv run firebreak` natively rather than in WSL, add Amazon's
vendor id `0x1949` to `%USERPROFILE%\.android\adb_usb.ini`, and give fastboot Android's bootloader driver — the
[official guide][firebreak-guide] has the details.

### The layer

This fork's releases carry, beside each model's bundle, `hassmic-cheesecake-overlay.zip`: this port in the form
gamer-firebreak bakes into the system image, a file of a few megabytes. Take it from the newest release of **this
fork**:

```sh
curl -fsS "https://api.github.com/repos/weedpump/echo-dot-assist/releases?per_page=1" |
python3 -c 'import json, sys; r = json.load(sys.stdin)
a = [a for a in r[0]["assets"] if a["name"] == "hassmic-cheesecake-overlay.zip"] if r else []
sys.exit("no release carries hassmic-cheesecake-overlay.zip yet: see the releases page") if not a else print(a[0]["browser_download_url"])' |
xargs curl -LO
```

By hand it is the top release on the [releases page][releases]. Download it anywhere and note where: [step 5](#5-unlock-and-install-with-the-layer)
takes its path. Leave the file as it is.

> [!CAUTION]
> **Only this fork's `hassmic-cheesecake-overlay.zip` fits this port.** A layer's manifest names a Fire OS build, not
> an Echo, so gamer-firebreak would also accept a Dot 5's or Dot 4's layer made for 8349 — and bake another model's
> binaries onto your clock Dot. Do not rename another model's layer or take it from another repository.

## Install

### 1. Open the Echo and solder USB

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="../../docs/img/cannoli-pads-dark.svg">
  <img src="../../docs/img/cannoli-pads-light.svg" alt="Wiring diagram, the board as printed with FLEX SIDE at the top: the 3×3 test-pad matrix in a silkscreen outline between the two large gold screw holes, a round pad above it. GND on the centre pad (cross-hatched, as the pad right of it); D− straight below GND, D+ the corner pad left of D−. The three pads are coloured as the USB wires they take; the +5 V wire stays unconnected.">
</picture>

The diagram is the Echo Dot 5's board, whose pads the one Cheesecake opened so far matched. Peel the rubber
foot off the base; the 3 × 3 matrix of gold test pads sits in a recess right behind it. Undo the four
T8 Torx screws underneath for good access to the board. Hold the board as the diagram draws it — `FLEX SIDE` printed
at the top, the matrix between the two large gold screw holes — and solder three wires:

| Pad | Where | USB wire |
|---|---|---|
| GND | centre pad of the nine, or the metal shield | black (or shield) |
| D− | straight below GND | white |
| D+ | corner pad left of D− | green |

**Check the three pads against the USB connector's own ground and data lines with a meter before soldering** — a pad
carrying another voltage can damage the Echo or the computer. Leave the cable's +5 V (red) wire unconnected and
insulated, insulate the joints, route the wires out through the recess, and put the screws and the foot back. The
[official guide][firebreak-guide] shows the same pads and says what it measured.

### 2. Prepare the host

Do the [gamer-firebreak setup](#gamer-firebreak) above: checkout, `uv sync`, and on Linux the udev rule and groups.
Keep the checkout open — every command below runs inside it. Do not let the Echo go on Wi-Fi yet.

### 3. Download the layer

Download `hassmic-cheesecake-overlay.zip` from this fork's [releases][releases] as [above](#the-layer). Note its
path. gamer-firebreak reads it the moment the command starts, and stops before the Echo is touched if it is missing
or is not a layer it can read.

### 4. Check the connection (writes nothing)

With the Echo powered from its own adapter and USB connected to the computer:

```sh
uv run firebreak unlock --device cheesecake --check
```

This does everything `unlock` does before its first write, and nothing more: it reads the access loader out of
Amazon's OTA, asks for the Echo's power to be cut and connected again, sends the loader into the bootloader's RAM,
reads what the loader reports — including slot B's partition sizes — and sends it `reboot`. **Nothing is written to
either slot.** If the loader does not leave USB, unplug and replug the Echo's power: it starts as before.

`--check` has run successfully on the test Echo; on yours it is the first test of your wiring and host setup.

### 5. Unlock and install with the layer

```sh
uv run firebreak unlock --device cheesecake --overlay ~/Downloads/hassmic-cheesecake-overlay.zip
```

Nothing needs to be plugged into the Echo yet. gamer-firebreak has checked the layer and Amazon's OTA, and asks
before the first write (`install TWRP in slot B, then replace slot A with rooted Fire OS`); answer `yes`. What
happens, in order:

1. **Power cycles, as it asks.** Each time the bootloader answers on USB for under a second after power-on, so cut the
   Echo's power when asked, wait, press Enter, and reconnect the power when it says so. It listens a few times before
   giving up; a cycle that misses is repeated, not fatal.
2. **TWRP to slot B, then the backup.** It writes the recovery and the loader that starts it, restarts into TWRP, and
   backs up slot A, slot B and the boot metadata to the PC.
3. **The rooted image, built on the computer.** It reads stock 8349 out of Amazon's OTA, makes the rooted system image
   with gamer-firebreak's edits and **this port's layer baked in**, patches the SELinux policy in recovery's memory,
   and has the Echo's own kernel read every changed file back before anything is written.
4. **The writes, each read back and compared.** The system image, the stock boot image and the rooted bootloader go to
   slot A, then slot A is selected.
5. **The first boot.** gamer-firebreak waits for the new system's adb, for up to ten minutes: a first boot after a new
   image is slow. When adb answers it checks the Echo and says it is rooted.

`--force` skips the questions. With another adb device plugged in, name this Echo with `ANDROID_SERIAL`. The result is
**rooted stock Fire OS 8349 with TWRP in slot B and this port in `/system/hassmic`** — nothing of Amazon's Alexa client
runs, and the Echo starts no updater service.

A run that stops is finished by running the same command again, with the same layer: gamer-firebreak looks at what the
Echo is doing and carries on.

## Do I have to restore stock 8349 first?

Usually **no**. The release's layer names 8349, and `unlock` puts the build a layer names on the Echo before it bakes
the layer in, whatever the Echo held:

| The Echo is on | What to do |
|---|---|
| 8349 (Fire OS 6.5.7.5) | Nothing before the install. Go on with [step 4](#4-check-the-connection-writes-nothing). |
| Another listed build: 8888, 8344, 8338, 8149 or 6562 | Nothing before the install: the layer names 8349, and `unlock` installs it first. |
| The 2022 launch firmware (`NS6555`/4302N) or firmware no listed build ships | Nothing before the install, but firebreak first asks about a one-way upgrade of nine volumes (the eFuse commit an Amazon update would make), then goes on. Treat it as the riskier first run. |
| A half-written slot A, an unknown build, or a run that stopped without a usable backup | Restore stock first, or when firebreak tells you to: `uv run firebreak stock --device cheesecake 8349` |
| Stock again, permanently | Restore stock: `uv run firebreak stock --device cheesecake 8349` (or without the build for 8888) |

`firebreak stock --device cheesecake 8349` puts stock 8349's system and boot image back on both slots, its U-Boot where
the Echo's differs, and its TEE, SCP and MCU firmware where the Echo's differ, each read back and compared, and selects
slot A. Userdata is not touched. `stock` has not yet run on a Cheesecake, and its write of the bootloader or a firmware
volume may be one-way — [the official guide][firebreak-guide] says when it asks. Do not run it "just in case": on a unit already on a listed build it only costs time, and on this
route the layer installs 8349 by itself.

## After the first boot

- **It is slow once.** The first boot after a new image can take minutes; gamer-firebreak waits up to ten for adb and
  says to power-cycle if nothing comes. After that the Echo starts in seconds.
- **Wi-Fi.** The Echo is not set up yet: it shows Amazon's orange setup spinner and offers Bluetooth setup. Set it up
  the way the wiki's [install and setup](../../docs/wiki/Install-and-setup.md) and
  [setting up from a phone](../../docs/wiki/Setting-up-from-a-phone.md) pages say — the guided PC setup does not cover
  this model. Keep it off Amazon's Alexa app.
- **Home Assistant.** Once the Echo has a network, Home Assistant finds it by ESPHome discovery (mDNS); accept it. If
  it does not appear, add it by address, port 26053. After it is adopted the orange spinner stops. The settings page
  address is the "Web UI address" diagnostic entity in Home Assistant.
- **The matrix.** The clock shows as soon as the port runs. The **Lights** page of the settings page has the
  **Matrix display** and **Matrix text** cards; [the matrix display](../../docs/wiki/Matrix-display.md) explains the
  switches, music titles, the uppercase setting and the Assist replies, with the parsing limits.
- **Signed updates.** Pick a channel under **System › Online updates** on the settings page (release or beta); Home
  Assistant then offers the Echo's firmware update entity, and an update installs only if it is signed with this fork's
  release key.

## Updating an existing installation

**Do not run firebreak again to update.** Firebreak is the first-time rooting and installation path; it would root the
Echo again.

Updates go over Wi-Fi and are signed:

- **Online:** on the settings page, **System › Online updates** to release or beta, then Home Assistant's firmware
  update entity (or the same check from the page). A published release carries every model's bundle; the Echo downloads
  the one for `cheesecake`.
- **Pushed:** from a checkout of this fork, `DEVICE=cheesecake scripts/ota-push.sh <echo-ip>`. The Echo checks it
  against its `update.pub`, which the layer put in the system image — the public half of the release key the published
  bundles are signed with (a build signed with a key of your own needs a layer of your own; the README's
  [updating section](../../README.md#updating) has it).

Installed updates live under `/data/local/hassmic/ota`, not in the system image. An update that passes its self test
becomes the factory copy the Echo falls back to; one that does not is dropped and the previous version runs again.
Volume Up held while the power goes on still enters TWRP in slot B.

## Recovery

- **A firebreak run stops:** run the same command again with the same `--overlay` and path. It carries on from what the
  Echo is doing and rewrites what it was writing.
- **Rooted Fire OS does not start, or nothing shows on USB:** run the same command again — it starts the Echo in its
  bootloader and puts TWRP back. The soldered wires are the way in.
- **TWRP does not answer:** check the wires and another USB port; TWRP is on USB as `18d1:d001`, `Cheesecake-TWRP`,
  firebreak's fastboot as `1949:0670`, Amazon's bootloader as `0e8d:2000`. The
  [official guide's "If a run stops"][firebreak-guide] and firebreak's
  [troubleshooting][firebreak-troubleshooting] name each case.
- **Back to stock:** `uv run firebreak stock --device cheesecake 8349` (or without the build for 8888). TWRP and the
  rooted bootloaders go with it; the Echo's data stays, so this port's files under `/data` remain with nothing to start
  them. Afterwards the Echo is Amazon's own, and the bootloader's USB loader over the soldered wires is the only way
  back in.
- **A failed update** needs no firebreak: the Echo falls back to the previous version by itself (see
  [Updates](../../docs/wiki/Updates.md)).

## Reference (developers)

### Installation path

`device.conf` selects `INSTALL=cheesecake-ubi`: `/system` is an immutable SquashFS image, so the port is baked into the
system image while gamer-firebreak makes it, not written to `/system` by an installer. The layer packs what an update
would install: every file under `/system/hassmic`, `VERSION`, `update.pub` and `hassmic.rc` as `/init.hassmic.rc`, plus
the model's and Hassmic's SELinux rules and the mirror script. Its manifest names 8349 from the bundle's
`device.conf` `FIRMWARE_FILE`, so gamer-firebreak refuses a layer that names none and installs the build a layer names
before baking it in.

Cheesecake's persistent ring set lives under `/data/local/hassmic/leds/etc`; the bootstrap exports that path as
`HASSMIC_LED_ROOT`, so ring generation and status use its saved stock config and digest. Signed updates and promotion
pointers live under `/data/local/hassmic/ota`: a self-tested update becomes the data-backed factory version
(`main.sh promote_data_factory`), and a boot that is not reached from the network rolls back to the previous reached
version or the image copy.

The display is Amazon's DisplayD, driven over AIPC/APLT (`displayd_native.cpp`), with the glyph map from
`devices/cheesecake/LEDSegmentConfig.json` installed with the bundle and mounted at every satellite start by
`boot.sh` → `display-map.sh` over `/system/etc/LEDSegmentConfig.json`. The map adds the fog glyph (U+1F32B) to stock's
font. The research notes are in [`docs/re-displayd-cheesecake.md`](../../docs/re-displayd-cheesecake.md) and the wiki's
[matrix display](../../docs/wiki/Matrix-display.md).

Build profile: `board.c`, `device.mk`, `kconfig`, `Module.symvers` and `probe.md5` record the 8349 audio, Pryon,
LED-shim, Wi-Fi motion and kernel ABI inputs. Keep the firmware pin until the port is explicitly checked against
another build. The image is built for `armv7a-linux-androideabi24` against the stock 8349 libraries.

### Image, restore scope and policy

The pinned package is `update-kindle-cheesecake-NS6575_user_8349_0013323246980.bin`, SHA-256
`5d500609b358f49cdaac6b8331a453f80922b398371d7fef86f61189258c5d5f`. Firebreak's `stock` reads every non-padding image
of the selected OTA: `system`, `boot` and U-Boot on both slots, the MCU, SCP and both TEE volumes, and the four raw
`brhgptlk` copies. The three `reserve_*` partitions are zero padding in every surveyed OTA and stay untouched; IDME,
persist, misc, cache and userdata are outside the OTA image restore. After an `unlock`, slot A holds the rooted 8349
system with the port and slot B holds recovery, so the installed Echo is not stock on every partition.

The layer follows the Echo Dot 5's current permissive root model; privilege reduction is a later hardening pass. An
older Cheesecake builder patched stock init triggers through `hassmic.debug.stock`; Firebreak layers leave those
triggers stock, so check normal startup and `stock-online` mode during the first acceptance.

### What has run

- **On hardware:** this port's runtime on a rooted 8349 Echo Dot 5 with clock — the matrix displaying the clock, a
  timer, music titles and Assist replies, with the uppercase setting.
- **Once, on one Cheesecake, 2026-12-16:** gamer-firebreak's `unlock --device cheesecake` from stock 8349, without a
  layer; it rooted the Echo and its recovery, adb daemon, policy tool and UBI helper ran. The official guide's
  [what has run][firebreak-guide] has the full account.
- **`firebreak unlock --device cheesecake --check`** has run successfully on the test Echo here.
- **Not yet on a Cheesecake:** this port's layer route (`--overlay`), `firebreak stock` with any build, the read and
  write of the bootloader's raw partitions, the upgrade of a unit on launch firmware, a second unit, and the route from
  Linux or Windows.
- The port's update/rollback lifecycle and the ring-resource mount are in the running image; their acceptance on the
  production image remains open.

[firebreak-guide]: https://github.com/Gamer92000/gamer-firebreak/blob/main/docs/cheesecake.md
[gamer-firebreak]: https://github.com/Gamer92000/gamer-firebreak
[releases]: https://github.com/weedpump/echo-dot-assist/releases
[firebreak-troubleshooting]: https://github.com/Gamer92000/gamer-firebreak/blob/main/docs/troubleshooting.md
