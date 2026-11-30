// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// AT-D878UVII GPS: the module on USART2 (PA2 TX, PA3 RX), 9600 8N1, through the platform's GPS driver (gps_uart/).
// The module's supply is unverified (TODO: the BHT daughter board carries the GPS power); until it is, the module is
// left powered (power = NULL), which is fine for bring-up but not for battery life.
#include "config.h"
#include "d878uvii.h"
#include "pins.h"
#include "gps_uart/gps_uart.h"

#if CONFIG_GPS	// off: the driver and its interrupt handler are left out, and the radio has no GPS

#define PORT_OF(p)		PORT_OF_(p)
#define PORT_OF_(port, mask)	port
#define MASK_OF(p)		MASK_OF_(p)
#define MASK_OF_(port, mask)	mask

#if CONFIG_GPS_SKY
#define PCAS03	"PCAS03,1,0,1,1,1,0,0,0\n"
#else
#define PCAS03	"PCAS03,1,0,0,0,1,0,0,0\n"
#endif
static const gps_setup_t setup[] = {
	{ "$??TXT", "PCAS02,1000\n" PCAS03 "PCAS04,1\n" },
};

void d878uvii_gps_power(bool on)
{
	// TODO: the GPS/BT power rail (PE9 on the family map); unverified, so the module is left on.
	(void)on;
}

static const mcu_gps_cfg_t gps = {
	.uart = MCU_USART2, .irq = MCU_USART2_IRQn,
	.rx_port = PORT_OF(PIN_GPS_RX), .rx_pin = MASK_OF(PIN_GPS_RX),
	.baud = 9600,
	.listen_ms = 8000,
	.power = d878uvii_gps_power,
	.tx_port = PORT_OF(PIN_GPS_TX), .tx_pin = MASK_OF(PIN_GPS_TX),
	.setup_n = sizeof setup / sizeof setup[0], .setup = setup,
};

void MCU_USART2_HANDLER(void)
{
	mcu_gps_irq();
}

void d878uvii_gps_init(void)
{
	mcu_gps_init(&gps);
}
#endif
