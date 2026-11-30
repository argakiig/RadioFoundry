// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// AT-D878UVII diagnostics page: a minimal set of the raw readings the bring-up needs (the baseband's boot result,
// the NAND ID and the battery). Expanded once the radio runs.
#include "d878uvii.h"
#include "config.h"
#include "pins.h"
#include "mcu_io.h"
#include <stdio.h>
#if CONFIG_DMR
#include "modem/sct/sct_host.h"
#endif

#if CONFIG_DIAG

bool d878uvii_diag_line(uint8_t i, char *buf, uint8_t len)
{
	if (len == 0) {
		return false;
	}
	switch (i) {
	case 0:
#if CONFIG_DMR
		snprintf(buf, len, "bb %u", d878uvii_modem_boot_result());
#else
		snprintf(buf, len, "fm only");
#endif
		return true;
	case 1:
		snprintf(buf, len, "nand %04x batt %u", d878uvii_nand_id(), d878uvii_power.battery_mv());
		return true;
#if CONFIG_DMR
	case 2: {
		uint32_t rx_config = d878uvii_modem_rx_config();
		snprintf(buf, len, "rxg %04x pa7 %u pe0 %u mode %02x voc %02x", (unsigned)(rx_config & UINT16_MAX),
		         (unsigned)mcu_pin_read(PIN_SPK_ENABLE), (unsigned)mcu_pin_read(PIN_SPK_ROUTE),
		         (unsigned)((rx_config >> 16) & UINT8_MAX), (unsigned)d878uvii_modem_vocoder());
		return true;
	}
#endif
#if CONFIG_BT_PTT
	case 3:
		d878uvii_bht_diag(buf, len);
		return true;
#endif
#if CONFIG_NAND_STORAGE && D878_NAND_AUDIT
	case 4:
		d878uvii_nand_audit(buf, len);
		return true;
#endif
	default:
		return false;
	}
}

void d878uvii_diag_reset(void)
{
}

#endif
