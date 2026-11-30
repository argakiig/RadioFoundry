// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// AnyTone AT-D878UVII pin map. Each pin is a port and a bit mask.
//
// See docs/spec/hardware-d878uvii.md for the wiring and the tests on the closed handhelds.
#ifndef D878UVII_PINS_H
#define D878UVII_PINS_H

#include "mcu_io.h"

// LCD, 8080 8-bit parallel bus: data on PE7-PE14 (bit 0 on PE7), control on PB10-PB13, RD held high
#define LCD_DATA_PORT		GPIOE
#define LCD_DATA_SHIFT		7u
#define LCD_DATA_MASK		((uint16_t)(0xFFu << LCD_DATA_SHIFT))
#define PIN_LCD_RS		GPIOB, MCU_PIN(10)	// D/C: low = command, high = data
#define PIN_LCD_RESET		GPIOB, MCU_PIN(11)
#define PIN_LCD_CS		GPIOB, MCU_PIN(12)
#define PIN_LCD_WR		GPIOB, MCU_PIN(13)	// write strobe, active low
#define PIN_LCD_RD		GPIOE, MCU_PIN(15)	// read strobe, held high

// Keypad matrix: drive lines shared with the LCD data bus (PE7-PE14), sense inputs with pull-ups.
#define KEY_DRIVE_PORT		GPIOE
#define KEY_DRIVE_SHIFT		7u
#define PIN_KEY_SENSE0		GPIOA, MCU_PIN(10)
#define PIN_KEY_SENSE1		GPIOA, MCU_PIN(14)
#define PIN_KEY_SENSE2		GPIOE, MCU_PIN(1)
#define PIN_KEY_SENSE3		GPIOB, MCU_PIN(1)
#define PIN_KEY_SENSE4		GPIOB, MCU_PIN(2)
#define PIN_KEY_SENSE5		GPIOC, MCU_PIN(5)

// Channel encoder (quadrature, EXTI on both)
#define PIN_ENC_A		GPIOC, MCU_PIN(8)
#define PIN_ENC_B		GPIOC, MCU_PIN(9)

// AT1846S RF transceiver, 3-wire bus (8-bit address bit 7 = read, then 16-bit data, MSB first)
#define PIN_RF_SCLK		GPIOB, MCU_PIN(3)
#define PIN_RF_SDIO		GPIOB, MCU_PIN(4)	// bidirectional
#define PIN_RF_SEN		GPIOB, MCU_PIN(5)	// chip enable, active low

// SCT3258 host port interface (HPI), Intel mode: data PD8-PD15, strobes and handshake on PD2-PD6
#define HPI_DATA_PORT		GPIOD
#define HPI_DATA_SHIFT		8u
#define PIN_HPI_CS		GPIOD, MCU_PIN(2)	// HCSN, active low
#define PIN_HPI_WR		GPIOD, MCU_PIN(3)	// HWRN, active low
#define PIN_HPI_RD		GPIOD, MCU_PIN(4)	// HRDN, active low
#define PIN_HPI_HOBI		GPIOD, MCU_PIN(5)	// HOBIB, input: data waiting
#define PIN_HPI_RESET		GPIOD, MCU_PIN(6)	// RSTN, active low
#define PIN_SCT_ENABLE		GPIOA, MCU_PIN(8)	// the modem's supply, high = on
#define PIN_SCT_PC6		GPIOC, MCU_PIN(6)	// high in the reset sequence
#define PIN_SCT_PIO1		GPIOC, MCU_PIN(12)	// boot strap, low at reset (Intel mode)

// The baseband's 60 ms slot-timing output (PIO3), an EXTI input keying the PA per burst (inferred)
#define PIN_DMR_TX_BURST	GPIOD, MCU_PIN(0)

// SPI NAND, bit-banged: 1 Gbit Toshiba TC58CVG0S3HRAIG (V2); the 878UVII carries 2 Gbit
#define PIN_NAND_CS		GPIOB, MCU_PIN(8)
#define PIN_NAND_CLK		GPIOB, MCU_PIN(14)
#define PIN_NAND_MOSI		GPIOB, MCU_PIN(15)
#define PIN_NAND_MISO		GPIOA, MCU_PIN(15)	// dual-output reads (PA15 + PB15)

// I2C, bit-banged: 0x10 RDA5802N FM receiver, 0x1D MMA8653FC accelerometer (the codec is on the SCT3258's bus, not this one)
#define PIN_I2C_SCL		GPIOB, MCU_PIN(6)
#define PIN_I2C_SDA		GPIOB, MCU_PIN(7)

// Serial ports: GPS (USART1, PA2 AF-PP TX / PA3 RX, 9600 baud NMEA), Bluetooth/APRS daughter board
// (BHT_BOARD) on UART4: PC10 AF-PP TX / PC11 RX (firmware-verified mode).
#define PIN_GPS_TX		GPIOA, MCU_PIN(2)
#define PIN_GPS_RX		GPIOA, MCU_PIN(3)
#define PIN_BT_TX		GPIOC, MCU_PIN(10)
#define PIN_BT_RX		GPIOC, MCU_PIN(11)

// USB FS device (CDC serial, the CPS / programming link)
#define PIN_USB_DM		GPIOA, MCU_PIN(11)
#define PIN_USB_DP		GPIOA, MCU_PIN(12)
#define PIN_USB_PULLUP		GPIOE, MCU_PIN(2)	// D+ pull-up switch (firmware-verified output)

// The speaker amplifier enable (HM8872). PA0's role is not established.
#define PIN_SPK_ENABLE		GPIOA, MCU_PIN(7)	// high enables the front speaker path
#define PIN_SPK_ROUTE		GPIOE, MCU_PIN(0)

// Analog: TX power DAC (12-bit, PA4) and battery / sense ADC channels
#define PIN_PA_DAC		GPIOA, MCU_PIN(4)
#define PIN_ADC_BATT		GPIOC, MCU_PIN(0)	// ADC ch10, battery divider
#define ADC_BATT		10u
#define PIN_ADC_RF_SENSE	GPIOC, MCU_PIN(1)	// ADC ch11
#define ADC_RF_SENSE		11u
#define PIN_ADC_AUX		GPIOC, MCU_PIN(2)	// ADC ch12
#define ADC_AUX			12u

// PB0 high turns on the display backlight (confirmed on radio).
#define PIN_LCD_BL		GPIOB, MCU_PIN(0)
#define PIN_TONE		GPIOB, MCU_PIN(9)	// beeper, TIMER3 ch3 PWM

#endif
