#!/bin/sh
set -eu
cd "$(dirname "$0")"

# Use explicit ARM names; this environment exports CC/LD for the Android NDK.
CC=${ARM_CC:-arm-none-eabi-gcc}
LD=${ARM_LD:-arm-none-eabi-ld}
OBJCOPY=${ARM_OBJCOPY:-arm-none-eabi-objcopy}
MKBOOTIMG=${MKBOOTIMG:-./mkbootimg}
DTB_IMG=${DTB_IMG:-./dt.img}

CFLAGS="-march=armv7-a -marm -mfloat-abi=soft -O2 -ffreestanding \
	-fno-builtin -fno-stack-protector -nostdlib -Wall"

rm -f start.o smc.o payload.o payload.elf payload.bin payload.gz edl-autoboot.img

$CC $CFLAGS -c start.S -o start.o
$CC $CFLAGS -c smc.S -o smc.o
$CC $CFLAGS -c payload.c -o payload.o

$LD -T link.ld -nostdlib -o payload.elf start.o smc.o payload.o
$OBJCOPY -O binary payload.elf payload.bin

gzip -9 -n -c payload.bin > payload.gz

python3 "$MKBOOTIMG" \
	--kernel=payload.gz \
	--ramdisk=/dev/null \
	--dt="$DTB_IMG" \
	--base=0x80000000 \
	--pagesize=2048 \
	--cmdline="" \
	--output=edl-autoboot.img

# Same trailer lk2nd uses; harmless if aboot ignores it.
printf 'SEANDROIDENFORCE' >> edl-autoboot.img

ls -l payload.bin payload.gz edl-autoboot.img
sha256sum edl-autoboot.img
