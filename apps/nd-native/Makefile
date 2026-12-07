_REPO_ROOT_DEFAULT != cd ../.. && pwd
REPO_ROOT ?= $(_REPO_ROOT_DEFAULT)

CC ?= cc
CFLAGS ?= -O2 -g -Wall -Wextra

BUILD_DIR = build
TARGET = nd-native

ND_UX_DIR = $(REPO_ROOT)/mods/nd/ux
ND_SEVEN_DIR = $(REPO_ROOT)/mods/nd/seven

include $(REPO_ROOT)/mods/nd/nd-common.mk

ND_UX_CX = $(ND_UX_CX_REL:%=$(ND_UX_DIR)/%)
ND_UX_SRCS = $(ND_UX_C_REL:%=$(ND_UX_DIR)/%) $(ND_UX_CX:.cx=.cx.c)
ND_SEVEN_SRCS = $(ND_SEVEN_CORE_REL:%=$(ND_SEVEN_DIR)/%) $(ND_SEVEN_SHADER_BASES:%=$(ND_SEVEN_DIR)/%.c)
EXTRA_SRCS = $(REPO_ROOT)/mods/common/ux/site_ui.c $(ND_COMMON_EXTRA_SRCS)

BARK_PREFIX ?= $(HOME)/.local

INCS = \
	-I$(REPO_ROOT)/lib/bud-lamina \
	$(ND_COMMON_INCS) \
	-I$(REPO_ROOT)/external/libbud/include \
	-I$(REPO_ROOT)/external/libhyle/include \
	-I$(REPO_ROOT)/external/libhyle-bud/include \
	-I$(REPO_ROOT)/external/libcorm/include \
	-I$(BARK_PREFIX)/include

DEFS = -DLAM_WEBGL_NATIVE -DLAM_NATIVE_CLIENT -DAXIL_WS_NATIVE -DAXIL_WS_TLS -DND_FIELD_MEMO_EXTERN

LIB_DIRS = \
	$(REPO_ROOT)/external/liblamina/lib \
	$(REPO_ROOT)/external/libbud/lib \
	$(REPO_ROOT)/external/libhyle-bud/lib \
	$(REPO_ROOT)/external/libcorm/lib \
	$(REPO_ROOT)/external/libstele/lib \
	$(REPO_ROOT)/external/libxylem/lib \
	$(BARK_PREFIX)/lib

LDFLAGS = $(LIB_DIRS:%=-L%) $(LIB_DIRS:%=-Wl,-rpath,%)
LDLIBS = -lbark -llamina -lbud -lhyle-bud -lcorm -lstele -lxylem -lxxhash -lpng \
	-lssl -lcrypto -lGL -lGLEW -lglfw -lEGL -lX11 -lm

BUD_LAMINA_LIB = $(REPO_ROOT)/lib/bud-lamina/libbud-lamina.a

APP_OBJ = $(BUILD_DIR)/main.o
UX_OBJS = $(ND_UX_SRCS:$(ND_UX_DIR)/%.c=$(BUILD_DIR)/ux/%.o)
SEVEN_OBJS = $(ND_SEVEN_SRCS:$(ND_SEVEN_DIR)/%.c=$(BUILD_DIR)/seven/%.o)
EXTRA_OBJS = $(EXTRA_SRCS:$(REPO_ROOT)/%.c=$(BUILD_DIR)/extra/%.o)

ALL_OBJS = $(APP_OBJ) $(UX_OBJS) $(SEVEN_OBJS) $(EXTRA_OBJS)
DEP_FLAGS = -MMD -MP

.PHONY: all clean bud-lamina

all: $(TARGET)

bud-lamina:
	$(MAKE) -C $(REPO_ROOT)/lib/bud-lamina

$(BUD_LAMINA_LIB): bud-lamina

$(TARGET): $(ALL_OBJS) $(BUD_LAMINA_LIB)
	$(CC) $(CFLAGS) -o $@ $(ALL_OBJS) $(BUD_LAMINA_LIB) $(LDFLAGS) $(LDLIBS)

.SUFFIXES:
_MPATH_DEF != for d in "${PREFIX}/share/ttypt/mk" "${BARK_PREFIX}/share/ttypt/mk" "${HOME}/.local/share/ttypt/mk" /usr/local/share/ttypt/mk /usr/share/ttypt/mk "$(REPO_ROOT)/external/libstele/mk"; do [ -f "$$d/cx.mk" ] && { printf '%s\n' "$$d"; break; }; done
MPATH ?= $(_MPATH_DEF)
include $(MPATH)/cx.mk

_GEN_DEPS != mkdir -p $(BUILD_DIR) && _tmp="$(BUILD_DIR)/srcs.mk.tmp.$$$$" && { \
	for f in $(ND_UX_SRCS); do o=$$(printf '%s' "$$f" | sed "s|^$(ND_UX_DIR)/|$(BUILD_DIR)/ux/|" | sed 's/\.c$$/.o/'); printf '%s: %s\n' "$$o" "$$f"; done; \
	for f in $(ND_SEVEN_SRCS); do o=$$(printf '%s' "$$f" | sed "s|^$(ND_SEVEN_DIR)/|$(BUILD_DIR)/seven/|" | sed 's/\.c$$/.o/'); printf '%s: %s\n' "$$o" "$$f"; done; \
	for f in $(EXTRA_SRCS); do o=$$(printf '%s' "$$f" | sed "s|^$(REPO_ROOT)/|$(BUILD_DIR)/extra/|" | sed 's/\.c$$/.o/'); printf '%s: %s\n' "$$o" "$$f"; done; \
} > "$$_tmp" && if cmp -s "$$_tmp" $(BUILD_DIR)/srcs.mk 2>/dev/null; then rm -f "$$_tmp"; else mv -f "$$_tmp" $(BUILD_DIR)/srcs.mk; fi && echo ok
-include $(BUILD_DIR)/srcs.mk /dev/null

$(BUILD_DIR)/main.o: main.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(DEP_FLAGS) $(DEFS) $(INCS) -c -o $@ main.c

$(UX_OBJS):
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(DEP_FLAGS) -Wno-unused-parameter -Wno-unused-function $(DEFS) $(INCS) -c -o $@ $(@:$(BUILD_DIR)/ux/%.o=$(ND_UX_DIR)/%.c)

$(SEVEN_OBJS):
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(DEP_FLAGS) -Wno-unused-parameter -Wno-unused-function $(DEFS) $(INCS) -c -o $@ $(@:$(BUILD_DIR)/seven/%.o=$(ND_SEVEN_DIR)/%.c)

$(EXTRA_OBJS):
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(DEP_FLAGS) -Wno-unused-parameter -Wno-unused-function $(DEFS) $(INCS) -c -o $@ $(@:$(BUILD_DIR)/extra/%.o=$(REPO_ROOT)/%.c)

ALL_OBJ_DEPS = $(ALL_OBJS:.o=.d)
-include $(ALL_OBJ_DEPS) /dev/null

clean:
	rm -rf $(BUILD_DIR) $(TARGET)
