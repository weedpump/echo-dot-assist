# Echo Dot 5th gen with clock (cheesecake), Fire OS 6.5.7.5 / 8349: Android 7.1.2, SDK 25, ARM32 bionic.
# This fork's profile is pinned to 8349 (the firmware firebreak installs here); upstream's 8888 profile differs
# only in FIRMWARE_ID/FILE/SHA256, the PuffinApp hash (probe.md5), the kconfig's CONFIG_LOCALVERSION and one
# Module.symvers entry.  API 24 is the NDK target of the other Android 7.1.2 Echo profiles.
TARGET := armv7a-linux-androideabi24
AUDIO  := src/hassmic/audio_mixer.c
# volume and mute through com.doppler.audiod over liblipc (audio_mixer.c, the stock tool as fallback)
NATIVE_AUDIO_LIPC := 1
WAKE   := src/hassmic/wake_pryon.c
LIBS   := libmixerAPI.so libpryon.so libopus.so libz.so
# ledcontroller with libhmled.so: Home Assistant's light drawn into an animation the LED manager holds (ledshim.c)
LEDSHIM := 1
# the clock display: the LED matrix written by the daemon itself (display.c; board.c names the chips' files).
# The fork's own DisplayD backend (DISPLAYD := 1, displayd.c/displayd_native.cpp) is not built here: only one
# display driver may drive the matrix (the code stays in the tree for the feature port).
CLOCK_DISPLAY := src/hassmic/display.c
# Wi-Fi motion: MediaTek's wlan_mt76x3_sdio.ko (MT7653, a module of its own, on mac80211 here) has gen4m's RX path as
# athena's driver of that name; kernel 5.4.86 (32-bit ARM, Linaro GCC 4.9), Android's common kernel, config from
# boot.img's IKCONFIG with the stack protector off, the system keyring off and LOCALVERSION for the vermagic.  No
# kallsyms_lookup_name export, no patch_text, read-only module text: HM_DRIVER_SYMS (the driver's own symbol table,
# a vmap'd alias for the write).  Its struct module has init at 0xfc, kernel.org's at 0xd8: KMOD_INIT.
# CONFIG_MODVERSIONS is on, so devices/cheesecake/Module.symvers carries the 8349 kernel's own CRCs (tools/kcrc.py,
# out of boot.img, checked against the stock modules' __versions).
KMOD      := hassmic_rcpi4m
KCFLAGS   := -DHM_DRIVER_SYMS
KMOD_INIT := 0xfc
KVER      := 5.4.86
KSRC_URL    := https://cdn.kernel.org/pub/linux/kernel/v5.x/linux-5.4.86.tar.xz
KSRC_SHA256 := eb36b5fc6ef7b953acba0a3e62d872e0330c4d34b38d58f5714493a4fe3b0e8b
KCONFIG   := devices/cheesecake/kconfig
