# OnePlus 9 (`lemonade` / `LE2113`) Aftermarket Screen Touch Fix for LineageOS

If you replaced the screen on a **OnePlus 9 (`lemonade` — `LE2110` / `LE2111` / `LE2113` / `LE2115`)** with an inexpensive aftermarket OLED + frame assembly and found that **the display lights up fine, touch works in stock OxygenOS, but the touchscreen is completely unresponsive in LineageOS (and LineageOS Recovery)** — you do **not** have to abandon LineageOS or wipe your phone back to stock OxygenOS.

This repository documents the exact hardware/protocol mismatch we reverse-engineered on a live replacement panel, provides freestanding I2C diagnostic tools so you can identify which touch IC your replacement batch actually uses, and includes a clean Linux kernel patch (`LineageOS/android_kernel_oneplus_sm8350`) tested in-place on **LineageOS 22.2 (Android 15)** through **LineageOS 24.0 (Android 17)** with **zero data wipe**.

---

## TL;DR — Why Touch Fails on LineageOS (While Passing Self-Tests!)

Many aftermarket OnePlus 9 OLED assemblies repurpose a surplus **Samsung `S6SY771` (`SM-N981` Galaxy Note 20 1080×2400 AMOLED)** touch controller on I2C bus `9-0048` (reporting firmware `0xbd550121`) instead of the factory OnePlus 9 `S6SY792` 8-byte firmware:

1. **The driver binds and even passes `baseline_test`:**
   `/sys/bus/i2c/devices/9-0048` binds to `sec-s6sy792`, fires hardware interrupts on `msmgpio 23` (`touch-00`), and `/proc/touchpanel/baseline_test` reports `0 error(s). All test passed.`
2. **Packet size & coordinate encoding changed from 8 bytes (`1×`) to 9 bytes (`5×`):**
   - **Stock LineageOS `sec_drivers_s6sy792.c`** (imported from OnePlus's old OxygenOS 11 `5.4` kernel drop) reads **8-byte** coordinate packets (`SEC_EVENT_BUFF_SIZE = 8`) with 12-bit packed coordinates in bytes `1..3` (`0..1079` × `0..2399`) and reads `left_event_cnt = byte[7] & 0x3F`.
   - **The replacement screen** emits **9-byte** high-resolution coordinate packets (`5400 × 12000`, exact `5×` display scale):

     | Byte(s) | Factory 8-Byte `S6SY792` | Aftermarket 9-Byte `5×` (`S6SY771` / `N981`) |
     | --- | --- | --- |
     | `0` | `eid:2 \| tid:4 \| tchsta:2` | `eid:2 \| tid:4 \| tchsta:2` (`0x44` press, `0x84` move, `0xc4` release) |
     | `1..3` | 12-bit X + 12-bit Y (3 bytes) | — |
     | `1..2` | — | **16-bit little-endian X** (`0..5399` → `x_px = raw_x / 5`) |
     | `3..4` | — | **16-bit little-endian Y** (`0..11999` → `y_px = raw_y / 5`) |
     | `5` (was `4`) | `major` | `major` (`0x09`) |
     | `6` (was `5`) | `minor` | `minor` (`0x34`) |
     | `7` (was `6`) | `z:6 \| ttype_3_2:2` | `z:6 \| ttype_3_2:2` (**`0x60`** while pressed!) |
     | `8` (was `7`) | `left_event:6 \| ttype_1_0:2` | `left_event:6 \| ttype_1_0:2` (`0x80` = 0 left, `0x81` = 1 left) |

3. **The smoking gun in `dmesg`:**
   Because expanding X/Y from 3 bytes to 4 bytes shifts every trailing field right by `+1` byte, `byte[7]` holds `0x60` during every press/move. LineageOS's 8-byte driver masks `0x60 & 0x3F = 32`, compares `32 > 31` (`MAX_EVENT_COUNT - 1`), logs:
   ```text
   [TP]sec-s6sy792: sec_trigger_reason: event buffer overflow, do clear the buffer
   [TP]touchpanel: unknown irq trigger reason
   ```
   sends `SEC_CMD_CLEAR_EVENT_STACK` (`0x62`), and **throws every single touch packet away**!

*(Stock OxygenOS 13/14 includes updated multi-vendor/high-resolution Oplus touch modules, which is why the same screen works out of the box on stock OxygenOS.)*

### Bonus Gotcha: The 32 °C (`0xBE`) Spontaneous Freeze Bug (Fixed in These Patches!)
The OnePlus `oplus_touchscreen_v2` driver polls the phone's skin thermistor every 10 seconds and writes the integer temperature (°C) to OPLUS-proprietary register `0xBE` (`SEC_CMD_NORMAL_TEMPERATURE`).

On the repurposed Samsung `S6SY771`, **`0xBE` is NOT a temperature register**:
- At `25–31 °C` (`0x19`–`0x1F`, bit 5 = `0`), touch works normally.
- The exact moment the phone warms to **`32 °C` (`0x20`, bit 5 = `1`)** — e.g., after a few minutes of web browsing — writing `0x20` to `0xBE` **flips the `S6SY771` out of 9-byte high-res mode back into 8-byte legacy coordinate format**!
- Fed into the 9-byte decoder, every touch anywhere on the glass clamps to the extreme right bezel edge (`X=1079, Y≈530, Z=1`), making the touchscreen appear completely frozen until locking/unlocking toggles the hardware reset pin.

Both patches in [`patches/`](patches/) skip writing OPLUS-only registers (`0xBE` temperature, `0x45` game mode / whitelist, `0x4A` headset mode) on the `S6SY771` panel and also accept `status_data_1 == 0x10` on `SEC_ACK_BOOT_COMPLETE` watchdog resets.

---

## Bonus Catch-22: Authorizing USB Debugging Without a USB-C Hub

If your touchscreen is dead and your PC isn't authorized for USB ADB yet, you normally can't plug in a USB-OTG mouse and a USB cable to your PC at the same time:

1. Plug a **USB mouse** into the phone via a simple USB-C OTG adapter (disconnected from the PC).
2. Connect to your local Wi-Fi, then open **Settings → System → Developer options** (*Entwickleroptionen*).
3. Enable **Rooted debugging** (optional, very helpful) and toggle **Wireless debugging** (*Kabelloses Debugging*) **ON**.
4. **Click directly on the words *"Wireless debugging"*** (left of the vertical divider line — clicking the switch alone doesn't open the submenu!) and click **"Pair device with pairing code"**.
5. From your Linux PC on the same LAN:
   ```bash
   adb pair <PHONE_IP>:<PAIR_PORT> <6_DIGIT_CODE>
   # Find the main wireless debugging port shown on the previous screen (or via `avahi-browse -rt _adb-tls-connect._tcp`):
   adb connect <PHONE_IP>:<CONNECT_PORT>
   ```
   Pairing over Wireless Debugging automatically writes your PC's `~/.android/adbkey.pub` into `/data/misc/adb/adb_keys` — unplug the mouse, plug the USB cable into your PC, and **USB ADB is now permanently authorized!**

---

## Step 1: Check Which Controller Your Replacement Screen Has

> **The Shenzhen Panel Lottery:** Aftermarket screen refurbishers swap surplus panel batches frequently. Before compiling, take 30 seconds over `adb root` to confirm whether your panel uses this `S6SY771` 9-byte `5×` protocol or a different IC!

### Quick `dmesg` check (no tools needed)
```bash
adb root
adb shell '
  echo "Bound I2C touch driver:"
  for d in /sys/bus/i2c/devices/9-*; do
    echo "  $d -> $(cat $d/name 2>/dev/null) (driver: $(basename "$(readlink $d/driver 2>/dev/null)" 2>/dev/null))"
  done
  cat /proc/touchpanel/debug_info/main_register 2>/dev/null
  echo 2 > /proc/touchpanel/debug_level
'
```
Now wake the screen, swipe your finger across the glass, and run:
```bash
adb shell '
  echo 0 > /proc/touchpanel/debug_level
  dmesg | grep -E "first event:|event buffer overflow" | tail -n 20
'
```
- **If you see `first event: 0x44, ..., 0x09, 0x34, 0x60` followed by `sec_trigger_reason: event buffer overflow`:**
  You have the exact 9-byte high-resolution Samsung controller! Proceed to **Step 2** (or run `tools/i2c_probe.c` + `tools/tp_cap16.c` below if you want to double-check whether your panel uses `5×` or another multiplier).
- **If `9-0048` has no driver bound, check `9-0038` (`focaltech,fts_ts`) or `9-0049` (`st,fts`):**
  Note that LineageOS's default `sm8350` kernel config disables `# CONFIG_TOUCHPANEL_FOCAL is not set` and `# CONFIG_TOUCHPANEL_ST is not set` — if `tools/i2c_probe.c` gets a response at `0x38` (`focaltech@38`) or `0x49` (`st_fts@49`) instead of `0x48`, enabling the corresponding driver in `.config` is your path forward.

### Optional: Probe I2C Panel ID & Measure Exact X/Y Multiplier (`tools/`)
Both tools in [`tools/`](tools/) are tiny freestanding ARM64 C programs (`-nostdlib`, zero NDK/sysroot needed — compiles with standard Linux `clang` + `ld.lld`):

```bash
clang --target=aarch64-linux-gnu -O2 -nostdlib -fno-stack-protector -static -fuse-ld=lld -o i2c_probe tools/i2c_probe.c
clang --target=aarch64-linux-gnu -O2 -nostdlib -fno-stack-protector -static -fuse-ld=lld -o tp_cap16  tools/tp_cap16.c

adb push i2c_probe tp_cap16 /data/local/tmp/
adb shell "chmod 755 /data/local/tmp/i2c_probe /data/local/tmp/tp_cap16 && input keyevent KEYCODE_WAKEUP && sleep 0.3 && /data/local/tmp/i2c_probe"
```
On the `S6SY771` (`SM-N981`) replacement panel, register `0x22` returns `53 45 37 71 ...` (`"SE7q"`) and register `0x23` (`PANEL_INFO`) returns `10 00 10 00 04 38 09 60 ... 4e 39 38 31` (`1080×2400`, `"N981"`).

To verify the coordinate multiplier (`5×` = `5400 × 12000`), temporarily pause the kernel touch IRQ (`echo 0 > /proc/touchpanel/irq_depth`), run `/data/local/tmp/tp_cap16` while tracing all 4 edges of the screen, and re-enable the IRQ (`echo 1 > /proc/touchpanel/irq_depth`). If `max_x / 1080 ≈ 5.0` and `max_y / 2400 ≈ 5.0`, `SEC_HIGHRES_SCALE = 5` in [`patches/s6sy792_9byte_5x_highres.patch`](patches/s6sy792_9byte_5x_highres.patch) is exact.

---

## Step 2: Build a Patched `boot.img` (Zero Data Wipe, Full Module ABI Match)

> **Critical ABI Detail (`CONFIG_MODVERSIONS=y`):** On `lemonade`, display (`msm_drm.ko`), Wi-Fi (`qca_cld3_wlan.ko`), camera (`camera.ko`), and audio (`q6_dlkm.ko`) live in `/vendor_dlkm/lib/modules/`. To replace **only** the kernel `Image` inside `boot.img` without rebuilding `/vendor_dlkm` or wiping `/data`:
> 1. Checkout the **exact git commit** (`-g<12-hex-sha>`) embedded in your target LineageOS build's `boot.img`,
> 2. Build with the **exact AOSP prebuilt Clang revision** (`based on rXXXXXX`) shown in its `Linux version` banner, and
> 3. Write `-g<12-hex-sha>` into `.scmversion` in the kernel source root so `scripts/setlocalversion` does **not** append `-dirty` to `vermagic`!

### 1. Extract metadata & `.config` from your target LineageOS `boot.img`
Pull `boot` from your running slot (`adb pull /dev/block/by-name/boot_b boot_stock.img` or extract `boot.img` from your LineageOS OTA `payload.bin`), then inspect it:

```bash
mkdir -p work/boot_unpacked
unpack_bootimg --boot_img boot_stock.img --out work/boot_unpacked --format=mkbootimg > work/mkbootimg_args.txt
strings work/boot_unpacked/kernel | grep "Linux version 5.4"
avbtool info_image --image boot_stock.img > work/avb_info.txt
cat work/avb_info.txt
```
Example banner from `lineage-24.0-20261221-nightly-lemonade`:
```text
Linux version 5.4.302-qgki-g4668966ca731 ... Android (..., based on r596125) clang version 22.0.2 ...
```
Here:
- **Kernel commit** = `4668966ca731` (from `LineageOS/android_kernel_oneplus_sm8350`)
- **AOSP Clang** = `clang-r596125` (from `android.googlesource.com/platform/prebuilts/clang/host/linux-x86`, e.g. under tag `android-17.0.0_r1` for `lineage-24.0` or `main` for `clang-r536225` on `lineage-22.2`)

### 2. Fetch kernel commit, toolchain, and apply the patch
```bash
# 1. Fetch exact kernel commit
mkdir -p kernel && cd kernel && git init
git remote add origin https://github.com/LineageOS/android_kernel_oneplus_sm8350.git
git fetch --depth 50 origin lineage-24.0   # or lineage-22.2 / specific full SHA
git checkout 4668966ca731

# 2. Lock exact vermagic (prevents -dirty suffix so /vendor_dlkm/*.ko load cleanly!)
echo "-g4668966ca731" > .scmversion

# 3. Apply the universal runtime auto-detecting patch (supports BOTH OEM S6SY792 8-byte
#    and aftermarket S6SY771 9-byte 5x screens in a single kernel binary!):
git apply /path/to/patches/s6sy792_autodetect_9byte_5x.patch
# (Or use patches/s6sy792_9byte_5x_highres.patch for the minimal 9-byte-only variant)

# (Optional, if your Linux host uses OpenSSL 3.x built with OPENSSL_NO_ENGINE:)
git apply /path/to/patches/host_openssl3_no_engine.patch
cd ..

# 4. Extract exact embedded .config from stock kernel Image
mkdir -p out
./kernel/scripts/extract-ikconfig work/boot_unpacked/kernel > out/.config

# 5. Download matching AOSP prebuilt Clang (example for r596125 on Android 17 / LOS 24.0)
mkdir -p clang-r596125
curl -fL "https://android.googlesource.com/platform/prebuilts/clang/host/linux-x86/+archive/refs/tags/android-17.0.0_r1/clang-r596125.tar.gz" \
  | tar -xz -C clang-r596125
```

### 3. Compile `Image` and repack `boot_patched.img`
```bash
PATH="$PWD/clang-r596125/bin:$PATH" \
HOSTCFLAGS="-DOPENSSL_NO_ENGINE" \
make -C kernel O="$PWD/out" ARCH=arm64 LLVM=1 LLVM_IAS=1 olddefconfig

# Verify exact vermagic match BEFORE building:
PATH="$PWD/clang-r596125/bin:$PATH" \
make -s -C kernel O="$PWD/out" ARCH=arm64 LLVM=1 LLVM_IAS=1 kernelrelease
# Must print: 5.4.302-qgki-g4668966ca731 (matching strings on stock kernel!)

PATH="$PWD/clang-r596125/bin:$PATH" \
HOSTCFLAGS="-DOPENSSL_NO_ENGINE" \
make -j"$(nproc)" -C kernel O="$PWD/out" ARCH=arm64 LLVM=1 LLVM_IAS=1 Image

# Repack boot_patched.img using the exact os_version / os_patch_level from work/mkbootimg_args.txt:
mkbootimg \
  --header_version 3 \
  --os_version 17.0.0 \
  --os_patch_level 2026-12 \
  --kernel out/arch/arm64/boot/Image \
  --ramdisk work/boot_unpacked/ramdisk \
  --cmdline '' \
  -o boot_patched.img

# Re-add AVB hash footer matching work/avb_info.txt:
avbtool add_hash_footer \
  --image boot_patched.img \
  --partition_name boot \
  --partition_size 201326592 \
  --rollback_index 1796083200 \
  --prop com.android.build.boot.os_version:17 \
  --prop com.android.build.boot.fingerprint:OnePlus/lineage_lemonade/lemonade:17/CP2A.260605.016/4773117be9:userdebug/release-keys \
  --prop com.android.build.boot.security_patch:2025-04-01
```

---

## Step 3: Non-Destructive RAM Test & Permanent Flash

1. **Test in RAM first (touches zero flash partitions!):**
   ```bash
   adb reboot bootloader
   fastboot boot boot_patched.img
   ```
   Wait for Android to boot, verify Wi-Fi/display/audio work (`adb shell lsmod`), and test single-finger edges/corners + two-finger pinch-to-zoom.
2. **Flash permanently to your active `boot` slot:**
   ```bash
   fastboot flash boot boot_patched.img
   fastboot reboot
   ```
   *(Bonus: On `lemonade`, LineageOS Recovery lives inside `boot.img`, so flashing `boot_patched.img` fixes touch inside LineageOS Recovery too!)*

### Note on OTA Updates & Major LineageOS Upgrades
- **Disable automatic OTA updates** so an unattended LineageOS update doesn't overwrite `boot` with an unpatched kernel:
  ```bash
  adb shell pm disable-user --user 0 org.lineageos.updater
  # Re-enable anytime with: adb shell pm enable org.lineageos.updater
  ```
- **When manually sideloading a LineageOS update (including major upgrades + MindTheGapps):**
  1. `adb sideload lineage-*.zip` (installs onto the inactive A/B slot).
  2. Reboot from Recovery to Bootloader, `fastboot flash boot_<new_slot> boot_patched.img`, and `fastboot reboot recovery` (now Recovery on the new slot has working touch!).
  3. If using GApps, tap **Apply update → Apply from ADB** on the touchscreen, `adb sideload MindTheGapps-*.zip`, and tap **Reboot system now**.
- **Banking / RASP Apps Tip:** Remember to toggle **Developer options** (*Entwickleroptionen*) **OFF** once finished — several banking security SDKs throw generic startup errors while USB/Rooted debugging or Developer options remain active.

---

## Available Patches (`patches/`)

| Patch | Description |
| --- | --- |
| [`patches/s6sy792_autodetect_9byte_5x.patch`](patches/s6sy792_autodetect_9byte_5x.patch) | **Universal / Upstream-ready (Recommended):** Reads `SEC_READ_DEVICE_ID` (`0x22`) and `SEC_READ_ID` (`0x52`) in `sec_get_chip_info()` at probe time. Automatically enables 9-byte `5×` (`5400×12000 → 1080×2400`) mode, skips incompatible OPLUS-only register writes (`0xBE` temperature, `0x45`, `0x4A`), and handles `0x10` watchdog boot-complete events when an `S6SY771` (`"SE7q"` / `0x37 0x71`) panel is detected — while keeping the original 8-byte `1×` code path completely intact for factory OEM `S6SY792` panels. |
| [`patches/s6sy792_9byte_5x_highres.patch`](patches/s6sy792_9byte_5x_highres.patch) | **Minimal 9-byte `5×` patch:** Unconditionally switches `sec_drivers_s6sy792` to the 9-byte `5×` coordinate format and skips the incompatible OPLUS-only register writes (`0xBE`, `0x45`, `0x4A`). |
| [`patches/host_openssl3_no_engine.patch`](patches/host_openssl3_no_engine.patch) | **Host build helper fix:** Guards deprecated PKCS#11 `ENGINE_*` calls in `scripts/extract-cert.c` and `scripts/sign-file.c` when compiling `5.4` kernels on modern Linux distributions whose OpenSSL 3.x disables `ENGINE`. |

---

## Credits

Hardware testbench, live calibration, and repair by [@guelz](https://github.com/guelz); live I2C reverse-engineering, freestanding ARM64 diagnostic tools, and Linux kernel driver patches by **Antigravity** (Google DeepMind) — rescuing an upgraded OnePlus 9 on LineageOS 24.0 without wiping `/data` or breaking a single Swiss banking activation.

---

## License

Kernel patches in [`patches/`](patches/) and diagnostic utilities in [`tools/`](tools/) are released under **GPL-2.0-only**, matching the Linux kernel and `oplus_touchscreen_v2` driver license.
