# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
# Both profiles use the handheld's DMR baseband. Each fits a different receive path in 96 KB RAM.
CONFIG_FM ?= y
CONFIG_DMR ?= y
CONFIG_GPS ?= y
CONFIG_BT_PTT ?= y
CONFIG_NAND_STORAGE ?= y
BOARD_NO_PCM := y

D878_PROFILE ?= digital
ifeq ($(D878_PROFILE),digital)
CONFIG_P25 ?= $(CONFIG_DMR)
CONFIG_NXDN ?= $(CONFIG_DMR)
CONFIG_APRS ?= n
CONFIG_APRS_AFSK ?= n
CONFIG_APRS_RX ?= n
CONFIG_APRS_DMR ?= n
else ifeq ($(D878_PROFILE),aprs)
CONFIG_P25 ?= n
CONFIG_NXDN ?= n
CONFIG_APRS ?= $(CONFIG_FM)
CONFIG_APRS_AFSK ?= $(CONFIG_APRS)
CONFIG_APRS_RX ?= $(if $(filter y,$(CONFIG_BT_PTT)),$(CONFIG_APRS_AFSK),n)
CONFIG_APRS_DMR ?= $(if $(filter y,$(CONFIG_DMR)),$(CONFIG_APRS),n)
else
$(error D878_PROFILE must be digital or aprs)
endif
CONFIG_APRS_IGATE ?= n
CONFIG_P25_TRUNK ?= n
CONFIG_NXDN_SCRAMBLER ?= n
CONFIG_DMR_TRUNK ?= n
CONFIG_DMR_TRUNK_TX ?= n

# Keep the profiles in RAM with both DMR and the receive-specific features built.
CONFIG_LANG_ES ?= n
CONFIG_LANG_IT ?= n
CONFIG_LANG_FR ?= n
CONFIG_LANG_ZH ?= n
CONFIG_USB_NETWORK ?= n
CONFIG_ZONE_SHARE ?= n
CONFIG_BCAST_FM ?= n
CONFIG_AM_RX ?= n
CONFIG_SATELLITE_TLE ?= n
CONFIG_SIG_TONES ?= n
CONFIG_FM_TX_TONES ?= n
CONFIG_DTMF ?= n
CONFIG_VOX ?= n
CONFIG_DMR_TMS ?= n
CONFIG_DMR_ARS ?= n
CONFIG_CRASH_REPORT ?= n
CONFIG_GPS_SKY ?= n
CONFIG_DMR_ROAMING ?= n
CONFIG_DMR_EMERGENCY ?= n
CONFIG_DMR_SMS ?= n
CONFIG_DMR_LRRP ?= n
CONFIG_CHANNEL_EDIT ?= n
CONFIG_ZONE_EDIT ?= n
CONFIG_CONTACT_EDIT ?= n
CONFIG_CPS_OPENFW ?= $(if $(filter 2,$(D878_NAND_WRITE_LEVEL)),y,n)
CONFIG_CPS_FAST ?= $(CONFIG_CPS_OPENFW)

# The digital profile shares 96 KB with the packet modem and the sample ring.
# Leave networking, the alternate APRS profile and the larger optional UI buffers out of its maximal build.
MAXIMAL_SKIP := USB_NETWORK NET_PPP DMR_IP_GATEWAY NET_TCP NET_KISS NET_HTTP NET_HTTP_GZIP NET_WEBCTL NET_RIGCTL \
	NET_APRSIS MDNS TFTP TFTP_IDDB SNMP DMR_CONTROL_STATION ZONE_SHARE DMR_TRUNK DMR_TRUNK_TX DMR_TRUNK_SUPL \
	DMR_TRUNK_GW P25_TRUNK AM_RX BCAST_FM GPS_SKY SATELLITE_TLE VOICE_CAPTURE SIG_TONES APRS APRS_AFSK APRS_RX \
	APRS_DMR APRS_IGATE LANG_ES LANG_IT LANG_FR LANG_ZH

# Hardware limits
BOARD_UNSUPPORTED += FONT_XL	# the 160x128 panel is too small for the large font
BOARD_UNSUPPORTED += VIBRATE	# no vibration motor
# What the hardware can do but this radio's driver or glue doesn't yet
BOARD_NOT_WRITTEN += HOTSPOT	# needs the voice frames on the MCU (the baseband's frame bypass isn't written)
BOARD_NOT_WRITTEN += HOTSPOT_SPLIT	# needs the hotspot (above)
BOARD_NOT_WRITTEN += SFR	# needs the voice frames on the MCU (above)
BOARD_NOT_WRITTEN += SFR_DUALPATH_RX	# needs SFR (above)
BOARD_NOT_WRITTEN += SFR_CWID	# needs SFR (above)
BOARD_NOT_WRITTEN += DMR_PRIVACY	# scrambles the voice frames on the MCU (above)
BOARD_NOT_WRITTEN += AUDIO_PROBE	# no PCM path: the voice stays in the baseband
BOARD_NOT_WRITTEN += NET_USRP	# needs an audio tap (PCM both ways)
BOARD_REQUIRED := FM
