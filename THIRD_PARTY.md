# Third-party components

## mkbootimg

`mkbootimg` is a vendored copy of the boot-image packer from the Qualcomm /
Code Aurora Little Kernel sources.

- Copyright (c) 2013, The Linux Foundation. All rights reserved.
- License: BSD-3-Clause
- The full license text is preserved in the header of the `mkbootimg` file.

It is used only at build time (by `build.sh`) to package the payload into an
Android boot image. It is not part of the payload that runs on the device.

Everything else in this repository (`payload.c`, `start.S`, `smc.S`, `link.ld`,
`build.sh`, `dt.img`, and the documentation) is original work under the terms in
`LICENSE`.
