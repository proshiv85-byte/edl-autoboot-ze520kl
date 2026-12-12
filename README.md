# edl-autoboot

Put an **ASUS ZenFone 3 (ZE520KL / Z017D)** into Qualcomm **EDL mode (9008)**
from software.

You boot a tiny image over USB and the phone drops straight into EDL. Nothing is
flashed and nothing on your phone is changed. No opening the phone, no test
point, no soldering.

```sh
fastboot boot edl-autoboot.img
```

---

## What you need

- A **ZE520KL** with an **unlocked bootloader** (required, because `fastboot
  boot` only works when the bootloader is unlocked).
- `fastboot` installed on your PC (part of Android platform-tools).
- A USB cable and the **Qualcomm QDLoader 9008** USB driver on Windows
  (Linux/macOS need no driver).
- `edl-autoboot.img` (included in this repo, so no need to build it yourself).

## How to use it

1. Reboot your phone to the bootloader / fastboot screen and plug it into your
   PC. Check it's connected:

   ```sh
   fastboot devices
   ```

2. Boot the image:

   ```sh
   fastboot boot edl-autoboot.img
   ```

3. The screen goes **black**. That's expected. Within a second or two the phone
   reconnects to your PC in EDL mode.

## How to tell it worked

- **Windows:** Device Manager shows **"Qualcomm HS-USB QDLoader 9008."**
- **Linux:** `lsusb` lists `05c6:9008`.

That's it, you're in EDL. Now use whatever EDL tool you were planning to
(QFIL, edl.py, etc.).

## If it doesn't work

The phone just reboots normally? Nothing is damaged. Try again, and make sure
your bootloader is actually unlocked. To be safe, hold **Power for ~15-20
seconds** to force a normal reboot. **No partition is ever changed**, so you
can't brick anything with this.

## Important

- **Don't flash this image.** Only ever use `fastboot boot` (runs from RAM).
- Works **only** on the ZE520KL (MSM8953). Do not use it on the ZE552KL or any
  other phone.

---

## How it works (short version)

Normally `adb reboot edl` does nothing on this phone, because ASUS locked down
the usual way of requesting EDL. This payload reaches the same result through a
different, still-allowed path: it sets the chip's "boot into EDL" flag and then
does a controlled reboot so the phone comes back up in download mode.

**Want the full technical story?** The reasons the normal methods fail, the
exact TrustZone/register trick, and the boot-ROM analysis behind it are all in
**[WRITEUP.md](WRITEUP.md)**.

---

## Building from source (optional)

You don't need this unless you want to rebuild the image. Requirements:
`arm-none-eabi-gcc`, `arm-none-eabi-binutils`, `python3`, `gzip`.

```sh
./build.sh      # produces edl-autoboot.img
```

## License

MIT (see [LICENSE](LICENSE)). The vendored `mkbootimg` build tool is third-party
BSD-3-Clause; see [THIRD_PARTY.md](THIRD_PARTY.md).

## Credits

By the repository author, for their own device. Use at your own risk.
