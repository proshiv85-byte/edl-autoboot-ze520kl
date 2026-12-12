/*
 * Auto-EDL payload for MSM8953 / ASUS ZE520KL.
 *
 * Runs from RAM after `fastboot boot`.
 *
 *   1. SCM IO write: TCSR_BOOT_MISC_DETECT low nibble = 1
 *   2. Verify the readback
 *   3. PMIC warm reset on PM8953 + PMI8950
 *
 * Direct EL1 writes to TCSR fault on this device; SCM is required.
 */

typedef unsigned int u32;

#define readl(a)	(*(volatile u32 *)(a))
#define writel(v, a)	(*(volatile u32 *)(a) = (v))

#define TCSR_BOOT_MISC_DETECT	0x0193D100u
#define MPM2_MPM_PS_HOLD	0x004AB000u

/* SCM */
#define SIP_SVC_CALLS		0x02000000u
#define SCM_ATOMIC_BIT		0x80000000u
#define SCM_SVC_IO		0x05u
#define SCM_IO_WRITE		0x02u
#define SCM_SVC_BOOT		0x01u
#define SCM_DLOAD_CMD		0x10u

/* SPMI / PMIC arbiter (V2) */
#define SPMI_BASE		0x02000000u
#define PMIC_ARB_CORE		0x0200F000u
#define PMIC_ARB_CORE_REG_BASE	(SPMI_BASE + 0x00400000u)
#define PMIC_ARB_REG_CHLN(n)	(PMIC_ARB_CORE + 0x800u + 4u * (n))
#define PMIC_ARB_CHNLn_CMD0(ch)	(PMIC_ARB_CORE_REG_BASE + (ch) * 0x8000u)
#define PMIC_ARB_CHNLn_CONFIG(ch) \
	(PMIC_ARB_CORE_REG_BASE + 0x4u + (ch) * 0x8000u)
#define PMIC_ARB_CHNLn_STATUS(ch) \
	(PMIC_ARB_CORE_REG_BASE + 0x8u + (ch) * 0x8000u)
#define PMIC_ARB_CHNLn_WDATA(ch, n) \
	(PMIC_ARB_CORE_REG_BASE + 0x10u + (ch) * 0x8000u + (n) * 4u)

/* PON registers (peripheral 8) */
#define PON_PS_HOLD_RESET_CTL	0x5Au
#define PON_PS_HOLD_RESET_CTL2	0x5Bu
#define PMIC_WD_RESET_S2_CTL2	0x57u
#define PON_PSHOLD_WARM_RESET	0x01u
#define S2_RESET_EN		0x80u

/* PM8953 is slave 0, PMI8950 is slave 2. */
#define PRI_PMIC_SLAVE		0u
#define SEC_PMIC_SLAVE		2u
#define PON_PERIPH		0x08u

extern u32 smc_call(u32 a0, u32 a1, u32 a2, u32 a3);

static u32
scm_io_write(u32 addr, u32 val)
{
	u32 cmd = SIP_SVC_CALLS | ((SCM_SVC_IO << 8) | SCM_IO_WRITE);
	u32 status;

	cmd |= SCM_ATOMIC_BIT;
	do {
		status = smc_call(cmd, 2, addr, val);
	} while (status == 1);

	return status;
}

static u32
scm_dload(void)
{
	u32 cmd = SIP_SVC_CALLS | ((SCM_SVC_BOOT << 8) | SCM_DLOAD_CMD);

	return smc_call(cmd, 2, 1, 0);
}

static u32
spmi_channel(u32 slave, u32 periph)
{
	u32 i;

	for (i = 0; i < 256; i++) {
		u32 v = readl(PMIC_ARB_REG_CHLN(i));

		if ((((v >> 16) & 0xF) == slave) &&
		    (((v >> 8) & 0xFF) == periph))
			return i;
	}

	return 0xFFFFFFFFu;
}

static int
spmi_write(u32 slave, u32 periph, u32 offset, u32 value)
{
	u32 ch = spmi_channel(slave, periph);
	u32 status = 0;
	u32 i;

	if (ch == 0xFFFFFFFFu)
		return -1;

	writel(0, PMIC_ARB_CHNLn_CONFIG(ch));
	writel(value, PMIC_ARB_CHNLn_WDATA(ch, 0));

	/* opcode 0, priority 0, byte count 0, offset in bits 4..11 */
	writel(offset << 4, PMIC_ARB_CHNLn_CMD0(ch));

	for (i = 0; i < 1000000u; i++) {
		status = readl(PMIC_ARB_CHNLn_STATUS(ch));
		if (status)
			break;
	}

	return (status == 1) ? 0 : -1;
}

static void
delay_300us(void)
{
	volatile u32 i;

	for (i = 0; i < 1000000u; i++)
		asm volatile("nop");
}

static int
pmic_warm_reset(void)
{
	int rc = 0;

	/* Clear the PMIC watchdog and disable PS_HOLD reset first. */
	rc |= spmi_write(PRI_PMIC_SLAVE, PON_PERIPH,
			 PMIC_WD_RESET_S2_CTL2, 0x00);
	rc |= spmi_write(PRI_PMIC_SLAVE, PON_PERIPH,
			 PON_PS_HOLD_RESET_CTL2, 0x00);
	rc |= spmi_write(SEC_PMIC_SLAVE, PON_PERIPH,
			 PON_PS_HOLD_RESET_CTL2, 0x00);

	delay_300us();

	/* Select warm reset on both PMICs. */
	rc |= spmi_write(PRI_PMIC_SLAVE, PON_PERIPH,
			 PON_PS_HOLD_RESET_CTL, PON_PSHOLD_WARM_RESET);
	rc |= spmi_write(SEC_PMIC_SLAVE, PON_PERIPH,
			 PON_PS_HOLD_RESET_CTL, PON_PSHOLD_WARM_RESET);

	/* Enable PS_HOLD reset. */
	rc |= spmi_write(PRI_PMIC_SLAVE, PON_PERIPH,
			 PON_PS_HOLD_RESET_CTL2, S2_RESET_EN);
	rc |= spmi_write(SEC_PMIC_SLAVE, PON_PERIPH,
			 PON_PS_HOLD_RESET_CTL2, S2_RESET_EN);

	if (rc)
		return rc;

	writel(0, MPM2_MPM_PS_HOLD);

	return 0;
}

int
main(void)
{
	u32 status;
	u32 tcsr;

	status = scm_io_write(TCSR_BOOT_MISC_DETECT, 1);
	tcsr = readl(TCSR_BOOT_MISC_DETECT);

	/* Fallback if the IO service did not take it. */
	if ((status != 0) || ((tcsr & 0xF) != 1)) {
		scm_dload();
		tcsr = readl(TCSR_BOOT_MISC_DETECT);
	}

	/*
	 * Only reset if TCSR really says "forced USB boot".  Otherwise
	 * stay here; a power cycle always recovers, and we avoid silently
	 * doing a normal reboot that looks like success.
	 */
	if ((tcsr & 0xF) != 1)
		goto hang;

	if (pmic_warm_reset() != 0) {
		/*
		 * PMIC setup failed.  PSCI SYSTEM_RESET is a safe fallback
		 * for recovery, but it may not preserve TCSR.
		 */
		smc_call(0x84000009u, 0, 0, 0);
	}

hang:
	for (;;)
		asm volatile("wfi");
}
