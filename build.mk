REPO_ROOT != cd ../.. && pwd
V ?= 0
_MPATH_DEF != for d in "${PREFIX}/share/ttypt/mk" "${HOME}/.local/share/ttypt/mk" /usr/local/share/ttypt/mk /usr/share/ttypt/mk "$(REPO_ROOT)/external/libstele/mk"; do [ -f "$$d/portable.mk" ] && { printf '%s\n' "$$d"; break; }; done
MPATH ?= $(_MPATH_DEF)
NEED_WASI_CC := 1
add-prefix-glob ?= ${REPO_ROOT}/external/*
include $(MPATH)/portable.mk

MOD_NAME != basename "$$(pwd)"
MOD_OUT_DIR ?=
TARGET_AUTO != case "$$(pwd)" in */modules/*) printf '%sbe/nd_%s.%s\n' "$(MOD_OUT_DIR)" "$$(basename "$$(pwd)")" "${SO}";; *) printf '%s%s.%s\n' "$(MOD_OUT_DIR)" "$$(basename "$$(pwd)")" "${SO}";; esac
SRC_AUTO != case "$$(pwd)" in */modules/*) printf 'be/nd_%s.c\n' "$$(basename "$$(pwd)")";; *) printf '%s.c\n' "$$(basename "$$(pwd)")";; esac
PICFLAGS-Unix = -fPIC
PICFLAGS = ${PICFLAGS-${SYS}}

WASM_ONLY ?=
TARGET-WASM_ONLY-1 =
TARGET-WASM_ONLY-0 = $(TARGET_AUTO)
TARGET-WASM_ONLY- = $(TARGET_AUTO)
TARGET ?= ${TARGET-WASM_ONLY-${WASM_ONLY}}
SRC ?= $(SRC_AUTO)
MAKEFILE_DEPS = Makefile $(REPO_ROOT)/build.mk

CC ?= clang

PROFILE ?= dev
CFLAGS-PROFILE-release = -O2 -DNDEBUG $(PICFLAGS)
CFLAGS-PROFILE-dev = -g -O0 $(PICFLAGS)
CFLAGS-PROFILE- = -g -O0 $(PICFLAGS)
CFLAGS += ${CFLAGS-PROFILE-${PROFILE}}

CFLAGS += -I$(REPO_ROOT)/include -I$(REPO_ROOT)/mods/common -I$(REPO_ROOT)/mods/common/ux
CFLAGS += $(EXTRA_CFLAGS)

LDFLAGS += -shared
LDFLAGS-RPATH != if [ "$(uname)" = "Linux" ]; then for d in $(add-prefix-dirs); do printf '%s ' "-Wl,-rpath-link,$$d/lib"; done; fi
LDFLAGS += $(LDFLAGS-RPATH)

LDLIBS += -laxil -lcorm
LDLIBS += $(EXTRA_LDLIBS)
LDLIBS += $(EXTRA_LDLIBS-$(uname))

USE_SITE_UI      ?= 0
_SITE_UI_SRC-1    = $(REPO_ROOT)/mods/common/ux/site_ui.c
MODULE_EXTRA_SRC ?= $(_SITE_UI_SRC-$(USE_SITE_UI))

# Ensure `all` is the first (default) target in both GNU Make and BSD make before
# included *.mk files define auxiliary targets such as check-wasm.
all:

CX ?= $(REPO_ROOT)/external/libbud/bin/cx
ISO_WASM_AUDIT_FLAGS ?= \
	--allow-exports=$(REPO_ROOT)/external/libbud/wasm-allowed-exports.lst \
	--allow-exports=$(REPO_ROOT)/external/libxylem/wasm-allowed-exports.lst \
	--forbid-imports='corm_|source_|axil_|hyle_source|XY_|xy_call'
include $(MPATH)/iso.mk
include $(MPATH)/cx.mk

SRC_C = ${SRC:.cx=.cx.c}

SITE_UI_DEPS = $(REPO_ROOT)/mods/common/ux/site_ui.c \
	$(REPO_ROOT)/mods/common/ux/site_ui.h \
	$(REPO_ROOT)/mods/common/ux/site_cx.h \
	$(REPO_ROOT)/mods/common/ux/site_paths.c \
	$(REPO_ROOT)/mods/common/ux/site_layout.cx.c \
	$(REPO_ROOT)/mods/common/ux/site_forms.cx.c \
	$(REPO_ROOT)/mods/common/ux/site_media.cx.c \
	$(REPO_ROOT)/mods/common/ux/site_page.c \
	$(REPO_ROOT)/mods/common/ux/site_chrome.cx.c \
	$(REPO_ROOT)/mods/common/ux/site_chrome.h \
	$(REPO_ROOT)/mods/common/viewer_zoom.h

LIST_UX_DEPS = $(REPO_ROOT)/mods/index/ux/list.c \
	$(REPO_ROOT)/mods/index/ux/list_state.h \
	$(REPO_ROOT)/mods/index/ux/list_query.c \
	$(REPO_ROOT)/mods/index/ux/list_filters.cx.c \
	$(REPO_ROOT)/mods/index/ux/list_layout.cx.c \
	$(REPO_ROOT)/mods/index/ux/list_json.c \
	$(REPO_ROOT)/mods/index/ux/list_render.cx.c

WASM_PATH ?= $(REPO_ROOT)/htdocs
WASI_SYSROOT ?=
WASM_TARGETS ?=
WASM_EXTRA_DEPS ?=
CX_HEADERS ?=
-src ?=
-cflags ?=
-opt-cflags ?=
-ldflags ?=
-wasm-allowed ?=

WASM_CFLAGS-PROFILE-release = -O3 -fno-math-errno -ffunction-sections -fdata-sections -DNDEBUG -D__wasm__ --target=wasm32-wasi -fvisibility=hidden
WASM_CFLAGS-PROFILE-dev = -Os -fno-math-errno -ffunction-sections -fdata-sections -DNDEBUG -D__wasm__ --target=wasm32-wasi -fvisibility=hidden
WASM_CFLAGS-PROFILE- = -Os -fno-math-errno -ffunction-sections -fdata-sections -DNDEBUG -D__wasm__ --target=wasm32-wasi -fvisibility=hidden
WASM_CFLAGS-PROFILE-debug = -g -O0 -D__wasm__ --target=wasm32-wasi -fvisibility=hidden
WASM_CFLAGS  := ${WASM_CFLAGS-PROFILE-${PROFILE}}
WASM_STRIP-PROFILE-debug =
WASM_STRIP-PROFILE-dev = -Wl,--strip-debug
WASM_STRIP-PROFILE- = -Wl,--strip-debug
WASM_STRIP-PROFILE-release = -Wl,--strip-debug
WASM_LDFLAGS := -mexec-model=reactor \
                -Wl,--gc-sections \
                -Wl,--no-entry \
                ${WASM_STRIP-PROFILE-${PROFILE}} \
                -Wl,--export=malloc \
                -Wl,--export=free \
                -Wl,--export=_initialize
# No --allow-undefined: host imports must be declared with an explicit
# import_module (ISO_IMPORT); anything else is a link error instead of a
# silent `env.*` import the browser host would have to stub.
WASM_COMMON_SRC = \
	$(REPO_ROOT)/external/libbud/src/libbud.c \
	$(REPO_ROOT)/external/libbud/src/bud_tpl.c \
	$(REPO_ROOT)/external/libbud/src/bud_render.c \
	$(REPO_ROOT)/external/libbud/src/bud_runtime.c \
	$(REPO_ROOT)/external/libbud/src/bud_json.c \
	$(REPO_ROOT)/external/libbud/src/bud_reconcile.c \
	$(REPO_ROOT)/external/libstele/src/stele_wasm_kernel.c \
	$(REPO_ROOT)/external/libstele/src/stele_event.c \
	$(REPO_ROOT)/external/libstele/src/stele_wq.c \
	$(REPO_ROOT)/external/libstele/src/stele_job.c \
	$(REPO_ROOT)/mods/common/ux/site_ui.c
WASM_COMMON_CFLAGS = -I$(REPO_ROOT)/include -I$(REPO_ROOT)/mods/common -I$(REPO_ROOT)/mods/common/ux -I$(REPO_ROOT)/external/libstele/include -I$(REPO_ROOT)/external/libbud/include
WASM_OBJ_ROOT != printf '/tmp/site_wasm_objs_%s\n' "$$(printf '%s' '$(REPO_ROOT)' | cksum | cut -d' ' -f1)"

WASM_BUILD_TARGET != set -- $(WASM_TARGETS); echo "$$1"
WASM_PRIMARY_NAME != set -- $(WASM_TARGETS); [ -n "$$1" ] && basename "$$1" .wasm || true
WASM_SRC_ALL       = $($(WASM_PRIMARY_NAME)-src)
WASM_MOD_SRC_C     = $(WASM_SRC_ALL:.cx=.cx.c)

# BSD/GNU portable: keep `all` as first target
all: dirs $(TARGET) $(WASM_TARGETS)

# asset version — generated by mods/common (portable, not default goal)
VERSION_GEN ?= $(REPO_ROOT)/mods/common/ux/version.gen.h
$(VERSION_GEN): $(REPO_ROOT)/htdocs/styles.css $(REPO_ROOT)/htdocs/hyle.css $(REPO_ROOT)/htdocs/stele-client.js $(REPO_ROOT)/htdocs/bud-cap.js $(REPO_ROOT)/htdocs/hyle-cap.js $(REPO_ROOT)/scripts/gen-asset-version.sh
	@sh $(REPO_ROOT)/scripts/gen-asset-version.sh

_WASM_OPT-debug =
_WASM_OPT-$(PROFILE) ?= $($(WASM_PRIMARY_NAME)-opt-cflags)
WASM_OPT_CFLAGS = $(_WASM_OPT-$(PROFILE))
WASM_MOD_CFLAGS = $($(WASM_PRIMARY_NAME)-cflags) $(WASM_COMMON_CFLAGS) $(EXTRA_CFLAGS) $(WASM_CFLAGS) $(WASM_OPT_CFLAGS)

WASM_HAVE_WASI != if [ -z "$(WASM_SRC_ALL)" ]; then echo 0; elif printf '\043include <stdlib.h>\nint main(void){return 0;}\n' | $(WASI_CC) $(WASM_CFLAGS) -x c - -c -o /dev/null >/dev/null 2>&1; then echo 1; else echo 0; fi

WASM_COMMON_KEY != if [ "$(WASM_HAVE_WASI)" = "1" ]; then printf '%s' '$(WASM_COMMON_CFLAGS) $(WASM_CFLAGS)' | cksum | cut -d' ' -f1; fi
WASM_MOD_KEY    != if [ "$(WASM_HAVE_WASI)" = "1" ]; then printf '%s' '$(WASM_MOD_CFLAGS) $(WASM_MOD_SRC_C)' | cksum | cut -d' ' -f1; fi
WASM_COMMON_DIR  = $(WASM_OBJ_ROOT)/common_$(WASM_COMMON_KEY)
WASM_MOD_DIR     = $(WASM_OBJ_ROOT)/$(MOD_NAME)_$(WASM_PRIMARY_NAME)_$(WASM_MOD_KEY)

_WASM_RULES_MK != if [ "$(WASM_HAVE_WASI)" != "1" ]; then echo /dev/null; else \
	mk="$(WASM_MOD_DIR)/rules.mk"; \
	mkdir -p "$(WASM_MOD_DIR)"; \
	{ \
		c_objs=""; r_objs=""; u_objs=""; l_objs=""; \
		for s in $(WASM_COMMON_SRC); do \
			rel=$$(printf '%s' "$$s" | sed "s|^$(REPO_ROOT)/||" | sed 's/\.c$$/.o/'); \
			o="$(WASM_COMMON_DIR)/$$rel"; \
			c_objs="$$c_objs $$o"; \
			printf '%s: %s\n' "$$o" "$$s"; \
		done; \
		for s in $(WASM_MOD_SRC_C); do \
			case "$$s" in \
				"$(REPO_ROOT)/"*) rel=$$(printf '%s' "$$s" | sed "s|^$(REPO_ROOT)/||" | sed 's/\.c$$/.o/'); o="$(WASM_MOD_DIR)/_r/$$rel"; r_objs="$$r_objs $$o";; \
				../*) rel=$$(printf '%s' "$$s" | sed 's|^\.\./||' | sed 's/\.c$$/.o/'); o="$(WASM_MOD_DIR)/_u/$$rel"; u_objs="$$u_objs $$o";; \
				*) rel=$$(printf '%s' "$$s" | sed 's/\.c$$/.o/'); o="$(WASM_MOD_DIR)/$$rel"; l_objs="$$l_objs $$o";; \
			esac; \
			printf '%s: %s\n' "$$o" "$$s"; \
		done; \
		printf 'WASM_COMMON_OBJS =%s\n' "$$c_objs"; \
		printf 'WASM_MOD_OBJS_R =%s\n' "$$r_objs"; \
		printf 'WASM_MOD_OBJS_U =%s\n' "$$u_objs"; \
		printf 'WASM_MOD_OBJS_L =%s\n' "$$l_objs"; \
		printf 'WASM_MOD_OBJS = $$(WASM_MOD_OBJS_R) $$(WASM_MOD_OBJS_U) $$(WASM_MOD_OBJS_L)\n'; \
	} > "$$mk.tmp.$$$$"; \
	if cmp -s "$$mk.tmp.$$$$" "$$mk" 2>/dev/null; then rm -f "$$mk.tmp.$$$$"; else mv -f "$$mk.tmp.$$$$" "$$mk"; fi; \
	echo "$$mk"; \
fi

WASM_COMMON_OBJS ?=
WASM_MOD_OBJS_R  ?=
WASM_MOD_OBJS_U  ?=
WASM_MOD_OBJS_L  ?=
WASM_MOD_OBJS    ?=
-include $(_WASM_RULES_MK) /dev/null

_SITE_UI_OBJ-1 = $(WASM_COMMON_DIR)/mods/common/ux/site_ui.o
_SITE_UI_OBJ-0 = _no_site_ui_obj
$(_SITE_UI_OBJ-$(WASM_HAVE_WASI)): $(SITE_UI_DEPS) $(VERSION_GEN)

_WASM_C_TGT = $(WASM_COMMON_OBJS) _no_wasm_c
_WASM_R_TGT = $(WASM_MOD_OBJS_R) _no_wasm_r
_WASM_U_TGT = $(WASM_MOD_OBJS_U) _no_wasm_u
_WASM_L_TGT = $(WASM_MOD_OBJS_L) _no_wasm_l

$(_WASM_C_TGT):
	$(ECHO_V) "  WASM.C  $(@:$(WASM_COMMON_DIR)/%.o=%)"
	$(Q)mkdir -p $(@D) && $(WASI_CC) $(WASM_COMMON_CFLAGS) $(WASM_CFLAGS) -MMD -MP -MT $@ -MF $@.d.tmp.$$$$ -c $(@:$(WASM_COMMON_DIR)/%.o=$(REPO_ROOT)/%.c) -o $@.tmp.$$$$ && mv -f $@.d.tmp.$$$$ $@.d && mv -f $@.tmp.$$$$ $@

$(_WASM_R_TGT): $(CX_HEADERS) $(WASM_EXTRA_DEPS)
	$(ECHO_V) "  WASM    $(@:$(WASM_MOD_DIR)/_r/%.o=%)"
	$(Q)mkdir -p $(@D) && $(WASI_CC) $(WASM_MOD_CFLAGS) -MMD -MP -MT $@ -MF $@.d.tmp.$$$$ -c $(@:$(WASM_MOD_DIR)/_r/%.o=$(REPO_ROOT)/%.c) -o $@.tmp.$$$$ && mv -f $@.d.tmp.$$$$ $@.d && mv -f $@.tmp.$$$$ $@

$(_WASM_U_TGT): $(CX_HEADERS) $(WASM_EXTRA_DEPS)
	$(ECHO_V) "  WASM    $(@:$(WASM_MOD_DIR)/_u/%.o=%)"
	$(Q)mkdir -p $(@D) && $(WASI_CC) $(WASM_MOD_CFLAGS) -MMD -MP -MT $@ -MF $@.d.tmp.$$$$ -c $(@:$(WASM_MOD_DIR)/_u/%.o=../%.c) -o $@.tmp.$$$$ && mv -f $@.d.tmp.$$$$ $@.d && mv -f $@.tmp.$$$$ $@

$(_WASM_L_TGT): $(CX_HEADERS) $(WASM_EXTRA_DEPS)
	$(ECHO_V) "  WASM    $(@:$(WASM_MOD_DIR)/%.o=%)"
	$(Q)mkdir -p $(@D) && $(WASI_CC) $(WASM_MOD_CFLAGS) -MMD -MP -MT $@ -MF $@.d.tmp.$$$$ -c $(@:$(WASM_MOD_DIR)/%.o=%.c) -o $@.tmp.$$$$ && mv -f $@.d.tmp.$$$$ $@.d && mv -f $@.tmp.$$$$ $@

_WASM_HAS_BUILD != [ -n "$(WASM_SRC_ALL)" ] && echo 1 || echo 0
_WASM_LINK_TGT-1 = $(WASM_BUILD_TARGET)
_WASM_LINK_TGT-0 = _no_wasm_link
_WASM_LINK_DEPS-1 = $(WASM_MOD_OBJS) $(WASM_COMMON_OBJS)
_WASM_LINK_DEPS-0 =

$(_WASM_LINK_TGT-$(_WASM_HAS_BUILD)): $(_WASM_LINK_DEPS-$(WASM_HAVE_WASI))
	@if [ "$(WASM_HAVE_WASI)" != "1" ]; then \
		echo "Skipping WASM build of $@ — install wasi-sdk or configure WASI_CC"; \
	else \
		if [ "$(V)" != "1" ]; then echo "  LD.WASM $@"; fi; \
		for src in $(WASM_SRC_ALL); do \
			case "$$src" in *libxylem-wasm.c|*hyle-bud*|*nd-mob-gl*) continue ;; esac; \
			if [ -f "$$src" ]; then \
				bad=$$(sed -e 's,//.*,,g' -e 's,/\*.*\*/,,g' "$$src" | grep -En '\b(corm_|source_|axil_|hyle_source|XY_DECL|XY_IMPL)\b' || true); \
				if [ -n "$$bad" ]; then \
					echo "ERROR: Pre-link boundary violation in $$src:" >&2; \
					echo "$$bad" >&2; \
					exit 1; \
				fi; \
			fi; \
		done; \
		extra_allowed=""; \
		for f in $(REPO_ROOT)/external/libstele/wasm-allowed-imports.lst $($(WASM_PRIMARY_NAME)-wasm-allowed) $(EXTRA_WASM_ALLOWED); do \
			if [ -f "$$f" ]; then extra_allowed="$$extra_allowed -Wl,--allow-undefined-file=$$f"; fi; \
		done; \
		$(WASI_CC) $(WASM_CFLAGS) $(WASM_OPT_CFLAGS) $(WASM_LDFLAGS) $($(WASM_PRIMARY_NAME)-ldflags) $(EXTRA_WASM_LDFLAGS) $$extra_allowed -o $@ $(WASM_MOD_OBJS) $(WASM_COMMON_OBJS) || exit 1; \
		if [ "$(PROFILE)" != "debug" ] && command -v wasm-strip >/dev/null 2>&1; then wasm-strip $@; fi; \
		sh $(MPATH)/scripts/wasm-audit.sh $(ISO_WASM_AUDIT_FLAGS) $@ || { rm -f $@; exit 1; }; \
	fi

dirs:
	@for d in $(DIRS); do mkdir -p $(REPO_ROOT)/$$d 2>/dev/null || true; done

_SITE_UI_DEPS-1 = $(SITE_UI_DEPS)
_MOD_UI_DEPS    = $(_SITE_UI_DEPS-$(USE_SITE_UI))

_TARGET_RULE-1 = _no_native_target
_TARGET_RULE-0 = $(TARGET)
_TARGET_RULE-  = $(TARGET)
_TARGET_RULE   = $(_TARGET_RULE-$(WASM_ONLY))

$(_TARGET_RULE): $(CX_HEADERS) $(SRC_C) $(MAKEFILE_DEPS) $(_MOD_UI_DEPS)
	@mkdir -p $(@D) && rm -f $@.d; for src in $(SRC_C); do \
		$(CC) $(CFLAGS) -MM -MP -MT $@ "$$src" >> $@.d || exit 1; \
	done
	$(ECHO_V) "  CC      $@"
	$(Q)$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(SRC_C) $(MODULE_EXTRA_SRC) $(LDLIBS)

_DEP_FILES != for f in $(TARGET:%=%.d) $(WASM_COMMON_OBJS:=.d) $(WASM_MOD_OBJS:=.d); do [ -f "$$f" ] && printf '%s ' "$$f"; done; echo /dev/null
-include $(_DEP_FILES)

wasm: $(WASM_TARGETS)

wasm-debug:
	rm -f $(WASM_TARGETS)
	$(MAKE) PROFILE=debug WASM_CFLAGS='$(WASM_CFLAGS-PROFILE-debug) -DBUD_DEBUG' wasm

clean:
	@test -z "$(TARGET)" || rm -f $(TARGET)
	rm -f $(WASM_TARGETS) *.cx.c *.cx.h ux/*.cx.c ux/*.cx.h
	@for f in $(TARGET) $(WASM_TARGETS); do [ -n "$$f" ] && rm -f "$$f.d"; done

distclean: clean

print-static-spec:
	@printf 'SRC=%s\n' "$(SRC)"
	@printf 'CFLAGS=%s\n' "$(EXTRA_CFLAGS)"

install: $(_TARGET_RULE)
	@if [ -n "$(TARGET)" ] && [ -f "$(TARGET)" ]; then \
		mkdir -p "$(DESTDIR)$(PREFIX)/lib/site/mods/$(MOD_NAME)" && \
		cp -f "$(TARGET)" "$(DESTDIR)$(PREFIX)/lib/site/mods/$(MOD_NAME)/$$(basename "$(TARGET)")" && \
		chmod 0644 "$(DESTDIR)$(PREFIX)/lib/site/mods/$(MOD_NAME)/$$(basename "$(TARGET)")"; \
	fi

.PHONY: all clean distclean wasm wasm-debug print-static-spec install
