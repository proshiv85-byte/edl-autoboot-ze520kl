# Software EDL on a locked, fused ASUS ZenFone 3 (ZE520KL / MSM8953)

How to force a secure-boot, fused ZenFone 3 into Qualcomm Emergency Download
mode (EDL, `05c6:9008`) entirely from software, with no test point and no
persistent changes, using a ~648-byte bare-metal payload booted from RAM.

This document explains why the obvious methods fail, the one TrustZone gap that
makes it work, and how to reproduce it.

---

## TL;DR

On this device every "normal" way into EDL is blocked:

- `adb reboot edl` / `fastboot oem reboot-edl`: the stock bootloader has no EDL
  command and routes download-mode through an SCM call TrustZone refuses.
- A direct EL1 write to the download-mode register (`TCSR_BOOT_MISC_DETECT`)
  **faults**: the register is XPU-protected against non-secure writes.
- The legacy IMEM dload cookie is writable but **ignored** by the MSM8953 PBL.

The crack: TrustZone refuses the dedicated **download-mode** SCM command
(`SCM_SVC_BOOT` / `SCM_DLOAD_CMD`) but still honors the generic **IO-write** SCM
primitive (`SCM_SVC_IO` / `SCM_IO_WRITE`), which can write the *same* register.
Set the register through that primitive, then perform a PMIC `PS_HOLD` warm
reset manually (so nothing re-touches the register on the way down), and the PBL
consumes the value and comes up in EDL.

```sh
fastboot boot edl-autoboot.img   # phone re-enumerates as 05c6:9008
```

Tested working on a retail ZE520KL (Z017D), bootloader unlocked, secure boot
enabled (`SB=Y`), running a custom ROM.

---

## Background: how "reboot to EDL" is supposed to work

On MSM8953, forced EDL is requested by writing a small value into a secure
register, `TCSR_BOOT_MISC_DETECT` (`0x0193D100`), and then warm-resetting. Very
early in boot the PBL/SBL reads that register; the low nibble value `1`
(`SCM_EDLOAD_MODE`) means "re-enter the PBL emergency downloader instead of
continuing the boot chain."

Because the register lives in a secure TCSR block, the non-secure bootloader is
not supposed to write it directly. Qualcomm's own code therefore sets it via
TrustZone:

```c
// Qualcomm LK, simplified
int scm_dload_mode(enum reboot_reason mode) {
    uint32_t dload_type = (mode == EMERGENCY_DLOAD) ? SCM_EDLOAD_MODE : SCM_DLOAD_MODE;
    if (is_scm_call_available(SCM_SVC_BOOT, SCM_DLOAD_CMD) > 0)
        ret = scm_call2_atomic(SCM_SVC_BOOT, SCM_DLOAD_CMD, dload_type, 0); // (A)
    else
        ret = scm_io_write(TCSR_BOOT_MISC_DETECT, dload_type);              // (B)
    ...
    return scm_disable_sdi();                                               // (C)
}
```

On this device, path (A) and/or (C) return failure, so the high-level helper
`set_download_mode()` returns non-zero and the caller aborts **without
resetting**. That is exactly what `adb reboot edl` hits: the phone just reboots
normally.

---

## What does not work (and why)

| Attempt | Result | Reason |
|---|---|---|
| `adb reboot edl`, stock `fastboot` | normal reboot | aboot has no EDL cmd; dload goes through the refused SCM path |
| lk2nd built-in reboot-to-EDL | drops to lk2nd fastboot | same `set_download_mode()` → SCM dload refusal |
| Direct `writel(1, 0x0193D100)` from EL1 | **data abort / reset** | register is XPU write-protected from non-secure world |
| Legacy IMEM dload cookie @ `IMEM_BASE+0x0` | no effect | MSM8953 PBL does not honor the old cookie mechanism |
| Erase bootloader to force PBL EDL | works but hard-bricks → needs test point | destructive; also lands in `900E` not `9008` |

Two empirical facts worth recording, because they shaped the solution:

1. **The TCSR download register is write-protected but read-open.** A plain
   `readl(0x0193D100)` from EL1 returns a value fine; a plain `writel(...)`
   faults. So non-secure code can *observe* the boot-misc register, it just
   cannot *set* it.
2. **TrustZone's refusal is command-specific, not register-specific.** The
   dedicated download-mode service is denied, but the generic register-write
   service is not.

---

## The method

### 1. Write the register via the generic IO-write SCM service

Instead of asking TrustZone to "enter download mode," ask it to "write this word
to this address." Same register, different (permitted) SCM service:

```c
// SMCCC SIP fast-call: SCM_SVC_IO (0x05), SCM_IO_WRITE (0x02)
#define SCM_IO_WRITE_FNID  (0x02000000u | (0x05u << 8) | 0x02u | 0x80000000u) // 0x82000502

static u32 scm_io_write(u32 addr, u32 val) {
    u32 status;
    do { status = smc_call(SCM_IO_WRITE_FNID, 2 /*nargs*/, addr, val); }
    while (status == 1 /* busy, retry */);
    return status;
}

scm_io_write(TCSR_BOOT_MISC_DETECT, 1);   // low nibble = SCM_EDLOAD_MODE
```

On this device `scm_io_write` returns `0` and a subsequent `readl` of the
register shows `0x00000001`. The write landed.

### 2. Warm-reset manually, without re-touching the register

This is the subtle part. The stock `reboot_device()` calls
`set_download_mode()` again on its way out, which re-enters the failing SCM
dload path and clears/clobbers the value we just set. So we must **not** use it.
Instead, drive the PMIC `PS_HOLD` warm reset directly over SPMI and then drop
`PS_HOLD`:

```
disable S2 reset (PON_PS_HOLD_RESET_CTL2 = 0) on PM8953 + PMI8950
set reset type  (PON_PS_HOLD_RESET_CTL  = 0x01 warm) on both
enable S2 reset (PON_PS_HOLD_RESET_CTL2 = 0x80) on both
writel(0, MPM2_MPM_PS_HOLD)      // PS_HOLD drops -> warm reset
```

A warm reset preserves the TCSR value; the PBL reads `1` on the way back up and
enumerates as `05c6:9008`.

> If the PMIC sequence fails for any reason, the payload falls back to PSCI
> `SYSTEM_RESET` (`0x84000009`). Note that a PSCI reset may be a cold reset that
> does **not** preserve the register, so EDL is not guaranteed on that path. It
> is purely a recovery convenience.

### 3. Deliver it as a RAM payload, not a flashed image

An unlocked bootloader will `fastboot boot` an unsigned RAM image even on a
secure-boot device, so the payload never has to be signed and never touches
flash. (ASUS aboot still requires a QCDT device-tree table in the boot image;
`dt.img` satisfies that; see `build.sh`.)

---

## Payload structure

| File | Purpose |
|---|---|
| `start.S` | ARM entry: disable MMU/caches, set stack, call `main` |
| `smc.S` | `smc #0` trampoline with busy-retry (`r0 == 1`) |
| `payload.c` | `scm_io_write` to TCSR, readback verify, SPMI/PMIC warm reset |
| `link.ld` | Links the payload at `0x80008000` (aboot's kernel load addr) |
| `build.sh` | Builds, gzips, and packages the Android boot image |
| `dt.img` | QCDT table required by ASUS aboot |

The control flow in `main()`:

```c
scm_io_write(TCSR_BOOT_MISC_DETECT, 1);
tcsr = readl(TCSR_BOOT_MISC_DETECT);        // reads are permitted
if (status != 0 || (tcsr & 0xF) != 1)       // fallback (dead on this unit, kept for portability)
    scm_dload();
if ((tcsr & 0xF) != 1) hang();              // refuse to reset unless EDL really latched
pmic_warm_reset();                          // never returns on success
```

The final guard matters: it refuses to reset unless the register actually reads
back as EDL, so a plain reboot can never masquerade as success.

---

## Register reference (MSM8953)

| Name | Address | Notes |
|---|---|---|
| `TCSR_BOOT_MISC_DETECT` | `0x0193D100` | download-mode register; low nibble `1` = EDL |
| `MPM2_MPM_PS_HOLD` | `0x004AB000` | write 0 to drop PS_HOLD |
| `SPMI_BASE` | `0x02000000` | PMIC arbiter (SPMI core v2) |
| `PMIC_ARB_CORE` | `0x0200F000` | channel table at `+0x800 + 4*n` |
| `PMIC_ARB_CORE_REG_BASE` | `0x02400000` | `SPMI_BASE + 0x400000`; channel stride `0x8000` |
| PM8953 / PMI8950 | slave `0` / slave `2` | PON peripheral `0x08` |
| `PON_PS_HOLD_RESET_CTL` / `_CTL2` | periph offs `0x5A` / `0x5B` | reset type / S2 enable |

SCM: SMCCC SIP base `0x02000000`, fast-call bit `0x80000000`.
`SCM_SVC_IO=0x05`, `SCM_IO_WRITE=0x02` → function id `0x82000502`, args
`(nargs=2, addr, val)`.

---

## Build & run

Requirements: `arm-none-eabi-gcc`, `arm-none-eabi-binutils`, `python3`, `gzip`.

```sh
./build.sh                       # produces edl-autoboot.img
fastboot boot edl-autoboot.img   # phone goes dark, re-enumerates as 05c6:9008
```

Verify on the host:

```sh
lsusb | grep 05c6:9008           # Linux
# or watch: sudo dmesg -w
```

**Do not flash this image.** It is only meant to be booted from RAM.

### Recovery

If it does not enter EDL, hold **Power** ~15-20 s. The phone reboots normally;
no partition was changed.

---

## Appendix: why unsigned bootloaders were never an option

A dump of this unit's PBL (boot ROM at `0x00100000`, pulled over 9008 with a
peek-capable firehose) confirms why the software-EDL route had to go *through*
TrustZone rather than *around* secure boot:

- The PBL verifies each stage in `pbl_auth` by computing SHA-256 over the root
  public key in the image's signed certificate chain and comparing it to an
  **OEM public-key hash fused into QFPROM** (SECURITY_CONTROL block at
  `0x000A0000`). The boot ROM reads those fuses in its first instructions after
  reset.
- That hash on this device is `cc3153a8…` (also reported in the Sahara
  device-info handshake: HWID `0x000460e100290021`, OEM_ID `0x0029` = ASUS).
- Because the hash is one-time-programmable silicon, there is no way to make the
  chain trust a different key. Unsigned `aboot`/`xbl`/`tz` images are rejected.

So the only viable software lever is the one above: use a *permitted* TrustZone
service to set a boot-config register the secure chain itself reads, with no
signature bypass required.

---

## Credits

Discovery, payload, and testing by the repository author. This document
describes the author's own work on their own device.
