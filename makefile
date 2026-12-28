#
# FILE            makefile
#
# AUTHOR          Ken Zangelin
#
# Copyright 2026 Seamware
# SPDX-License-Identifier: Apache-2.0
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#
LIB_SO        = libcorJsonld.so
LIB           = libcorJsonld.a
CC            = gcc
INCLUDE       = -I..
DFLAGS        =
#
# EXTRA_CFLAGS - the hook for a caller that needs to ADD flags to this build.
#
# Not DFLAGS. DFLAGS is a plain variable, so `make DFLAGS=...` REPLACES it -
# the command line beats the makefile - and a `DFLAGS +=` inside the makefile is
# ignored along with it, because += never appends to a command-line variable. A
# caller reaching for DFLAGS to add one flag therefore drops every default this
# lib sets for itself. DFLAGS is empty here today, so nothing is lost yet; the
# first -D added to it would be, silently. corNgsild lost -DANSI and
# -DCOR_WITH_ICU that way and compiled the wrong collation path under coverage.
#
# EXTRA_CFLAGS is appended LAST, so a caller's -O0 / -Wno-error also win over the
# -O2 / -Werror here, which is what an instrumented build needs.
#
CFLAGS        = -O2 -Wall -Werror -fPIC -fstack-protector-all $(DFLAGS) $(INCLUDE) -MMD -MP $(EXTRA_CFLAGS)
LIB_SOURCES   = corJsonld.c          \
                corLdInit.c          \
                corLdContextParse.c  \
                corLdExpand.c        \
                corLdCompact.c       \
                corLdExpandTree.c    \
                corLdCompactTree.c   \
                corLdPrefixExpand.c  \
                corLdCoreLookup.c    \
                corLdCache.c         \
                corLdDownload.c      \
                corLdIdGen.c         \
                corLdUrlResolve.c

#
# BUILD - which flavour of build this is, and where its objects live.
#
# Objects used to sit next to their sources, one set for every flavour, and that
# is a silent-wrong-answer machine: `make coverage` leaves instrumented objects
# behind, a later ordinary build finds them NEWER than the sources and relinks
# them into a binary that calls itself ordinary. Nothing warns. One directory
# per flavour means the two cannot be confused.
#
# A plain variable and not a target-specific one on purpose: target-specific
# variables (`debug: CFLAGS += -g`) are not visible when the makefile is parsed,
# so a directory derived from them would be the same directory for every target.
#
BUILD        ?= debug
OBJDIR       := obj/$(BUILD)

ifeq ($(BUILD),debug)
CFLAGS       += -g -DDEBUG
endif

LIB_OBJS      = $(addprefix $(OBJDIR)/,$(LIB_SOURCES:.c=.o))
DEPS          = $(LIB_OBJS:.o=.d) $(TEST_OBJECTS:.o=.d)

#
# $(OBJDIR)/.flags - the flags these objects were built with.
#
# The directory separates the flavours; this catches a change WITHIN one. A
# caller adding EXTRA_CFLAGS changes the compile line and nothing else: sources
# are untouched, objects stay newer than them, and make rebuilds nothing. The
# stamp is rewritten only when the flags actually differ, so its timestamp moves
# exactly when a rebuild is due, and every object depends on it.
#
FLAGSTAMP    := $(OBJDIR)/.flags

SO_LDFLAGS    = -L../corAlloc -L../corJson -L../corTree -L../corBase -L../corLog -L../corHash
SO_LIBS       = -lcorAlloc -lcorJson -lcorTree -lcorBase -lcorLog -lcorHash -lpthread
SO_RPATH      = -Wl,-rpath,'$$ORIGIN/../corAlloc:$$ORIGIN/../corJson:$$ORIGIN/../corTree:$$ORIGIN/../corBase:$$ORIGIN/../corLog:$$ORIGIN/../corHash'

LIBS          = ../corAlloc/libcorAlloc.a ../corJson/libcorJson.a ../corTree/libcorTree.a ../corBase/libcorBase.a ../corLog/libcorLog.a ../corHash/libcorHash.a -lpthread

#
# corJsonldTest - the unit tests: test/<source>Test.c, one per source file, and the runner every cor library uses for its
# own (../corBase/corUnitTest.c - in no archive). `make test` builds and runs them; they stay in obj/.
#
TEST          = $(OBJDIR)/corJsonldTest
TEST_SOURCES  = $(wildcard test/*Test.c)
TEST_OBJECTS  = $(TEST_SOURCES:%.c=$(OBJDIR)/%.o) $(OBJDIR)/test/corUnitTest.o
TEST_DIRS     = ../corHash ../corJson ../corTree ../corAlloc ../corLog ../corBase
TEST_ARCHIVES = $(foreach d,$(TEST_DIRS),$(d)/lib$(notdir $(d)).a)
TEST_LIBS     = -lm -lpthread $(TEST_LDFLAGS)

#
# The mocks - test/mocks.h names the system's functions that a test can replace: the linker sends the calls to them
#
ifeq ($(shell uname -s),Linux)
TEST_SOURCES += test/mocks.c
MOCKS         = $(shell awk -F', *' '/^COR_MOCK/ { print $$2 }' test/mocks.h)
TEST_LIBS    += $(MOCKS:%=-Wl,--wrap=%)
endif

#
# The artefacts are built per flavour and then STAGED to the repo root, where
# every consumer expects them. Unconditionally: the root copy is the last build
# whatever it was, and a stale one cannot survive a flavour switch. Comparing
# timestamps here would reintroduce the very bug the object directories fix -
# obj/debug/libX.a can easily be older than a libX.a left behind by a coverage
# build, and `cp` would then be skipped.
#
all: $(OBJDIR)/$(LIB_SO) $(OBJDIR)/$(LIB)
						@cp -f $(OBJDIR)/$(LIB) $(LIB)
						@cp -f $(OBJDIR)/$(LIB_SO) $(LIB_SO)

$(FLAGSTAMP): FORCE
						@mkdir -p $(OBJDIR)
						@echo '$(CC) $(CFLAGS)' | cmp -s - $@ 2>/dev/null || echo '$(CC) $(CFLAGS)' > $@

FORCE:

clean:
						rm -rf obj
						#
						# ...and the legacy in-tree artefacts. Objects live under obj/ now, but a tree
						# built before that still has .o/.d beside its sources - and, worse, .gcno:
						# gcovr reads those and reports a file nobody compiled as entirely unexecuted,
						# which once moved the published figure by three points.
						#
						rm -f *.o *.d *.gcno *.gcda
						rm -f *.o
						rm -f *.a
						rm -f *~
						rm -f *.so

$(TEST): $(TEST_OBJECTS) $(OBJDIR)/$(LIB)
	$(CC) -o $@ $(TEST_OBJECTS) $(OBJDIR)/$(LIB) $(TEST_ARCHIVES) $(TEST_LIBS)

$(OBJDIR)/test/corUnitTest.o: ../corBase/corUnitTest.c $(OBJDIR)/.flags
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -c $< -o $@

#
# test            the unit tests; T="<text> ..." - only those with the text in their name: make test T=<text>
# test-san        under the address and undefined-behaviour sanitizers
# test-valgrind   under valgrind: an error or a leak fails the test it is in
# coverage        the lines each source file has, and how many of them the tests ran - in the library, or in the copy a
#                 test has when it #includes the source for its static functions
#
test: $(TEST)
	$(TEST) $(T)

test-san:
	$(MAKE) BUILD=san EXTRA_CFLAGS="$(EXTRA_CFLAGS) -DCOR_T_ON -g -U_FORTIFY_SOURCE -fsanitize=address,undefined -fno-sanitize-recover=undefined" \
	        TEST_LDFLAGS="-fsanitize=address,undefined" obj/san/corJsonldTest
	obj/san/corJsonldTest $(T)

test-valgrind: $(TEST)
	COR_TREE_HEAP=malloc valgrind -q --leak-check=full --errors-for-leak-kinds=definite,indirect --error-exitcode=9 $(TEST) $(T)

coverage:
	@rm -rf obj/cov/*.gcda obj/cov/test/*.gcda
	$(MAKE) BUILD=cov EXTRA_CFLAGS="$(EXTRA_CFLAGS) -DCOR_T_ON --coverage -O0" TEST_LDFLAGS=--coverage obj/cov/corJsonldTest
	obj/cov/corJsonldTest > obj/cov/test.log || { cat obj/cov/test.log; exit 1; }
	@for f in $(LIB_SOURCES); do                                                                                \
	   { gcov -n -o obj/cov $$f; gcov -n -o obj/cov/test/$$(basename $$f .c)Test.o test/$$(basename $$f .c)Test.c; } 2> /dev/null | \
	   grep -A1 "^File '\(.*/\)\?$$f'" | sed -n "s/^Lines executed:\([0-9.]*\)% of \([0-9]*\)/\1 \2 $$f/p" |  \
	   sort -n | tail -1;                                                                                       \
	 done | sort -n | awk '{ hit += $$1 * $$2 / 100; all += $$2; printf "%6.1f %%  %4d  %s\n", $$1, $$2, $$3 }    \
	                       END { printf "%6.1f %%  %4d  all\n", 100 * hit / all, all }'

#
# arm64-test - the unit tests built for aarch64 and run under QEMU (packages gcc-aarch64-linux-gnu and
# qemu-user). Objects AND archives under obj/arm64 - the test target alone, so nothing is staged: the
# top-level library is what every sibling links, and an aarch64 one there breaks the next x86 build of
# all of them.
#
ARM64_CC      = aarch64-linux-gnu-gcc

arm64-test:
	for d in $(TEST_DIRS); do $(MAKE) -C $$d BUILD=arm64 CC=$(ARM64_CC) obj/arm64/lib$$(basename $$d).a || exit 1; done
	$(MAKE) BUILD=arm64 CC=$(ARM64_CC) TEST_ARCHIVES="$(foreach d,$(TEST_DIRS),$(d)/obj/arm64/lib$(notdir $(d)).a)" obj/arm64/corJsonldTest
	qemu-aarch64 -L /usr/aarch64-linux-gnu obj/arm64/corJsonldTest

install:    all

di:         install

ci:         clean install

#
# The staged artefacts are targets in their own right, so a caller can ask for
# `make libcorX.a` and get the current flavour's archive copied into place. The
# coverage target does exactly that, by name.
#
$(LIB): $(OBJDIR)/$(LIB)
						@cp -f $< $@

$(LIB_SO): $(OBJDIR)/$(LIB_SO)
						@cp -f $< $@

$(OBJDIR)/$(LIB):	$(LIB_OBJS)
						ar r $@ $(LIB_OBJS)
						ranlib $@

$(OBJDIR)/$(LIB_SO):	$(LIB_OBJS)
						$(CC) -shared $(LIB_OBJS) -o $@ $(SO_LDFLAGS) $(SO_LIBS) $(SO_RPATH)


$(OBJDIR)/%.o: %.c $(FLAGSTAMP)
						@mkdir -p $(@D)
						$(CC) $(CFLAGS) -c $< -o $@

%.i: %.c
						$(CC) $(CFLAGS) -c $^ -E > $@

-include $(DEPS)

.PHONY: arm64-test test test-san test-valgrind coverage
