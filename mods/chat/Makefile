EXTRA_LDLIBS += -lbud -lpthread
SRC = chat.c ux/chat_ui.cx

WASM_TARGETS = $(WASM_PATH)/chat.wasm $(WASM_PATH)/chat_fe.wasm
chat-src = ux/chat_fe.c ux/chat_ui.cx $(REPO_ROOT)/mods/common/site_wasm_app.c

include ../../build.mk

$(TARGET): $(SITE_UI_DEPS)

$(WASM_PATH)/chat_fe.wasm: $(WASM_PATH)/chat.wasm
	ln -sf chat.wasm $@
