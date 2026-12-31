# Amiga-Kickdown - Kickdown (ReAction Markdown editor), mdtohtml and mdtoguide
# Cross build with bebbo's amiga-gcc (m68k-amigaos-gcc) and NDK 3.2.

PREFIX  ?= /opt/amiga
CC      := $(PREFIX)/bin/m68k-amigaos-gcc
STRIP   := $(PREFIX)/bin/m68k-amigaos-strip
CPU     ?= -m68000
B       := build
O       := bin

# md4c (git submodule) works byte by byte: Latin-1 and UTF-8 pass unchanged
MD4C    := md4c/src
MD4CVER := $(shell git -C md4c describe --tags 2>/dev/null | sed 's/^release-//;s/^v//')
MDDEFS  := -DMD4C_USE_ASCII -I$(MD4C) '-DMD4C_VERSION_STR="$(MD4CVER)"'

# html.gadget (git submodule): its public headers, and the class with bitmap
# fonts, which comes with Kickdown
HTMLDIR := html_gadget
HTMLINC := $(HTMLDIR)/include

# shared tools (git submodule): catalogs, icons, Aminet archive, charcheck
DEVKIT  := amiga-devkit
ifeq ($(wildcard $(DEVKIT)/make/charcheck.mk),)
$(error $(DEVKIT) is missing: git submodule update --init)
endif
CATCOMP := $(DEVKIT)/tools/catcomp.py

CFLAGS  := $(CPU) -Os -noixemul -fno-common -Wall -Wextra -Wno-unused-parameter \
           -Wno-pointer-sign -I$(HTMLINC) -Isrc -I$(DEVKIT)/src $(MDDEFS)
MD4CFLAGS := $(CPU) -Os -noixemul -fno-common -DMD4C_USE_ASCII

CONVOBJ := $(B)/mdconv.o $(B)/md4c.o $(B)/md4c-html.o $(B)/entity_stub.o $(B)/fileio.o
EDITOBJ := $(B)/kickdown.o $(B)/gui.o $(B)/sync.o $(B)/highlight.o $(B)/settings.o $(B)/tooltypes.o $(B)/icontypes.o $(B)/prefswin.o $(B)/dialog.o $(B)/find.o $(B)/locale.o $(B)/format.o $(B)/mdformat.o $(B)/splash.o $(B)/printwin.o $(B)/imgpath.o $(CONVOBJ)
TOOLOBJ := $(B)/mdtohtml.o $(B)/mdtree.o $(B)/mdtree_dos.o $(CONVOBJ)
GUIDEOBJ := $(B)/mdtoguide.o $(B)/mdguide.o $(B)/natsort.o $(B)/mdtree.o $(B)/mdtree_dos.o $(CONVOBJ)

# translations: catalogs/<language>.ct -> bin/Catalogs/<language>/Kickdown.catalog
# (Kickdown finds them through PROGDIR:Catalogs, so bin/ works as it is)
LANGUAGES := $(basename $(notdir $(wildcard catalogs/*.ct)))
CATALOGS  := $(foreach l,$(LANGUAGES),$(O)/Catalogs/$(l)/Kickdown.catalog)

all: charcheck $(O)/Kickdown $(O)/mdtohtml $(O)/mdtoguide $(CATALOGS) $(O)/Classes/Gadgets/html.gadget

# the built-in strings; src/strings.h is in git, so building needs no Python
# as long as catalogs/Kickdown.cd is not changed
src/strings.h: catalogs/Kickdown.cd $(CATCOMP)
	python3 $(CATCOMP) header $< $@

$(O)/Catalogs/%/Kickdown.catalog: catalogs/%.ct catalogs/Kickdown.cd $(CATCOMP)
	@mkdir -p $(dir $@)
	python3 $(CATCOMP) catalog catalogs/Kickdown.cd $< $@

$(MD4C)/md4c.c $(HTMLINC)/gadgets/html.h:
	@echo "*** submodules are missing: git submodule update --init"; exit 1

$(B)/md4c.o: $(MD4C)/md4c.c $(MD4C)/md4c.h
	@mkdir -p $(B)
	$(CC) $(MD4CFLAGS) -c $< -o $@

$(B)/md4c-html.o: $(MD4C)/md4c-html.c $(MD4C)/md4c-html.h $(MD4C)/md4c.h
	@mkdir -p $(B)
	$(CC) $(MD4CFLAGS) -c $< -o $@

$(B)/%.o: src/%.c src/kickdown.h src/strings.h src/settings.h src/mdconv.h src/mdformat.h src/mdtree.h src/mdguide.h src/fileio.h $(MD4C)/md4c.c $(HTMLINC)/gadgets/html.h
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -c $< -o $@

$(B)/settings.o: $(DEVKIT)/src/tooltypes.h $(DEVKIT)/src/icontypes.h

# modules of the devkit: natural order, tool types
$(B)/natsort.o $(B)/tooltypes.o $(B)/icontypes.o: $(B)/%.o: $(DEVKIT)/src/%.c $(wildcard $(DEVKIT)/src/*.h)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -c $< -o $@

$(O)/Kickdown: $(EDITOBJ)
	@mkdir -p $(O)
	$(CC) $(CPU) -noixemul -Wl,-u,___stkinit -o $@.debug $(EDITOBJ)
	$(STRIP) -o $@ $@.debug

$(O)/mdtohtml: $(TOOLOBJ)
	@mkdir -p $(O)
	$(CC) $(CPU) -noixemul -Wl,-u,___stkinit -o $@.debug $(TOOLOBJ)
	$(STRIP) -o $@ $@.debug

$(O)/mdtoguide: $(GUIDEOBJ)
	@mkdir -p $(O)
	$(CC) $(CPU) -noixemul -Wl,-u,___stkinit -o $@.debug $(GUIDEOBJ)
	$(STRIP) -o $@ $@.debug

# html.gadget is built by its own Makefile, with our devkit (the submodule
# nested in it is not needed)
$(O)/Classes/Gadgets/html.gadget: $(wildcard $(HTMLDIR)/src/*.c $(HTMLDIR)/src/*.h $(HTMLDIR)/include/gadgets/*.h) $(HTMLDIR)/Makefile
	@mkdir -p $(B)/html_gadget $(dir $@)
	$(MAKE) -C $(HTMLDIR) PREFIX=$(PREFIX) DEVKIT=$(abspath $(DEVKIT)) \
		B=$(abspath $(B))/html_gadget O=$(abspath $(B))/html_gadget $(abspath $(B))/html_gadget/html.gadget
	cp $(B)/html_gadget/html.gadget $@

# Amiga sources and texts must be ISO-8859-1: "make charcheck" refuses UTF-8
# sequences (amiga-devkit/make/charcheck.mk).
# Not checked: README*.md, CLAUDE.md, tools/*.py, test/utf8.* (UTF-8) and the
# submodules.
LATIN1  := $(filter-out test/utf8.%,$(wildcard src/*.c src/*.h catalogs/* test/*.md test/*.html test/*.expected test/*.guide test/*.hl \
           package/* LICENSE Makefile))
include $(DEVKIT)/make/charcheck.mk

# host test of the conversion (Linux/macOS): test/<name>.md must give
# test/<name>.expected
test/hostconv: test/hostconv.c src/mdconv.c src/mdconv.h src/entity_stub.c $(MD4C)/md4c.c $(MD4C)/md4c-html.c
	cc -g -Wall -fsanitize=address,undefined -Isrc $(MDDEFS) -o $@ \
		test/hostconv.c src/mdconv.c src/entity_stub.c $(MD4C)/md4c.c $(MD4C)/md4c-html.c

# host test of the scroll synchronisation (src/sync.c with gadget stubs)
test/hostsync: test/hostsync.c test/hoststubs.h src/sync.c src/mdconv.c src/mdconv.h src/entity_stub.c $(MD4C)/md4c.c $(MD4C)/md4c-html.c
	cc -g -Wall -fsanitize=address,undefined -Isrc -Itest/hostinc $(MDDEFS) -o $@ \
		test/hostsync.c src/mdconv.c src/entity_stub.c $(MD4C)/md4c.c $(MD4C)/md4c-html.c

# host test of the syntax highlighting (src/highlight.c with stubs)
test/hosthl: test/hosthl.c src/highlight.c
	cc -g -Wall -fsanitize=address,undefined -Itest/hostinc -o $@ test/hosthl.c

# host test of the settings in tool types (src/settings.c and the
# devkit's icontypes.c with stubs)
TTSRC := $(DEVKIT)/src/tooltypes.c $(DEVKIT)/src/icontypes.c
test/hostset: test/hostset.c src/settings.c src/settings.h $(TTSRC) $(TTSRC:.c=.h)
	cc -g -Wall -Wno-unused-function -fsanitize=address,undefined -Itest/hostinc -I$(DEVKIT)/src -o $@ \
		test/hostset.c $(DEVKIT)/src/tooltypes.c

# host test of the formatting commands (src/mdformat.c)
test/hostfmt: test/hostfmt.c src/mdformat.c src/mdformat.h
	cc -g -Wall -Wextra -fsanitize=address,undefined -Isrc -o $@ test/hostfmt.c src/mdformat.c

# host test of the directory mode (src/mdtree.c with POSIX file functions)
test/hosttree: test/hosttree.c test/hostfs.c src/mdtree.c src/mdtree.h src/mdconv.c src/mdconv.h src/entity_stub.c $(MD4C)/md4c.c $(MD4C)/md4c-html.c
	cc -g -Wall -fsanitize=address,undefined -Isrc $(MDDEFS) -o $@ \
		test/hosttree.c test/hostfs.c src/mdtree.c src/mdconv.c src/entity_stub.c $(MD4C)/md4c.c $(MD4C)/md4c-html.c

# host test of the guides (src/mdguide.c); test/features.md must give
# test/features.guide
GUIDESRC := test/hostguide.c test/hostfs.c src/mdguide.c src/mdtree.c src/mdconv.c src/entity_stub.c \
            $(DEVKIT)/src/natsort.c $(MD4C)/md4c.c $(MD4C)/md4c-html.c
test/hostguide: $(GUIDESRC) src/mdguide.h src/mdtree.h src/mdconv.h
	cc -g -Wall -Wextra -fsanitize=address,undefined -Isrc -I$(DEVKIT)/src $(MDDEFS) -o $@ $(GUIDESRC)

CHECKS  := $(wildcard test/*.md)

check: test/hostconv test/hostsync test/hosthl test/hostset test/hostfmt test/hosttree test/hostguide
	@mkdir -p $(B)/test; fail=0; \
	for f in $(CHECKS); do n=$$(basename $$f .md); \
		if ./test/hostconv $$f test/template.html > $(B)/test/$$n.out && \
		   diff -u test/$$n.expected $(B)/test/$$n.out; then echo "ok   $$f"; \
		else echo "FAIL $$f"; fail=1; fi; \
		if ./test/hostsync $$f > $(B)/test/$$n.sync && ./test/hostsync $$f 500 > /dev/null; \
		then echo "ok   $$f (sync, $$(head -1 $(B)/test/$$n.sync))"; \
		else echo "FAIL $$f (sync)"; fail=1; fi; \
		if ./test/hosthl $$f > $(B)/test/$$n.hl && diff -u test/$$n.hl $(B)/test/$$n.hl; \
		then echo "ok   $$f (highlighting)"; else echo "FAIL $$f (highlighting)"; fail=1; fi; \
	done; \
	if ./test/hostset > $(B)/test/settings.out; then echo "ok   settings in tool types"; \
	else cat $(B)/test/settings.out; echo "FAIL settings in tool types"; fail=1; fi; \
	./test/hostfmt || fail=1; \
	rm -rf $(B)/test/tree; mkdir -p $(B)/test/tree; \
	./test/hosttree $(B)/test/tree || fail=1; \
	./test/hostguide test/features.md $(B)/test/features.guide && \
		diff -u test/features.guide $(B)/test/features.guide || fail=1; \
	rm -rf $(B)/test/guide; mkdir -p $(B)/test/guide; \
	./test/hostguide $(B)/test/guide || fail=1; \
	exit $$fail

# accept the current output as reference after an intended change
check-update: test/hostconv test/hosthl test/hostguide
	@for f in $(CHECKS); do n=$$(basename $$f .md); \
		./test/hostconv $$f test/template.html > test/$$n.expected && echo "updated test/$$n.expected"; \
		./test/hosthl $$f > test/$$n.hl && echo "updated test/$$n.hl"; \
	done; ./test/hostguide test/features.md test/features.guide

# sample icons of every style (icons/<Style>/*.info) and icons/preview.png
icons:
	python3 tools/icons.py

# Aminet archive dist/Kickdown.lha (+ Kickdown.readme), see tools/mkdist.py
dist: all
	python3 tools/mkdist.py

clean:
	rm -rf $(B) $(O) dist test/hostconv test/hostsync test/hosthl test/hostset test/hostfmt test/hosttree test/hostguide

.PHONY: all clean check check-update dist icons
