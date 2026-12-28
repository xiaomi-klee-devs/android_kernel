// SPDX-License-Identifier: GPL-2.0
/*
 * Seed the random pool from the random number service of the firmware.
 *
 * On these phones neither the CPU nor the bootloader gives the kernel a seed, and
 * /init blocks for three to four seconds until enough timer jitter is collected.
 * The sec-rng module reads a hardware generator through the firmware, but it is
 * only loaded after that wait. Ask the same service once before /init runs.
 */
#include <linux/arm-smccc.h>
#include <linux/init.h>
#include <linux/minmax.h>
#include <linux/of.h>
#include <linux/random.h>
#include <linux/string.h>

#define SEC_RNG_MAGIC	0x74726e67
#define SEC_RNG_ROUNDS	8

static int __init sec_rng_early_init(void)
{
	struct device_node *np = of_find_compatible_node(NULL, NULL, "arm,sec-rng");
	u32 buf[SEC_RNG_ROUNDS][4];
	const char *method;
	u16 fid, quality;
	int i;

	if (!np)
		return 0;
	if (!of_device_is_available(np) ||
	    of_property_read_string(np, "methods", &method) || strcmp(method, "smc") ||
	    of_property_read_u16(np, "method-fid", &fid) ||
	    of_property_read_u16(np, "quality", &quality))
		goto out_put;

	for (i = 0; i < SEC_RNG_ROUNDS; i++) {
		struct arm_smccc_res res;

		arm_smccc_smc(ARM_SMCCC_CALL_VAL(ARM_SMCCC_FAST_CALL, ARM_SMCCC_SMC_64,
						 ARM_SMCCC_OWNER_SIP, fid),
			      SEC_RNG_MAGIC, 0, 0, 0, 0, 0, 0, &res);
		buf[i][0] = res.a0;
		buf[i][1] = res.a1;
		buf[i][2] = res.a2;
		buf[i][3] = res.a3;
		/* An error code or a stuck generator must not count as entropy. */
		if ((buf[i][0] == buf[i][1] && buf[i][2] == buf[i][3]) ||
		    (!buf[i][1] && !buf[i][2] && !buf[i][3]) ||
		    (i && !memcmp(buf[i], buf[i - 1], sizeof(buf[i])))) {
			pr_warn("sec-rng: no random data from the firmware\n");
			goto out_clear;
		}
	}

	quality = min_t(u16, quality, 1024);
	add_hwgenerator_randomness(buf, sizeof(buf), sizeof(buf) * 8 * quality / 1024, false);
	pr_info("sec-rng: seeded the random pool\n");

out_clear:
	memzero_explicit(buf, sizeof(buf));
out_put:
	of_node_put(np);
	return 0;
}
device_initcall(sec_rng_early_init);
