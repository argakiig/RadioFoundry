// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
#ifndef RX_AUDIO_D878UVII_H
#define RX_AUDIO_D878UVII_H

#include <stdbool.h>
#include <stdint.h>

#define D878_RX_GAIN_MAX 0x0026u
#define D878_RX_MODE_NARROW 0x06u
#define D878_RX_MODE_WIDE 0x0Eu

static inline uint8_t d878_rx_mode(bool wide)
{
	// The IF filter tracks channel spacing. Keep the tested baseband filter and emphasis.
	return wide ? D878_RX_MODE_WIDE : D878_RX_MODE_NARROW;
}

static inline uint16_t d878_rx_gain(unsigned percent)
{
	if (percent == 0)
		return 0;
	if (percent >= 100)
		return D878_RX_GAIN_MAX;
	uint16_t gain = (uint16_t)((percent * D878_RX_GAIN_MAX + 50u) / 100u);
	return gain == 0 ? 1u : gain;
}

static inline void d878_speaker_gate_write(bool requested, bool volume_nonzero, void (*pa7)(bool), void (*pe0)(bool))
{
	if (requested && volume_nonzero) {
		pe0(true);
		pa7(true);
	} else {
		pa7(false);
		pe0(false);
	}
}

#endif
