EXTRA_LDLIBS += -lbud -lstele -lpitch -lhyle -lhyle-bud -laxil-hyle

include ../../external/libhyle-bud/hyle-bud-wasm.mk
WASM_TARGETS = $(WASM_PATH)/gig.wasm $(WASM_PATH)/gig_detail.wasm
gig-src = ux/detail.cx $(HYLE_BUD_WASM_SRC) $(REPO_ROOT)/external/libpitch/src/music.c $(REPO_ROOT)/mods/common/site_wasm_app.c
gig-cflags = $(HYLE_BUD_WASM_CFLAGS) -I$(REPO_ROOT)/mods/gig/include -I$(REPO_ROOT)/external/libpitch/include
WASM_EXTRA_DEPS = $(LIST_UX_DEPS)

USE_SITE_UI = 1

include ../../build.mk

$(WASM_PATH)/gig.wasm: $(LIST_UX_DEPS)

$(WASM_PATH)/gig_detail.wasm: $(WASM_PATH)/gig.wasm
	ln -sf gig.wasm $@

$(TARGET): $(LIST_UX_DEPS) ux/detail.cx.c ux/edit.cx.c
