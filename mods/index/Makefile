EXTRA_LDLIBS += -lbud -lhyle-bud -Wl,--no-as-needed -lhyle-source -Wl,--as-needed
EXTRA_LDLIBS-OpenBSD += -liconv

include ../../external/libhyle-bud/hyle-bud-wasm.mk
WASM_TARGETS = $(WASM_PATH)/list.wasm $(WASM_PATH)/list_fe.wasm
list-src = ux/list_fe.c $(HYLE_BUD_WASM_SRC) $(REPO_ROOT)/mods/common/site_wasm_app.c
list-cflags = $(HYLE_BUD_WASM_CFLAGS) -I$(REPO_ROOT)/mods/index/include
WASM_EXTRA_DEPS = $(LIST_UX_DEPS)

SRC = index.c ux/home.cx

USE_SITE_UI = 1

include ../../build.mk

$(WASM_PATH)/list.wasm: $(LIST_UX_DEPS)

$(WASM_PATH)/list_fe.wasm: $(WASM_PATH)/list.wasm
	ln -sf list.wasm $@

$(TARGET): $(LIST_UX_DEPS)
