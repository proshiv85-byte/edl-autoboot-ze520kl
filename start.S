/*
 * Minimal ARM32 entry for the auto-EDL payload.
 *
 * aboot decompresses the gzip kernel to 0x80008000 and jumps here.
 * We do not need MMU, caches, exceptions, or a heap.
 */

.syntax unified
.arch armv7-a
.arm

.section .text.boot, "ax", %progbits
.global _start
_start:
	b	reset
	b	hang
	b	hang
	b	hang
	b	hang
	b	hang
	b	hang
	b	hang

reset:
	/* Interrupts are already disabled by aboot. */

	/* Disable MMU, D-cache and I-cache. */
	mrc	p15, 0, r0, c1, c0, 0
	bic	r0, r0, #(1 << 0)	/* MMU */
	bic	r0, r0, #(1 << 2)	/* D-cache */
	bic	r0, r0, #(1 << 12)	/* I-cache */
	mcr	p15, 0, r0, c1, c0, 0
	dsb
	isb

	ldr	sp, =__stack_top
	bl	main

hang:
	wfi
	b	hang
