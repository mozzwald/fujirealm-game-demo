# FujiRealm Palm client (FN Realm): TCP through installed NioLib.
#
#   make                        build/FujiRealm.prc
#   make SERVER_HOST=my.host    bake another default server in (same variables
#                               as the other clients; the server can also be
#                               changed on the Palm)
#   make install FUJINET=ip     queue the .prc on FujiNet's SD card over WebDAV;
#                               the next HotSync installs it
#
# Uses palmdev-toolchain/palm-build and the current NioLib client archive.
# Shared game sources remain in the Lynx and Amiga client directories.

-include config.mk

SERVER_HOST ?= fujinet.online
HYBRID_SERVER_PORT ?= 9000
LOGIN_SERVER_PORT ?= 9010
NIO_LIB ?= $(HOME)/nio/fujinet-nio-lib
PALMDEV_TOOLCHAIN ?= $(HOME)/nio/palmdev-toolchain
PALMOS_SDK_VERSION ?= 3.5
# The wrapper must mount both this repository and the external NIO checkout.
NIO_WORKSPACE ?= $(shell python3 -c 'import os; print(os.path.commonpath([os.path.abspath(".."), os.path.abspath("$(NIO_LIB)")]))')
FUJINET ?= fujinet.local
# 2: four greys (any Palm OS 3.x device: III, IIIx, V, m100...);
# 1: the 1-bit tileset on the default black-and-white screen;
# 8: the Lynx's colour art on a colour Palm (OS 3.5 and later: IIIc, m505...).
# The .prc is also copied to build/FujiRealm-<depth>bpp.prc.
GFX_DEPTH ?= 2

APP := FujiRealm
NAME := "FN Realm"
CREATOR := ADFR

ART_JSON := ../lynx-client/art/lynx_tileset.json
GENERATED := build/art/palm_art.c build/art/palm_art.h build/icon.bmp \
	build/icon-small.bmp

# Paths passed to the build command use palm-build's /workspace mount.
CONTAINER_NIO := /workspace/$(shell realpath --relative-to="$(NIO_WORKSPACE)" "$(NIO_LIB)")

all: build/$(APP).prc
	@cp build/$(APP).prc build/$(APP)-$(GFX_DEPTH)bpp.prc
	@echo "$(APP).prc ($(GFX_DEPTH) bpp) -> $(SERVER_HOST):$(HYBRID_SERVER_PORT) (login $(LOGIN_SERVER_PORT))"

# Always rebuilt: the whole app compiles in seconds, and this way a changed
# SERVER_HOST or the transport checkout can never leave a stale binary.
build/$(APP).prc: $(GENERATED) FORCE
	"$(PALMDEV_TOOLCHAIN)/palm-build" --sdk $(PALMOS_SDK_VERSION) \
		--workspace "$(NIO_WORKSPACE)" --project "$(CURDIR)" -- \
		make --no-print-directory palm NIO_LIB="$(CONTAINER_NIO)" \
		PALMOS_SDK_VERSION=$(PALMOS_SDK_VERSION) SERVER_HOST=$(SERVER_HOST) \
		HYBRID_SERVER_PORT=$(HYBRID_SERVER_PORT) \
		LOGIN_SERVER_PORT=$(LOGIN_SERVER_PORT) GFX_DEPTH=$(GFX_DEPTH)

build/art/palm_art.c build/art/palm_art.h: tools/palm_art.py $(ART_JSON) \
		../lynx-client/tools/import_lynx_art.py
	python3 tools/palm_art.py build/art/palm_art.c build/art/palm_art.h

build/icon.bmp build/icon-small.bmp: tools/mkicon.py tools/palm_art.py $(ART_JSON)
	@mkdir -p build
	python3 tools/mkicon.py build/icon.bmp build/icon-small.bmp

# FujiNet's WebDAV can acknowledge the first PUT into an emptied folder
# without keeping the file, so read it back and retry until it matches.
install: build/$(APP).prc
	@for try in 1 2 3; do \
		curl -fsS -o /dev/null -T build/$(APP).prc \
			http://$(FUJINET)/dav/palm/install/$(APP).prc && sleep 2 && \
		curl -fsS -o build/readback.prc \
			'http://$(FUJINET)/files/download?path=/palm/install/$(APP).prc' && \
		cmp -s build/readback.prc build/$(APP).prc && \
		{ echo "Queued on $(FUJINET) (verified); HotSync the Palm to install it."; \
		  exit 0; }; \
		echo "Upload not kept, retrying..."; \
	done; echo "Could not queue $(APP).prc on $(FUJINET)"; exit 1

clean:
	rm -rf build

# ---- Inside the Palm toolchain image ---------------------------------
# Keep every generated NIO object inside this app's ignored build directory.
NIO_BUILD := $(CURDIR)/build/nio-sdk-$(PALMOS_SDK_VERSION)
NIO_CLIENT := $(NIO_BUILD)/libniolib-client.a
SHARED := ../lynx-client/src
CC := m68k-palmos-gcc
CFLAGS := -Os -Wall -Werror -palmos$(PALMOS_SDK_VERSION) -Isrc -I$(SHARED) -I../amiga-client/src \
	-Ibuild/art -I$(NIO_LIB)/include/palmos -I$(NIO_LIB)/include \
	"-DAPP_CREATOR='$(CREATOR)'" \
	-D'SERVER_HOST="$(SERVER_HOST)"' -DHYBRID_SERVER_PORT=$(HYBRID_SERVER_PORT) \
	-DLOGIN_SERVER_PORT=$(LOGIN_SERVER_PORT) -DGFX_DEPTH=$(GFX_DEPTH)
SOURCES := src/$(APP).c src/gfx.c src/net.c \
	$(SHARED)/bootstrap.c $(SHARED)/rt_state.c $(SHARED)/predict.c \
	$(SHARED)/dlgmodal.c ../amiga-client/src/identity.c

palm:
	$(MAKE) -C "$(NIO_LIB)" -f makefiles/palmos-shared.mk \
		B="$(NIO_BUILD)" "$(NIO_CLIENT)" PALMOS_SDK_VERSION=$(PALMOS_SDK_VERSION)
	mkdir -p build/rsc build/obj
	rm -f build/obj/*.o
	@for f in $(SOURCES); do \
		$(CC) $(CFLAGS) -c $$f -o build/obj/$$(basename $$f .c).o || exit 1; \
	done
	@mkdir -p build/nio-check
	rm -f build/nio-check/*.o
	cd build/nio-check && m68k-palmos-ar x "$(NIO_CLIENT)"
	sh tools/check_segments.sh build/obj/*.o build/nio-check/*.o
	$(CC) $(CFLAGS) -Wl,-Map,build/$(APP).map -o build/$(APP) build/obj/*.o $(NIO_CLIENT)
	m68k-palmos-size build/$(APP) | awk 'NR == 2 && $$1 >= 32768 { print "Palm code segment exceeds 32 KB"; exit 1 }'
	cd build/rsc && rm -f *.bin && pilrc -q -I ../../src -I .. ../../src/$(APP).rcp .
	build-prc -n $(NAME) -c $(CREATOR) -o build/$(APP).prc build/$(APP) build/rsc/*.bin
	m68k-palmos-size build/$(APP)

.PHONY: all install clean palm FORCE

# Native tests exercise the actual transport adapter against scripted NIO calls.
HOST_CC ?= cc
test:
	mkdir -p build/tests
	$(HOST_CC) -std=c99 -Wall -Wextra -Werror -Itests/stubs -Isrc \
		-I$(NIO_LIB)/include src/net.c tests/net_test.c -o build/tests/net_test
	build/tests/net_test

.PHONY: test
