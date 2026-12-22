# Copyright 2026 thpoll83
# SPDX-License-Identifier: GPL-2.0-or-later
#
# libFuzzer harnesses for the parsers of host-controlled bytes. Run from this
# directory (README.md):
#   make            build every fuzzer into build/
#   make run        run every fuzzer for FUZZ_SECONDS (default 60) each
#   make run-<t>    run one fuzzer, e.g. make run-prc_report
#   make seeds      rewrite corpus/ with make_seeds.py

ROOT    := ../../../..
POLY    := $(ROOT)/keyboards/polykybd
ifeq ($(origin CC),default)
CC      := clang
endif
SAN     := -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined
# FW_STAGING_HOST_TEST and the mock folder (first on the include path) build
# lib/drivers/fw_staging.c for the host: base/tests/fw_staging_mock/README.md.
# USE_CORE1 and FW_REQUIRE_SIGNATURE are set as in the firmware build (rules.mk).
FWMOCK  := $(POLY)/base/tests/fw_staging_mock
CFLAGS  := -g -O1 -std=gnu11 -Wall -Wno-unused-function $(SAN) \
           -DFONTPACK_HOST_TEST \
           -DFW_STAGING_HOST_TEST -DUSE_CORE1= -DFW_REQUIRE_SIGNATURE \
           -I$(FWMOCK) -Istubs -I. -I$(POLY) -I$(POLY)/base \
           -I$(ROOT)/modules/polykybd/polymod_core1 \
           -I$(ROOT)/modules/polykybd/polymod_prc \
           -I$(ROOT)/modules/polykybd/polymod_rle \
           -I$(ROOT)/modules/polykybd/polymod_crc32 \
           -I$(ROOT)/platforms

TARGETS := overlay_roi prc_report fontpack iconlib emjdict compose \
           host_tut macro_decode attn_guide ai_events combo_store map_codec \
           fw_staging
FUZZ_SECONDS ?= 60

SRC := poly_fuzz.c \
       poly_fuzz_fw_staging.c \
       $(POLY)/lib/drivers/fw_staging.c \
       $(FWMOCK)/fw_staging_host.c \
       $(POLY)/base/fw_stage.c \
       $(POLY)/base/overlay.c \
       $(POLY)/base/prc_record.c \
       $(POLY)/base/fontpack.c \
       $(POLY)/base/icon_lib.c \
       $(POLY)/base/emoji_dict.c \
       $(POLY)/base/compose_table.c \
       $(POLY)/base/host_tutorial_plan.c \
       $(POLY)/base/macro_decode.c \
       $(POLY)/base/attn_guide.c \
       $(POLY)/base/ai_events.c \
       $(ROOT)/modules/polykybd/polymod_prc/polymod_prc.c \
       $(ROOT)/modules/polykybd/polymod_rle/polymod_rle.c \
       $(ROOT)/modules/polykybd/polymod_crc32/polymod_crc32.c

# Every header the sources include, directly or not, as the compiler reports
# it (-MM), so a change to any of them rebuilds the fuzzers.
HDRS := $(filter %.h,$(shell $(CC) $(filter-out $(SAN),$(CFLAGS)) \
          -DPOLY_FUZZ_TARGET=poly_fuzz_prc_report -MM fuzz_main.c $(SRC) 2>/dev/null))

.PHONY: all run seeds clean $(addprefix run-,$(TARGETS))

all: $(addprefix build/fuzz_,$(TARGETS))

build/fuzz_%: fuzz_main.c $(SRC) $(HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS) -DPOLY_FUZZ_TARGET=poly_fuzz_$* fuzz_main.c $(SRC) -o $@

# New inputs go to build/corpus_<t>/, so corpus/ (in git) changes only by hand.
$(addprefix run-,$(TARGETS)): run-%: build/fuzz_%
	@mkdir -p build/corpus_$* build/artifacts_$*
	./build/fuzz_$* -max_total_time=$(FUZZ_SECONDS) -print_final_stats=1 \
	    -artifact_prefix=build/artifacts_$*/ build/corpus_$* corpus/$*

run: $(addprefix run-,$(TARGETS))

seeds:
	python3 make_seeds.py

clean:
	rm -rf build
