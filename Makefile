# Makefile for the Udanax Green (Xanadu) backend.  Requires GNU Make.
#
# Programs:
#   backend        FEBE-protocol backend talking on stdin/stdout   (be.c)
#   backenddaemon  multi-user FEBE backend listening on a socket   (bed.c)
#   xumain         interactive, human-readable debugging front end (xumain.c)
#
# Configuration (see headers/config.h):
#   WORD_BITS=32|64      width of INT, the engine's integer type (default 32)
#   ADDRESS_BITS=32|64   add -m32 / -m64; empty (default) = compiler's native
#                        target.  Note: current macOS SDKs cannot link 32-bit
#                        programs; ADDRESS_BITS=32 needs a platform that can.
#
# Each configuration builds into its own directory, build/w<WORD>-a<ADDR>/,
# so different configurations can coexist.
#
# Targets:
#   all (default)  build all three programs
#   check          build, then run the smoke tests and the unit tests
#   unit           build and run the data-driven unit tests (tests/unit/)
#   check32        build 32-bit-address versions (both word
#                  sizes) with gcc in an i386 Linux container and run
#                  'make check' (smoke + unit tests) there; needs Docker
#   format         reformat sources with clang-format
#   clean          remove build/ entirely
#
# Examples:
#   make
#   make WORD_BITS=64
#   make CC=gcc ADDRESS_BITS=32       (e.g. on a Linux host with multilib)

CC ?= cc
ifeq ($(origin CC),default)
CC := clang
endif

WORD_BITS    ?= 32
ADDRESS_BITS ?=

ifneq ($(filter-out 32 64,$(WORD_BITS)),)
$(error WORD_BITS must be 32 or 64)
endif
ifneq ($(filter-out 32 64,$(ADDRESS_BITS)),)
$(error ADDRESS_BITS must be 32, 64 or empty)
endif

ifeq ($(ADDRESS_BITS),)
ARCH_FLAGS :=
ADDR_TAG   := native
else
ARCH_FLAGS := -m$(ADDRESS_BITS)
ADDR_TAG   := $(ADDRESS_BITS)
endif

BUILD_DIR := build/w$(WORD_BITS)-a$(ADDR_TAG)
OBJ_DIR   := $(BUILD_DIR)/obj

SRC_DIR := src
INC_DIR := headers

CSTD     := -std=c17
OPTFLAGS ?= -O1 -g
WARNINGS ?= -Wall -Wno-unused-variable -Wno-unused-but-set-variable \
            -Wno-unused-function -Wno-parentheses -Wno-dangling-else \
            -Werror=implicit-function-declaration -Werror=implicit-int \
            -Wsign-compare -Wstrict-prototypes -Wshadow -Wunreachable-code
# Extra diagnostics that only clang understands (gcc 12 rejects them).
CLANG_WARNINGS := -Wconditional-uninitialized -Wshorten-64-to-32 \
                  -Wmissing-variable-declarations
IS_CLANG := $(shell $(CC) --version 2>/dev/null | grep -q clang && echo yes)
ifeq ($(IS_CLANG),yes)
WARNINGS += $(CLANG_WARNINGS)
endif
# -std=c17 is strict ISO C, so POSIX functions (fdopen, select, ...) must be
# requested explicitly or glibc leaves them undeclared.
CPPFLAGS += -I$(INC_DIR) -DXU_WORD_BITS=$(WORD_BITS) -D_XOPEN_SOURCE=700
CFLAGS   += $(CSTD) -fno-common $(OPTFLAGS) $(WARNINGS) $(ARCH_FLAGS)
LDFLAGS  += $(ARCH_FLAGS)
DEPFLAGS  = -MMD -MP

# ---------------------------------------------------------------------------
# Sources
# ---------------------------------------------------------------------------

# Main programs and the two alternative front ends.
MAIN_SRCS  := be.c bed.c xumain.c socketbe.c
FEBE_SRCS  := get1fe.c get2fe.c putfe.c
XU_SRCS    := get1.c get2.c put.c

# Everything else is the engine proper, shared by all programs.
ALL_SRCS    := $(notdir $(wildcard $(SRC_DIR)/*.c))
ENGINE_SRCS := $(filter-out $(MAIN_SRCS) $(FEBE_SRCS) $(XU_SRCS),$(ALL_SRCS))

obj = $(addprefix $(OBJ_DIR)/,$(1:.c=.o))

ENGINE_OBJS := $(call obj,$(ENGINE_SRCS))
FEBE_OBJS   := $(call obj,$(FEBE_SRCS))
XU_OBJS     := $(call obj,$(XU_SRCS))

PROGRAMS := $(BUILD_DIR)/backend $(BUILD_DIR)/backenddaemon $(BUILD_DIR)/xumain

# Unit tests (tests/unit/): one driver per group, <group>_test.c, run on
# tests/unit/data/<group>.txt.  Drivers link the engine and the FEBE front
# end like 'backend', with stubs.c standing in for be.c.
UNIT_DIR      := tests/unit
UNIT_OBJ_DIR  := $(OBJ_DIR)/unit
UNIT_GROUPS   := tumbler disk
UNIT_PROGS    := $(addprefix $(BUILD_DIR)/,$(addsuffix _test,$(UNIT_GROUPS)))
UNIT_LIB_OBJS := $(UNIT_OBJ_DIR)/testlib.o $(UNIT_OBJ_DIR)/stubs.o

# ---------------------------------------------------------------------------
# Rules
# ---------------------------------------------------------------------------

.PHONY: all check unit check32 format clean
.DELETE_ON_ERROR:

all: $(PROGRAMS)

$(BUILD_DIR)/backend: $(call obj,be.c) $(FEBE_OBJS) $(ENGINE_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD_DIR)/backenddaemon: $(call obj,bed.c socketbe.c) $(FEBE_OBJS) $(ENGINE_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD_DIR)/xumain: $(call obj,xumain.c) $(XU_OBJS) $(ENGINE_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(DEPFLAGS) -c -o $@ $<

$(OBJ_DIR) $(UNIT_OBJ_DIR):
	mkdir -p $@

$(BUILD_DIR)/%_test: $(UNIT_OBJ_DIR)/%_test.o $(UNIT_LIB_OBJS) $(FEBE_OBJS) $(ENGINE_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

# Keep the driver objects (make would delete them as intermediates).
.PRECIOUS: $(UNIT_OBJ_DIR)/%.o

$(UNIT_OBJ_DIR)/%.o: $(UNIT_DIR)/%.c | $(UNIT_OBJ_DIR)
	$(CC) $(CPPFLAGS) -I$(UNIT_DIR) $(CFLAGS) $(DEPFLAGS) -c -o $@ $<

# Shell fragment: run every unit-test driver on its data file; sets
# $status to 1 if any of them fails.
RUN_UNIT = status=0; \
	for g in $(UNIT_GROUPS); do \
	    ./$(BUILD_DIR)/$${g}_test $(UNIT_DIR)/data/$$g.txt || status=1; \
	done

unit: $(UNIT_PROGS)
	@$(RUN_UNIT); exit $$status

check: all $(UNIT_PROGS)
	@./tests/smoke.sh $(BUILD_DIR); smoke=$$?; \
	$(RUN_UNIT); \
	if [ $$smoke -ne 0 ] || [ $$status -ne 0 ]; then exit 1; fi

# 32-bit addresses cannot be linked on current macOS, so check32 builds the
# current working tree inside an i386 Linux container (image built from
# tests/Dockerfile.i386 and cached by Docker) and runs 'make check' for
# WORD_BITS=32 and WORD_BITS=64.
DOCKER     ?= docker
I386_IMAGE ?= xanadu-green-i386

check32:
	$(DOCKER) build -q --platform linux/386 -t $(I386_IMAGE) -f tests/Dockerfile.i386 tests
	$(DOCKER) run --rm --platform linux/386 -v "$(CURDIR)":/src:ro $(I386_IMAGE) sh -c '\
	    cp -R /src /xu && cd /xu && rm -rf build && status=0; \
	    for w in 32 64; do \
	        echo "=== gcc, i386, WORD_BITS=$$w ADDRESS_BITS=32"; \
	        make -s CC=gcc WORD_BITS=$$w ADDRESS_BITS=32 check || status=1; \
	    done; exit $$status'

format:
	clang-format -i $(SRC_DIR)/*.c $(INC_DIR)/*.h

clean:
	rm -rf build

-include $(wildcard $(OBJ_DIR)/*.d $(UNIT_OBJ_DIR)/*.d)
