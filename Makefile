# Makefile for the Udanax Green (Xanadu) backend.  Requires GNU Make.
#
# Programs:
#   backend        FEBE-protocol backend talking on stdin/stdout   (be.c)
#   backenddaemon  multi-user FEBE backend listening on a socket   (bed.c)
#   xumain         interactive, human-readable debugging front end (xumain.c)
#
# Configuration (see headers/config.h):
#   WORD_BITS=64|32      width of INT, the engine's integer type, and of a
#                        tumbler digit: 64 (default) is the ordinary build,
#                        32 the small build (less crum memory, digits and
#                        block numbers below 2^31; docs/storage.md 2.3).
#                        enf.enf files are not portable between them.
#   PLACES=12..32        digits a tumbler holds inline, NPLACES: 32-bit
#                        ones, or half as many of 64 bits (an even number;
#                        default 20, build dir gets -p<N> otherwise).
#                        enf.enf files are not portable between values.
#   BLOCKSIZE=1024|2048|4096|8192  bytes in a disk block, XU_BLOCKSIZE
#                        (default 2048, build dir gets -b<N> otherwise).
#                        Sets the largest node, so the fan-out of the
#                        trees.  A store keeps the size it was made with:
#                        a backend of another size refuses it.  The
#                        tests pass at every size; check-all runs check
#                        at 1024 and 8192 too.
#   ADDRESS_BITS=32|64   add -m32 / -m64; empty (default) = compiler's native
#                        target.  Note: current macOS SDKs cannot link 32-bit
#                        programs; ADDRESS_BITS=32 needs a platform that can.
#   SANITIZE=1           build with -fsanitize=address,undefined (into
#                        build/w<WORD>-a<ADDR>-san/)
#   COVERAGE=1           build with clang's source coverage (into
#                        build/w<WORD>-a<ADDR>-cov/); see 'coverage'
#   DEBUG=all|none|AREA,...
#                        debugging output (DEBUG_<AREA> in headers/debug.h);
#                        default none.  Areas: tumbler alloc disk enf granf
#                        spanf links bert febe.
#   CHECK=all|none|AREA,...
#                        expensive consistency checks (CHECK_<AREA>), same
#                        areas; default none.  Cheap assert()s are always on
#                        unless CPPFLAGS has -DNDEBUG.
#                        'check', 'unit', 'sanitize' and 'coverage' always
#                        test with DEBUG=all CHECK=all ('check' also
#                        compiles the default build and checks that it is
#                        the quiet one); 'compdb' defaults to DEBUG=all
#                        CHECK=all, so that clangd sees the #if DEBUG_ and
#                        CHECK_ code.
#   KNOWN_BUGS_OK=1      let 'unit'/'check' succeed when the only test
#                        failures are expected ones (xfail cases: known,
#                        not yet fixed bugs).  Without it any failing case
#                        fails the target: success means "no bugs detected".
#
# Each configuration builds into its own directory, build/w<WORD>-a<ADDR>/
# (plus -san, and -d<DEBUG>-c<CHECK> unless both are 'none'), so different
# configurations can coexist.
#
# Targets:
#   all (default)  build all three programs
#   check          build, then run the smoke tests, the unit tests and the
#                  protocol tests (tests/protocol/)
#   unit           build and run the data-driven unit tests (tests/unit/)
#   tumbler-bench  build (the default build) and run tests/bench/tumbler_bench,
#                  the micro-benchmark of tumbler forms (TODO 71); BENCH_MS=N
#                  milliseconds per run
#   check-all      check, WORD_BITS=32 check, check with the smallest and
#                  the largest block (BLOCKSIZE=1024 and 8192), sanitize
#                  and analyze (both word sizes with DEBUG=all CHECK=all,
#                  and the default build) at once (their
#                  output in turn); KNOWN_BUGS_OK is passed through.
#                  The tests of each check also run concurrently
#                  (tests/parallel.sh; XU_JOBS=1 runs them one at a time).
#   analyze        clang's static analyzer (clang --analyze) over src/,
#                  tests/unit/ and tests/protocol/ with this configuration's flags; fails on
#                  any finding.  ANALYZER=... names another clang.
#   sanitize       'make check' with SANITIZE=1 (AddressSanitizer and
#                  UndefinedBehaviorSanitizer)
#   coverage       run the unit tests (with the engine reruns) built with
#                  COVERAGE=1 and print llvm-cov's report for src/; needs
#                  clang and llvm-profdata/llvm-cov (xcrun on macOS)
#   check-linux    run 'make check' (smoke + unit tests, both word sizes)
#                  with gcc in a Linux container of the host's own
#                  architecture (no emulation, so about as fast as a local
#                  check); needs Docker.  KNOWN_BUGS_OK is passed through.
#   check32        the same with 32-bit addresses, in an i386 container:
#                  emulated on other hosts, so slow; needs Docker.
#   check-be       the same on a big-endian host, in an s390x container:
#                  emulated, slow; needs Docker.  Run it when the disk
#                  format changes (enf.enf is little-endian everywhere).
#   large          the large-scale tests (tools/large.py; not part of
#                  check): imports and uploads of several GiB on sparse
#                  files, many documents and versions, a long session,
#                  with the timing build; TIER=small|medium (default
#                  medium: about 10 GiB of disk at the peak, in $TMPDIR,
#                  which should be on APFS, btrfs or XFS for clones).
#                  Figures to large-results.json; docs/storage.md 2.11.
#   large-linux    the same (default TIER=small) with gcc in the Linux
#                  container of check-linux (imports copied: no clones in
#                  the container's file system); needs Docker.
#   compdb         write compile_commands.json (the flags of every source
#                  and unit-test file, for clangd and other clang tools);
#                  needs clang.  Honours WORD_BITS etc.; default 64-bit words
#                  and DEBUG=all CHECK=all.
#   build-dir      print this configuration's build directory (for scripts:
#                  tools/bench.py)
#   known-bugs     regenerate docs/KNOWN_BUGS.md from the REVIEW(c17) notes
#   operations     regenerate docs/operations.md's table and examples
#                  (fails if a note is not classified; see tools/known_bugs.py)
#   format         reformat sources with clang-format (via uvx if clang-format
#                  is not installed)
#   clean-config   remove the build directory of this configuration only
#                  (honours WORD_BITS, ADDRESS_BITS, PLACES, BLOCKSIZE, SANITIZE, DEBUG,
#                  CHECK: e.g. 'make WORD_BITS=64 clean-config')
#   clean          remove every configuration's build directory (build/);
#                  keeps compile_commands.json, so clangd keeps working
#   distclean      'clean', plus compile_commands.json and clangd's .cache/
#
# Examples:
#   make                              (quiet: no debugging output or checks)
#   make DEBUG=all CHECK=all          (everything on, as the tests build)
#   make WORD_BITS=32                 (the small build)
#   make check KNOWN_BUGS_OK=1
#   make sanitize
#   make CC=gcc ADDRESS_BITS=32       (e.g. on a Linux host with multilib)

CC ?= cc
ifeq ($(origin CC),default)
CC := clang
endif

WORD_BITS    ?= 64
ADDRESS_BITS ?=
PLACES       ?= 20
ifneq ($(filter $(PLACES),12 14 16 18 20 22 24 26 28 30 32),$(PLACES))
$(error PLACES must be an even number from 12 to 32)
endif
ifeq ($(PLACES),20)
PLACES_TAG :=
else
PLACES_TAG := -p$(PLACES)
endif

BLOCKSIZE    ?= 2048
ifeq ($(filter $(BLOCKSIZE),1024 2048 4096 8192),)
$(error BLOCKSIZE must be 1024, 2048, 4096 or 8192)
endif
ifeq ($(BLOCKSIZE),2048)
BLOCK_TAG :=
else
BLOCK_TAG := -b$(BLOCKSIZE)
endif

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

SANITIZE      ?=
COVERAGE      ?=
KNOWN_BUGS_OK ?=

ifeq ($(SANITIZE),)
SAN_TAG   :=
SAN_FLAGS :=
else
SAN_TAG   := -san
SAN_FLAGS := -fsanitize=address,undefined -fno-sanitize-recover=all \
             -fno-omit-frame-pointer
# Leak checking is off: the engine never frees its long-lived core.
export ASAN_OPTIONS := detect_leaks=0
export UBSAN_OPTIONS := print_stacktrace=1
endif

# Source coverage (clang only).  The test drivers' children end with
# _exit(), which would lose their counts: tests/unit/covexit.c writes them
# first (-D_exit=xucov_exit).  Every process merges its counts into one
# file per program (%m in LLVM_PROFILE_FILE, 'coverage' below).
ifeq ($(COVERAGE),)
COV_TAG   :=
COV_FLAGS :=
else
COV_TAG   := -cov
COV_FLAGS := -fprofile-instr-generate -fcoverage-mapping -D_exit=xucov_exit
endif

# MEASURE=1: the measurement build (headers/config.h; TODO 67).  The
# tumbler operations record their call sites through the frame pointers,
# so the build keeps them and inlines and tail-calls nothing; its timings
# are not the engine's.
MEASURE ?=
ifeq ($(MEASURE),)
MEASURE_TAG   :=
MEASURE_FLAGS :=
else
MEASURE_TAG   := -m
MEASURE_FLAGS := -DXU_MEASURE=1 -fno-inline -fno-optimize-sibling-calls -fno-omit-frame-pointer
endif

# DEBUG / CHECK: 'all', 'none' or a comma- or space-separated list of areas.
# The default build is quiet; compile_commands.json has everything on, so
# that clangd sees the conditional code.
ifneq ($(filter compdb,$(MAKECMDGOALS)),)
DEBUG ?= all
CHECK ?= all
endif
DEBUG ?= none
CHECK ?= none
AREAS := tumbler alloc disk enf granf spanf links bert febe
comma := ,
empty :=
space := $(empty) $(empty)
areas_of = $(sort $(subst $(comma),$(space),$(1)))
upper    = $(shell echo '$(1)' | tr a-z A-Z)
# $(call switch_flags,DEBUG,<value>) -> -D flags for headers/debug.h
switch_flags = $(if $(filter all,$(2)),-D$(1)_ALL=1,$(if $(filter none,$(2)),-D$(1)_ALL=0,\
               -D$(1)_ALL=0 $(foreach a,$(call areas_of,$(2)),-D$(1)_$(call upper,$(a))=1)))
$(foreach v,DEBUG CHECK,$(if $(filter-out all none $(AREAS),$(call areas_of,$($(v)))),\
    $(error $(v) must be all, none or a list of: $(AREAS))))
ifeq ($(call areas_of,$(DEBUG) $(CHECK)),none)
DBG_TAG :=
else
DBG_TAG := -d$(subst $(space),+,$(call areas_of,$(DEBUG)))-c$(subst $(space),+,$(call areas_of,$(CHECK)))
endif
DBG_FLAGS := $(call switch_flags,DEBUG,$(DEBUG)) $(call switch_flags,CHECK,$(CHECK))

BUILD_DIR := build/w$(WORD_BITS)-a$(ADDR_TAG)$(PLACES_TAG)$(BLOCK_TAG)$(SAN_TAG)$(COV_TAG)$(MEASURE_TAG)$(DBG_TAG)
OBJ_DIR   := $(BUILD_DIR)/obj

SRC_DIR := src
INC_DIR := headers

CSTD     := -std=c17
OPTFLAGS ?= -O1 -g
WARNINGS ?= -Wall -Wextra -Wconversion \
            -Wno-parentheses -Wno-dangling-else \
            -Werror=implicit-function-declaration -Werror=implicit-int \
            -Wsign-compare -Wstrict-prototypes -Wshadow -Wunreachable-code \
            -Wundef -Wcast-align
# Extra diagnostics that only clang understands (gcc 12 rejects them).
CLANG_WARNINGS := -Wconditional-uninitialized -Wshorten-64-to-32 \
                  -Wmissing-variable-declarations
# gcc's -Wcast-align is silent on targets without strict alignment (x86,
# arm64); =strict makes it warn everywhere, as clang's does.
GCC_WARNINGS   := -Wcast-align=strict
IS_CLANG := $(shell $(CC) --version 2>/dev/null | grep -q clang && echo yes)
ifeq ($(IS_CLANG),yes)
WARNINGS += $(CLANG_WARNINGS)
else
WARNINGS += $(GCC_WARNINGS)
endif
# -std=c17 is strict ISO C, so POSIX functions (fdopen, select, ...) must be
# requested explicitly or glibc leaves them undeclared.  _FILE_OFFSET_BITS=64
# makes off_t 64 bits on 32-bit Linux (i386), so enf.enf can pass 2 GiB
# (headers/coredisk.h checks it).
CPPFLAGS += -I$(INC_DIR) -DXU_WORD_BITS=$(WORD_BITS) -DXU_TUMBLER_PLACES=$(PLACES) \
            -DXU_BLOCKSIZE=$(BLOCKSIZE) \
            -D_XOPEN_SOURCE=700 -D_FILE_OFFSET_BITS=64 \
            $(DBG_FLAGS)
CFLAGS   += $(CSTD) -fno-common $(OPTFLAGS) $(WARNINGS) $(ARCH_FLAGS) $(SAN_FLAGS) $(COV_FLAGS) \
            $(MEASURE_FLAGS)
LDFLAGS  += $(ARCH_FLAGS) $(SAN_FLAGS) $(if $(COVERAGE),-fprofile-instr-generate)
DEPFLAGS  = -MMD -MP

# The compiler and flags a build directory's objects were built with, in
# FLAGS_FILE.  Make does not see a change of flags, so when the Makefile is
# read, the objects of a directory built with other flags -- OPTFLAGS,
# CPPFLAGS, or flags from before a default changed -- are removed, and
# rebuilt.  (Not by a dependency on FLAGS_FILE: GNU Make 3.81, macOS's,
# compares time stamps to the second, and missed objects built in the
# second the file changed.)
FLAGS_FILE  := $(OBJ_DIR)/flags
BUILD_FLAGS := $(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS)
$(shell if [ -d '$(OBJ_DIR)' ] && ! echo '$(BUILD_FLAGS)' | cmp -s - '$(FLAGS_FILE)'; then \
    rm -f '$(OBJ_DIR)'/*.o '$(OBJ_DIR)'/*/*.o && echo '$(BUILD_FLAGS)' >'$(FLAGS_FILE)'; fi)

# ---------------------------------------------------------------------------
# Sources
# ---------------------------------------------------------------------------

# Main programs and the two alternative front ends.
MAIN_SRCS  := be.c bed.c xumain.c socketbe.c
FEBE_SRCS  := get1fe.c get2fe.c putfe.c
XU_SRCS    := get1.c get2.c put.c
# The FEBE client and xufe, the interactive front end (no engine code; xufe
# links requestinfo.c, the request table, too, and libedit).
CLIENT_SRCS := febeclient.c xufe.c
XUFE_LIBS   := -ledit

# Everything else is the engine proper, shared by all programs.
ALL_SRCS    := $(notdir $(wildcard $(SRC_DIR)/*.c))
ENGINE_SRCS := $(filter-out $(MAIN_SRCS) $(FEBE_SRCS) $(XU_SRCS) $(CLIENT_SRCS),$(ALL_SRCS))

obj = $(addprefix $(OBJ_DIR)/,$(1:.c=.o))

ENGINE_OBJS := $(call obj,$(ENGINE_SRCS))
FEBE_OBJS   := $(call obj,$(FEBE_SRCS))
XU_OBJS     := $(call obj,$(XU_SRCS))

PROGRAMS := $(BUILD_DIR)/backend $(BUILD_DIR)/backenddaemon $(BUILD_DIR)/xumain $(BUILD_DIR)/xufe

# Unit tests (tests/unit/): one driver per group, <group>_test.c, run on
# tests/unit/data/<group>.txt.  Drivers link the engine and the FEBE front
# end like 'backend', with stubs.c standing in for be.c.
UNIT_DIR      := tests/unit
UNIT_OBJ_DIR  := $(OBJ_DIR)/unit
UNIT_GROUPS   := tumbler disk engine
UNIT_PROGS    := $(addprefix $(BUILD_DIR)/,$(addsuffix _test,$(UNIT_GROUPS)))
UNIT_LIB_OBJS := $(UNIT_OBJ_DIR)/testlib.o $(UNIT_OBJ_DIR)/stubs.o \
                 $(if $(COVERAGE),$(UNIT_OBJ_DIR)/covexit.o)

# Micro-benchmarks (tests/bench/): tumbler_bench times the tumbler
# operations of the per-son walks in the engine's fixed form and in two
# variable-length forms (TODO 71, docs/design/tumblers.md).  Linked like a
# unit-test driver; 'check' builds it, 'tumbler-bench' runs it.
BENCH_DIR     := tests/bench
BENCH_OBJ_DIR := $(OBJ_DIR)/bench
BENCH_PROG    := $(BUILD_DIR)/tumbler_bench
BENCH_OBJS    := $(BENCH_OBJ_DIR)/tumbler_bench.o $(BENCH_OBJ_DIR)/vtumbler.o

# Protocol tests (tests/protocol/): protocol_test runs the sessions of
# tests/protocol/data/*.txt against backend and backenddaemon, with the FEBE
# client src/febeclient.c.  No engine code is linked.
PROTO_DIR     := tests/protocol
PROTO_OBJ_DIR := $(OBJ_DIR)/protocol
PROTO_PROG    := $(BUILD_DIR)/protocol_test
PROTO_OBJS    := $(PROTO_OBJ_DIR)/protocol_test.o $(call obj,febeclient.c) \
                 $(if $(COVERAGE),$(UNIT_OBJ_DIR)/covexit.o)

# ---------------------------------------------------------------------------
# Rules
# ---------------------------------------------------------------------------

.PHONY: all check check-all unit tumbler-bench sanitize analyze coverage covreport build-dir build-flags check-linux check32 check-be large large-linux compdb known-bugs operations tutorial format clean-config clean distclean
.DELETE_ON_ERROR:

all: $(PROGRAMS)

$(BUILD_DIR)/backend: $(call obj,be.c) $(FEBE_OBJS) $(ENGINE_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD_DIR)/backenddaemon: $(call obj,bed.c socketbe.c) $(FEBE_OBJS) $(ENGINE_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD_DIR)/xumain: $(call obj,xumain.c) $(XU_OBJS) $(ENGINE_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD_DIR)/xufe: $(call obj,xufe.c febeclient.c requestinfo.c)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS) $(XUFE_LIBS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(DEPFLAGS) -c -o $@ $<

$(OBJ_DIR):
	mkdir -p $@
	@echo '$(BUILD_FLAGS)' >$(FLAGS_FILE)

$(UNIT_OBJ_DIR) $(PROTO_OBJ_DIR) $(BENCH_OBJ_DIR): | $(OBJ_DIR)
	mkdir -p $@

$(BUILD_DIR)/%_test: $(UNIT_OBJ_DIR)/%_test.o $(UNIT_LIB_OBJS) $(FEBE_OBJS) $(ENGINE_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(PROTO_PROG): $(PROTO_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^

$(BENCH_PROG): $(BENCH_OBJS) $(UNIT_LIB_OBJS) $(FEBE_OBJS) $(ENGINE_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BENCH_OBJ_DIR)/%.o: $(BENCH_DIR)/%.c | $(BENCH_OBJ_DIR)
	$(CC) $(CPPFLAGS) -I$(UNIT_DIR) -I$(BENCH_DIR) $(CFLAGS) $(DEPFLAGS) -c -o $@ $<

# Run tumbler_bench in this configuration's default (timing) build;
# BENCH_MS sets the milliseconds of each run (default 40).
tumbler-bench:
	@$(DEFAULT_MAKE) $(QUIET_DIR)/tumbler_bench
	$(QUIET_DIR)/tumbler_bench $(BENCH_MS)

$(PROTO_OBJ_DIR)/%.o: $(PROTO_DIR)/%.c | $(PROTO_OBJ_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(DEPFLAGS) -c -o $@ $<

# Keep the driver objects (make would delete them as intermediates).
.PRECIOUS: $(UNIT_OBJ_DIR)/%.o

$(UNIT_OBJ_DIR)/%.o: $(UNIT_DIR)/%.c | $(UNIT_OBJ_DIR)
	$(CC) $(CPPFLAGS) -I$(UNIT_DIR) $(CFLAGS) $(DEPFLAGS) -c -o $@ $<

# The engine tests run again with a tiny crum budget, reaped down to half of
# it (memory.crum_low_water=50; the default, 98, would free little), so that
# the grim reaper frees crums and they are read back all the time.  engine-crash.txt is left
# out (a small budget moves its crash points), and so is engine-log.txt (it
# would checkpoint for memory after nearly every request).  (engine-disk.txt used to be
# left out too: its large-document scenarios lost text under a small budget,
# fixed since -- the note at subtreewriterecurs().)
SMALLPOOL       := memory.crum_budget=16384,memory.crum_low_water=50
SMALLPOOL_FILES := engine.txt engine-edit.txt engine-disk.txt engine-links.txt engine-versions.txt

# And again with at most 4 sons per crum (test.max_sons; the fan-out is
# otherwise by bytes, about 80 sons in a 2 KB block, TODO 36a), so that the
# tests' small documents make trees of several levels, as the fan-out of 4
# to 6 did before: splitting, cutting, recombining and levelpush are
# exercised at every height.
NARROW          := test.max_sons=4
NARROW_FILES    := engine.txt engine-edit.txt engine-disk.txt engine-crash.txt engine-links.txt engine-versions.txt engine-log.txt

# And again with the request log (TODO 4) holding whole sessions: no
# checkpoint but the replay's own, and every restart ending as a crash
# would (XU_TEST_RESTART=kill), so that the next init replays the session
# and the scenario checks what the replay rebuilt.  (Not the files that
# count checkpoints or look at the blocks on disk, engine.txt and
# engine-disk.txt, nor engine-crash.txt, which cuts checkpoints.)
REPLAY          := log.checkpoint_requests=1000000000
REPLAY_FILES    := engine-edit.txt engine-versions.txt engine-links.txt engine-operations.txt

# Shell fragment: run every unit-test driver on its data files (GROUP.txt
# and GROUP-*.txt) and set $status to the worst driver exit status: 0 =
# every case passed, 1 = the only failures are expected ones (xfail: known
# bugs), 2 = something unexpected (FAIL, XPASS, driver error or crash).
# Shell fragment: every unit-test driver on its data files, and the engine
# files again with a small crum budget and with a narrow fan-out -- run
# concurrently by tests/parallel.sh (XU_JOBS=1 runs them in turn), output
# in this order; sets $$status (0 passed, 1 only expected failures, 2
# unexpected ones).  EXTRA_JOBS: more job lines (check adds the smoke tests).
# The unit tests run without disk syncs (NOSYNC; engine_test reads
# XU_TEST_SETTINGS, the other drivers ignore it): a full sync per
# checkpoint was nearly all of their time, and their crash injection cuts
# writes off rather than relying on the disk.  The smoke tests run the real
# programs with syncs.
NOSYNC := disk.unsafe_nosync=true
UNIT_JOBS = for g in $(UNIT_GROUPS); do \
	    for f in $(UNIT_DIR)/data/$$g.txt $(UNIT_DIR)/data/$$g-*.txt; do \
	        [ -f "$$f" ] || continue; \
	        echo "XU_TEST_SETTINGS='$(NOSYNC)' ./$(BUILD_DIR)/$${g}_test '$$f'"; \
	    done; \
	done; \
	for f in $(SMALLPOOL_FILES); do \
	    echo "echo 'with a small crum budget ($(SMALLPOOL)):'; XU_TEST_SETTINGS='$(NOSYNC),$(SMALLPOOL)' ./$(BUILD_DIR)/engine_test '$(UNIT_DIR)/data/$$f'"; \
	done; \
	for f in $(NARROW_FILES); do \
	    echo "echo 'with a narrow fan-out ($(NARROW)):'; XU_TEST_SETTINGS='$(NOSYNC),$(NARROW)' ./$(BUILD_DIR)/engine_test '$(UNIT_DIR)/data/$$f'"; \
	done; \
	for f in $(REPLAY_FILES); do \
	    echo "echo 'replayed from the request log ($(REPLAY)):'; XU_TEST_RESTART=kill XU_TEST_SETTINGS='$(NOSYNC),$(REPLAY)' ./$(BUILD_DIR)/engine_test '$(UNIT_DIR)/data/$$f'"; \
	done
RUN_UNIT = { $(EXTRA_JOBS) $(UNIT_JOBS); } | sh tests/parallel.sh; status=$$?

# Shell fragment: report $status and exit with it.  Success means "no bugs
# detected"; only-expected failures (1) count as success with KNOWN_BUGS_OK=1.
VERDICT = case $$status in \
	0) echo "RESULT ($(BUILD_DIR)): PASS -- every test passed, no bugs detected"; \
	   exit 0;; \
	1) if [ "$(KNOWN_BUGS_OK)" = 1 ]; then \
	       echo "RESULT ($(BUILD_DIR)): PASS with KNOWN_BUGS_OK=1 --" \
	            "the only failures are expected ones (known bugs)"; \
	       exit 0; \
	   fi; \
	   echo "RESULT ($(BUILD_DIR)): FAIL -- all failures are expected (known bugs," \
	        "xfail); set KNOWN_BUGS_OK=1 to accept them"; \
	   exit 1;; \
	*) echo "RESULT ($(BUILD_DIR)): FAIL -- UNEXPECTED failures (FAIL, XPASS or errors)"; \
	   exit 2;; \
	esac

# Tests always run with every debugging switch and check on; with other
# DEBUG / CHECK settings 'unit' and 'check' re-run make with DEBUG=all
# CHECK=all.
ifeq ($(call areas_of,$(DEBUG) $(CHECK)),all)
unit: $(UNIT_PROGS)
	@$(RUN_UNIT); $(VERDICT)

# check: the smoke tests, the protocol tests (one job per data file) and
# xufe's sessions (tests/xufe/, one job per script).
check: EXTRA_JOBS = echo "./tests/smoke.sh $(BUILD_DIR) || exit 2"; \
	for f in $(PROTO_DIR)/data/*.txt; do \
	    echo "./$(PROTO_PROG) $(BUILD_DIR) '$$f'"; \
	done; \
	for f in tests/xufe/*.in; do \
	    echo "./tests/xufe/run.sh $(BUILD_DIR) '$$f' || exit 2"; \
	done;
check: all $(UNIT_PROGS) $(PROTO_PROG) $(BENCH_PROG)
	@$(CHECK_DEFAULT_BUILD)
	@$(CHECK_OPERATIONS); \
	$(RUN_UNIT); \
	if [ $$ops -ne 0 ]; then status=2; fi; \
	$(VERDICT)
else
unit check:
	@$(MAKE) --no-print-directory DEBUG=all CHECK=all $@
endif

# The default build: what a plain 'make' builds with this configuration's
# other settings (WORD_BITS, ADDRESS_BITS, PLACES, BLOCKSIZE, SANITIZE, CC),
# with the DEBUG and CHECK of the command line and the environment cleared.
# 'check' compiles it, so that it keeps compiling, and checks that it is the
# quiet build: no debugging output or checks, the directory without a
# -d<DEBUG>-c<CHECK> tag.
DEFAULT_MAKE = env -u DEBUG -u CHECK MAKEOVERRIDES= MAKEFLAGS= \
	$(MAKE) --no-print-directory -s -j$(shell getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4) \
	CC='$(CC)' WORD_BITS=$(WORD_BITS) ADDRESS_BITS=$(ADDRESS_BITS) PLACES=$(PLACES) \
	BLOCKSIZE=$(BLOCKSIZE) SANITIZE=$(SANITIZE)
QUIET_DIR = build/w$(WORD_BITS)-a$(ADDR_TAG)$(PLACES_TAG)$(BLOCK_TAG)$(SAN_TAG)
CHECK_DEFAULT_BUILD = $(DEFAULT_MAKE) all || exit 2; \
	got="$$($(DEFAULT_MAKE) build-dir) $$($(DEFAULT_MAKE) build-flags)"; \
	if [ "$$got" = "$(QUIET_DIR) -DDEBUG_ALL=0 -DCHECK_ALL=0" ]; then \
	    echo "PASS: the default build is the quiet one ($(QUIET_DIR))"; \
	else \
	    echo "FAIL: the default build is not the quiet one: $$got"; exit 2; \
	fi

build-dir:
	@echo '$(BUILD_DIR)'

build-flags:
	@echo '$(strip $(DBG_FLAGS))'

# The smoke and unit tests built with AddressSanitizer and
# UndefinedBehaviorSanitizer, in their own build directory.
sanitize:
	$(MAKE) SANITIZE=1 check

# clang's static analyzer over every source and unit-test file, with this
# configuration's flags (WORD_BITS, DEBUG, CHECK, ...), the files analyzed
# concurrently (tests/parallel.sh).  Any finding fails the target; its
# path is printed.  A false positive is answered in the code -- an assert()
# of the invariant the analyzer could not see, or a clearer construction --
# not by a suppression list.
ANALYZER ?= clang
analyze:
	@mkdir -p $(BUILD_DIR)
	@for f in $(SRC_DIR)/*.c $(UNIT_DIR)/*.c $(PROTO_DIR)/*.c $(BENCH_DIR)/*.c; do \
	    echo "$(ANALYZER) --analyze -Xanalyzer -analyzer-output=text $(CPPFLAGS) -I$(UNIT_DIR) -I$(BENCH_DIR) $(CSTD) -o /dev/null $$f"; \
	done | sh tests/parallel.sh >$(BUILD_DIR)/analyze.log 2>&1; \
	n=$$(grep -c ': warning:' $(BUILD_DIR)/analyze.log); \
	if [ "$$n" -ne 0 ] || grep -q ': error:' $(BUILD_DIR)/analyze.log; then \
	    cat $(BUILD_DIR)/analyze.log; \
	    echo "FAIL: $(ANALYZER) --analyze ($(BUILD_DIR)): $$n finding(s)"; exit 2; \
	fi; \
	echo "PASS: $(ANALYZER) --analyze ($(BUILD_DIR)): no findings"

# The local configurations of "before committing code" (CLAUDE.md) at once:
# check, WORD_BITS=32 check, check with the smallest and the largest block
# size and sanitize, each in its own build directory, and the static analyzer with both word sizes with DEBUG=all CHECK=all and
# with the default (quiet) build; their output printed in turn.
# KNOWN_BUGS_OK is passed through.
check-all:
	@printf '%s\n' \
	    "$(MAKE) --no-print-directory check KNOWN_BUGS_OK=$(KNOWN_BUGS_OK)" \
	    "$(MAKE) --no-print-directory WORD_BITS=32 check KNOWN_BUGS_OK=$(KNOWN_BUGS_OK)" \
	    "$(MAKE) --no-print-directory BLOCKSIZE=1024 check KNOWN_BUGS_OK=$(KNOWN_BUGS_OK)" \
	    "$(MAKE) --no-print-directory BLOCKSIZE=8192 check KNOWN_BUGS_OK=$(KNOWN_BUGS_OK)" \
	    "$(MAKE) --no-print-directory sanitize KNOWN_BUGS_OK=$(KNOWN_BUGS_OK)" \
	    "$(MAKE) --no-print-directory DEBUG=all CHECK=all analyze" \
	    "$(MAKE) --no-print-directory WORD_BITS=32 DEBUG=all CHECK=all analyze" \
	    "$(MAKE) --no-print-directory analyze" \
	| sh tests/parallel.sh

# Source coverage of the unit tests: every driver on its data files, the
# engine reruns included (RUN_UNIT), built with COVERAGE=1 and, as the
# tests are, DEBUG=all CHECK=all; the report
# covers src/.  Children that abort (the 'abort' cases) write no counts.
# The merged profile stays in the build directory, for line-by-line views:
#   xcrun llvm-cov show build/w64-anative-cov-dall-call/engine_test \
#       -instr-profile=build/w64-anative-cov-dall-call/coverage.profdata src/ndcuts.c
LLVM_PROFDATA ?= $(if $(shell command -v llvm-profdata 2>/dev/null),llvm-profdata,xcrun llvm-profdata)
LLVM_COV      ?= $(if $(shell command -v llvm-cov 2>/dev/null),llvm-cov,xcrun llvm-cov)
COV_DIR        = $(BUILD_DIR)/profiles

coverage:
	@$(MAKE) --no-print-directory COVERAGE=1 DEBUG=all CHECK=all covreport

# The previous run's raw profiles are emptied, not removed: the runtime
# merges into an empty file as into a new one.
covreport: $(UNIT_PROGS)
	@if [ "$(IS_CLANG)" != yes ] || [ -z "$(COVERAGE)" ]; then \
	    echo "coverage: needs clang (make coverage)" >&2; exit 1; fi
	@mkdir -p $(COV_DIR); \
	for f in $(COV_DIR)/*.profraw; do if [ -f "$$f" ]; then : >"$$f"; fi; done; \
	LLVM_PROFILE_FILE="$$(pwd)/$(COV_DIR)/unit-%m.profraw"; export LLVM_PROFILE_FILE; \
	{ $(RUN_UNIT); } >$(BUILD_DIR)/coverage-tests.log 2>&1; \
	echo "unit tests: status $$status (0 = all passed, 1 = only known bugs; log in $(BUILD_DIR)/coverage-tests.log)"
	@$(LLVM_PROFDATA) merge -sparse $(COV_DIR)/*.profraw -o $(BUILD_DIR)/coverage.profdata
	@$(LLVM_COV) report $(BUILD_DIR)/engine_test $(addprefix -object=,$(filter-out $(BUILD_DIR)/engine_test,$(UNIT_PROGS))) \
	    -instr-profile=$(BUILD_DIR)/coverage.profdata $(SRC_DIR)/*.c

# Linux builds in Docker.  check-linux runs 'make check' with gcc in a
# container of the host's own architecture (tests/Dockerfile.linux): gcc,
# glibc and Linux, at native speed.  32-bit addresses cannot be linked on
# current macOS, so check32 does the same in an i386 container
# (tests/Dockerfile.i386), which other hosts emulate -- slow, so it is run
# once per branch rather than per commit.  Both build the current working
# tree (copied, read-only mount) for WORD_BITS=32 and WORD_BITS=64; the
# images are built once and cached by Docker.  check-be does the same in a
# big-endian s390x container (tests/Dockerfile.s390x), also emulated, for
# the byte order of enf.enf's fixed-width fields (TODO 16).
DOCKER      ?= docker
I386_IMAGE  ?= xanadu-green-i386
LINUX_IMAGE ?= xanadu-green-linux
S390X_IMAGE ?= xanadu-green-s390x

# $(call docker-check,IMAGE,PLATFORM-FLAG,ADDRESS_BITS,LABEL)
define docker-check
	$(DOCKER) run --rm $(2) -v "$(CURDIR)":/src:ro $(1) sh -c '\
	    cp -R /src /xu && cd /xu && rm -rf build && status=0; \
	    for w in 32 64; do \
	        echo "=== gcc, $(4), WORD_BITS=$$w"; \
	        make -s CC=gcc WORD_BITS=$$w ADDRESS_BITS=$(3) \
	            KNOWN_BUGS_OK=$(KNOWN_BUGS_OK) check; s=$$?; \
	        if [ $$s -gt $$status ]; then status=$$s; fi; \
	    done; exit $$status'
endef

check-linux:
	$(DOCKER) build -q -t $(LINUX_IMAGE) -f tests/Dockerfile.linux tests
	$(call docker-check,$(LINUX_IMAGE),,,native Linux)

check32:
	$(DOCKER) build -q --platform linux/386 -t $(I386_IMAGE) -f tests/Dockerfile.i386 tests
	$(call docker-check,$(I386_IMAGE),--platform linux/386,32,i386 ADDRESS_BITS=32)

check-be:
	$(DOCKER) build -q --platform linux/s390x -t $(S390X_IMAGE) -f tests/Dockerfile.s390x tests
	$(call docker-check,$(S390X_IMAGE),--platform linux/s390x,,s390x big-endian)

large:
	KNOWN_BUGS_OK=$(KNOWN_BUGS_OK) python3 tools/large.py --tier $(or $(TIER),medium)

large-linux:
	$(DOCKER) build -q -t $(LINUX_IMAGE) -f tests/Dockerfile.linux tests
	$(DOCKER) run --rm -v "$(CURDIR)":/src:ro $(LINUX_IMAGE) sh -c '\
	    cp -R /src /xu && cd /xu && rm -rf build && \
	    KNOWN_BUGS_OK=$(KNOWN_BUGS_OK) CC=gcc python3 tools/large.py --tier $(or $(TIER),small) --json /tmp/large-results.json'

# compile_commands.json: clang's -MJ writes one database entry per
# compilation; each file is compiled once with -fsyntax-only and the same
# flags as the real build, and the entries are joined into a JSON array.
COMPDB_DIR := build/compdb

compdb:
ifneq ($(IS_CLANG),yes)
	$(error make compdb needs clang (-MJ); use CC=clang)
endif
	@rm -rf $(COMPDB_DIR) && mkdir -p $(COMPDB_DIR)
	@for f in $(SRC_DIR)/*.c $(UNIT_DIR)/*.c $(PROTO_DIR)/*.c $(BENCH_DIR)/*.c; do \
	    case $$f in $(UNIT_DIR)/*) inc=-I$(UNIT_DIR) ;; $(BENCH_DIR)/*) inc="-I$(UNIT_DIR) -I$(BENCH_DIR)" ;; *) inc= ;; esac; \
	    $(CC) $(CPPFLAGS) $$inc $(CFLAGS) -fsyntax-only \
	        -MJ $(COMPDB_DIR)/$$(basename $$f).json $$f || exit 1; \
	done
	@{ echo '['; cat $(COMPDB_DIR)/*.json | sed '$$ s/,[[:space:]]*$$//'; echo ']'; } \
	    > compile_commands.json
	@echo "wrote compile_commands.json ($$(ls $(COMPDB_DIR) | wc -l | tr -d ' ') files)"

known-bugs:
	python3 tools/known_bugs.py --check

# docs/operations.md: its table and examples are generated from the
# request table (src/init.c) and tests/unit/data/engine-operations.txt;
# make check fails if it is out of date (skipped where there is no python3,
# as in the Docker images).
operations:
	python3 tools/operations.py

# docs/tutorial/*.html: generated from docs/tutorial/src/*.md, figures by
# Graphviz (dot); the HTML is committed so that it can be read unbuilt.
tutorial:
	python3 tools/tutorial.py

CHECK_OPERATIONS = if command -v python3 >/dev/null 2>&1; then \
	    python3 tools/operations.py --check; ops=$$?; \
	    if [ $$ops -eq 0 ]; then echo "PASS: docs/operations.md is up to date"; fi; \
	else ops=0; echo "SKIP: docs/operations.md not checked (no python3)"; fi

# clang-format is not part of Apple's toolchain; fall back to the PyPI build.
CLANG_FORMAT ?= $(if $(shell command -v clang-format 2>/dev/null),clang-format,uvx clang-format)

format:
	$(CLANG_FORMAT) -i $(SRC_DIR)/*.c $(INC_DIR)/*.h $(UNIT_DIR)/*.c $(UNIT_DIR)/*.h \
	    $(PROTO_DIR)/*.c $(BENCH_DIR)/*.c $(BENCH_DIR)/*.h

# BUILD_DIR always starts with build/w (above); the case guards against an
# empty or changed value reaching rm -rf.
clean-config:
	@case "$(BUILD_DIR)" in build/w?*) rm -rf "$(BUILD_DIR)" && echo "removed $(BUILD_DIR)" ;; \
	    *) echo "clean-config: unexpected BUILD_DIR '$(BUILD_DIR)'" >&2; exit 1 ;; esac

clean:
	rm -rf build

distclean: clean
	rm -rf compile_commands.json .cache

-include $(wildcard $(OBJ_DIR)/*.d $(UNIT_OBJ_DIR)/*.d $(PROTO_OBJ_DIR)/*.d $(BENCH_OBJ_DIR)/*.d)
