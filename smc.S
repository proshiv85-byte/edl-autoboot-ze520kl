/*
 * Minimal SMC trampoline.
 *
 * ARM SMC convention used by the Qualcomm monitor:
 *   r0 = command/status, r1..r3 = arguments/returns, r4..r6 = zero.
 * The monitor may return r0 == 1 ("busy"), so retry.
 */

.syntax unified
.arch armv7-a
.arch_extension sec
.arm

.section .text, "ax", %progbits
.global smc_call
.type smc_call, %function
smc_call:
	stmfd	sp!, {r4-r6, lr}
	mov	r4, #0
	mov	r5, #0
	mov	r6, #0
1:
	smc	#0
	cmp	r0, #1
	beq	1b
	ldmfd	sp!, {r4-r6, pc}
.size smc_call, . - smc_call
