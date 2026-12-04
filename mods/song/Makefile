EXTRA_LDLIBS += -lbud -lpitch -lstele -lhyle -lhyle-bud

include ../../external/libhyle-bud/hyle-bud-wasm.mk
WASM_TARGETS = $(WASM_PATH)/song.wasm $(WASM_PATH)/song_detail.wasm
song-src = ux/detail.cx $(HYLE_BUD_WASM_SRC) $(REPO_ROOT)/external/libpitch/src/music.c $(REPO_ROOT)/mods/common/site_wasm_app.c
song-cflags = $(HYLE_BUD_WASM_CFLAGS) -I$(REPO_ROOT)/external/libpitch/include -I$(REPO_ROOT)/mods/song/include

USE_SITE_UI = 1

include ../../build.mk

$(TARGET): ux/detail.cx.c

$(WASM_PATH)/song_detail.wasm: $(WASM_PATH)/song.wasm
	ln -sf song.wasm $@
