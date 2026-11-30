# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors

D878_TESTS := $(dir $(lastword $(MAKEFILE_LIST)))
D878_BOARD := $(D878_TESTS)..

TESTS += d878NandPolicyTest d878UidPolicyTest d878BhtAprsTest d878KeypadTest
d878NandPolicyTest: $(D878_TESTS)nandPolicyTest.c $(D878_BOARD)/d878_nand_policy.h
	$(CC) $(CFLAGS) -I$(D878_BOARD) -Wshadow -o $@ $<

d878UidPolicyTest: $(D878_TESTS)uidPolicyTest.c $(D878_BOARD)/d878_bench_unit.h
	$(CC) $(CFLAGS) -I$(D878_BOARD) -I$(ROOT)/hal -DD878_UID0=1 -DD878_UID1=2 -DD878_UID2=3 -Wshadow -o $@ $<

d878BhtAprsTest: $(D878_TESTS)bhtAprsTest.c $(D878_BOARD)/bht_aprs.h $(CORE)/aprs/ax25.c \
             $(CORE)/aprs/ax25.h $(ROOT)/drivers/input/bt_at/bt_at.h
	$(CC) $(CFLAGS) -I$(D878_BOARD) -Wshadow -o $@ $< $(CORE)/aprs/ax25.c

d878KeypadTest: $(D878_TESTS)keypadTest.c $(D878_BOARD)/keypad_d878uvii.h $(D878_BOARD)/d878uvii.h $(ROOT)/drivers/input/keymatrix/keymatrix.c
	$(CC) $(CFLAGS) -I$(D878_BOARD) -I$(ROOT)/hal -Wshadow -o $@ $< $(ROOT)/drivers/input/keymatrix/keymatrix.c

run-boards:: d878NandPolicyTest d878UidPolicyTest d878BhtAprsTest d878KeypadTest
	./d878NandPolicyTest
	./d878UidPolicyTest
	./d878BhtAprsTest
	./d878KeypadTest
