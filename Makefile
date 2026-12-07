CC  ?= clang
V   ?= 0
DEV ?= 0
PROFILE ?= dev
WASM_CFLAGS ?= --target=wasm32-wasi -fvisibility=hidden -D__wasm__
SITE_WASM_OPT_DEV = -O1 -DNDEBUG -DQSYS_UNIFIED_SITE
SITE_WASM_OPT_RELEASE = -Os -DNDEBUG -DQSYS_UNIFIED_SITE
SITE_WASM_OPT-release = $(SITE_WASM_OPT_RELEASE)
SITE_WASM_OPT-dev = $(SITE_WASM_OPT_DEV)
SITE_WASM_OPT- = $(SITE_WASM_OPT_DEV)
SITE_WASM_OPT-$(PROFILE) ?= $(SITE_WASM_OPT_DEV)
SITE_WASM_OPT_FLAGS ?= $(SITE_WASM_OPT-$(PROFILE))
WASM_COMMON_CFLAGS ?= -Iexternal/libstele/include -Iexternal/libbud/include
WASM_LDFLAGS ?= -mexec-model=reactor -Wl,--gc-sections -Wl,--no-entry -Wl,--strip-debug \
	-Wl,--export=malloc -Wl,--export=free -Wl,--export=_initialize \
	-Wl,--export=stl_kernel_boot -Wl,--export=stl_kernel_mount -Wl,--export=stl_kernel_mount_bin -Wl,--export=stl_kernel_unmount \
	-Wl,--export=stl_kernel_update -Wl,--export=stl_kernel_action -Wl,--export=stl_kernel_dispatch_event -Wl,--export=stl_kernel_tick -Wl,--export=stl_kernel_has_tick \
	-Wl,--export=stl_kernel_version -Wl,--export=stl_kernel_register_module \
	-Wl,--export=stele_kernel_boot -Wl,--export=stele_kernel_mount -Wl,--export=stele_kernel_unmount \
	-Wl,--export=stele_kernel_update -Wl,--export=stele_kernel_action -Wl,--export=stele_kernel_dispatch_event -Wl,--export=stele_kernel_tick -Wl,--export=stele_kernel_has_tick \
	-Wl,--export=stele_kernel_version -Wl,--export=stele_kernel_register_module \
	-Wl,--export=wasm_fetch_callback

_MPATH_DEF != for d in "${PREFIX}/share/ttypt/mk" "${HOME}/.local/share/ttypt/mk" /usr/local/share/ttypt/mk /usr/share/ttypt/mk external/libstele/mk; do [ -f "$$d/portable.mk" ] && { printf '%s\n' "$$d"; break; }; done
MPATH ?= $(_MPATH_DEF)
NEED_WASI_CC := 1
include $(MPATH)/portable.mk

REPO_DIR := $(pwd)
REPO_CKSUM != printf '%s\n' "$(REPO_DIR)" | cksum | cut -d' ' -f1
MOD_DIRS != for f in mods/*/Makefile; do [ -f "$$f" ] && dirname "$$f"; done | sort
CLIENT_DIRS != for f in mods/*/client/Makefile; do [ -f "$$f" ] && dirname "$$f"; done | sort

BUSINESS ?= 1

all: stage-assets stele-lib corm-lib xylem-lib lemma-lib joint-lib islet-lib chaff-lib areole-lib corolla-lib sepal-lib hyle-lib pitch-lib bud-lib lamina-lib hyle-source hyle-bud axil-lib axil-auth-lib axil-hyle axil-tty-lib axil-nd-lib nd-libs mods clients site-wasm business nd-native

.PHONY: check
check: boundary-check

_MK_SHIM_INC != for d in "$(MPATH)/../../mk" "${PREFIX}/share/mk" "${HOME}/.local/share/mk" /usr/local/share/mk /usr/share/mk; do [ -f "$$d/ttypt/include.mk" ] && [ -f "$$d/../ttypt/mk/include.mk" ] && { printf '%s\n' "-I$$(CDPATH= cd -- "$$d" && pwd)"; break; }; done
SUB_MAKE_INC = -I$(MPATH) $(_MK_SHIM_INC)

MOD_EXTRA_MAKE_ARGS ?=
.PHONY: $(MOD_DIRS) $(CLIENT_DIRS) install-mods
mods: $(MOD_DIRS)
$(MOD_DIRS):
	$(ECHO_V) "  MOD     $@"
	$(Q)$(MAKE) $(SUB_MAKE_INC) $(SUB_MAKE_FLAGS) -C $@ V="$(V)" CC="$(CC)" cross="$(cross)" CROSS_ARCH="$(CROSS_ARCH)" add-prefix="$(add-prefix)" add-prefix-glob="$(add-prefix-glob)" WASI_CC="$(WASI_CC)" PROFILE="$(PROFILE)" $(SANITIZE_ARG) $(MOD_EXTRA_MAKE_ARGS)

install-mods:
	@for d in $(MOD_DIRS); do \
		m=$$(basename "$$d"); \
		if [ -f "$$d/$$m.$(SO)" ]; then \
			mkdir -p "$(DESTDIR)$(PREFIX)/lib/site/mods/$$m" && \
			cp -f "$$d/$$m.$(SO)" "$(DESTDIR)$(PREFIX)/lib/site/mods/$$m/$$m.$(SO)" && \
			chmod 0644 "$(DESTDIR)$(PREFIX)/lib/site/mods/$$m/$$m.$(SO)"; \
		fi; \
	done
	@mkdir -p "$(DESTDIR)$(PREFIX)/share/site"
	@cp -f mods.load serve.allow "$(DESTDIR)$(PREFIX)/share/site/"
	@chmod 0644 "$(DESTDIR)$(PREFIX)/share/site/mods.load" "$(DESTDIR)$(PREFIX)/share/site/serve.allow"

clients: $(CLIENT_DIRS)
$(CLIENT_DIRS):
	$(ECHO_V) "  CLIENT  $@"
	$(Q)$(MAKE) $(SUB_MAKE_INC) $(SUB_MAKE_FLAGS) -C $@ V="$(V)" WASI_CC="$(WASI_CC)" PROFILE="$(PROFILE)" $(SANITIZE_ARG)

SITE_WASM_HAVE_WASI != if printf '\043include <stdlib.h>\nint main(void){return 0;}\n' | $(WASI_CC) $(WASM_CFLAGS) -x c - -c -o /dev/null >/dev/null 2>&1; then echo 1; else echo 0; fi
_SITE_WASM_TGT-1 = htdocs/site.wasm
_SITE_WASM_TGT-0 = _site_wasm_skip
site-wasm: $(_SITE_WASM_TGT-$(SITE_WASM_HAVE_WASI))

_site_wasm_skip:
	@echo "Skipping htdocs/site.wasm — WASI toolchain ($(WASI_CC)) unavailable"

SITE_WASM_INCLUDES = -Iexternal/libstele/include -Iexternal/libbud/include \
                     -Iexternal/libxylem/include -Iexternal/libpitch/include \
                     -Iexternal/libhyle-bud/include -Iexternal/libhyle/include \
                     -Iexternal/libhyle-source/include -Iexternal/libcorm/include \
                     -Iexternal/axil/include -Iexternal/axil-hyle/include \
                     -Imods/common -Imods/common/ux \
                     -Imods/song/include -Imods/gig/include -Imods/index/include

CX ?= $(REPO_DIR)/external/libbud/bin/cx
include $(MPATH)/cx.mk

WASM_AUDIT_FLAGS = \
	--allow-exports=external/libbud/wasm-allowed-exports.lst \
	--allow-exports=external/libxylem/wasm-allowed-exports.lst \
	--forbid-imports='corm_|source_|axil_|hyle_source|XY_|xy_call'

SITE_WASM_BUILD_DIR = /tmp/site_wasm_build_$(REPO_CKSUM)
SITE_WASM_SRCS = \
	external/libstele/src/stele_wasm_kernel.c \
	external/libstele/src/stele_event.c \
	external/libbud/src/libbud.c \
	external/libbud/src/bud_tpl.c \
	external/libbud/src/bud_render.c \
	external/libbud/src/bud_runtime.c \
	external/libbud/src/bud_json.c \
	external/libbud/src/bud_reconcile.c \
	mods/common/site_wasm_app.c \
	mods/common/ux/site_ui.c \
	mods/common/ux/site_modules.c \
	mods/common/ux/site_chrome.cx.c \
	mods/site_chrome/ux/chrome.c \
	mods/song/ux/detail.cx.c \
	mods/gig/ux/detail.cx.c \
	mods/index/ux/list_fe.c \
	mods/chat/ux/chat_fe.c \
	mods/chat/ux/chat_ui.cx.c \
	mods/resume/ux/resume_fe.c \
	mods/resume/ux/resume_core.c \
	mods/resume/ux/resume_ui.c \
	external/libpitch/src/music.c \
	external/libhyle-bud/src/libhyle-bud.c \
	external/libhyle-bud/src/filter.c \
	external/libhyle-bud/src/table.c \
	external/libhyle-bud/src/picker.c \
	external/libhyle-bud/src/form.c \
	external/libhyle-bud/src/hyle-bud-cache.c \
	external/libhyle/src/url.c

SITE_WASM_OBJ_PATHS = $(SITE_WASM_SRCS:%.c=$(SITE_WASM_BUILD_DIR)/%.o)
SITE_WASM_DEPS = $(SITE_WASM_OBJ_PATHS:=.d)

_SITE_WASM_RULES != mkdir -p $(SITE_WASM_BUILD_DIR) && _tmp="$(SITE_WASM_BUILD_DIR)/srcs.mk.tmp.$$$$" && { \
	for f in $(SITE_WASM_SRCS); do o=$$(printf '%s' "$$f" | sed 's/\.c$$/.o/'); printf '%s/%s: %s\n' "$(SITE_WASM_BUILD_DIR)" "$$o" "$$f"; done; \
} > "$$_tmp" && if cmp -s "$$_tmp" $(SITE_WASM_BUILD_DIR)/srcs.mk 2>/dev/null; then rm -f "$$_tmp"; else mv -f "$$_tmp" $(SITE_WASM_BUILD_DIR)/srcs.mk; fi && echo ok
-include $(SITE_WASM_BUILD_DIR)/srcs.mk /dev/null

$(SITE_WASM_BUILD_DIR)/mods/common/ux/site_ui.o: mods/common/ux/site_layout.cx.c mods/common/ux/site_forms.cx.c mods/common/ux/site_media.cx.c
$(SITE_WASM_BUILD_DIR)/mods/gig/ux/detail.cx.o $(SITE_WASM_BUILD_DIR)/mods/index/ux/list_fe.o: mods/index/ux/list_filters.cx.c mods/index/ux/list_layout.cx.c mods/index/ux/list_render.cx.c

-include $(SITE_WASM_DEPS) /dev/null

$(SITE_WASM_OBJ_PATHS):
	$(ECHO_V) "  WASM    $@"
	$(Q)mkdir -p $(@D) && $(WASI_CC) $(WASM_CFLAGS) $(SITE_WASM_OPT_FLAGS) $(SITE_WASM_INCLUDES) -MMD -MP -MT $@ -MF $@.d -c $(@:$(SITE_WASM_BUILD_DIR)/%.o=%.c) -o $@.tmp && mv -f $@.tmp $@

htdocs/site.wasm: $(SITE_WASM_OBJ_PATHS)
	$(ECHO_V) "  LD.WASM $@"
	$(Q)mkdir -p htdocs
	$(Q)$(WASI_CC) $(WASM_CFLAGS) $(WASM_LDFLAGS) -o $@ $(SITE_WASM_OBJ_PATHS)
	$(Q)if command -v wasm-strip >/dev/null 2>&1; then wasm-strip $@; fi
	$(Q)sh $(MPATH)/scripts/wasm-audit.sh $(WASM_AUDIT_FLAGS) $@ || { rm -f $@; exit 1; }

# Staged htdocs deploy assets. Exported from each library and module <pkg>/htdocs/.
DEPLOY_ASSETS = styles.css hyle.css bud-cap.js hyle-cap.js axil-cap.js axil-tty-cap.js lamina-cap.js webgl-cap.js xylem-cap.js stele-client.js stele.wasm
ASSET_SOURCES != for f in external/*/htdocs/* mods/*/htdocs/*; do [ -e "$$f" ] && echo "$$f"; done || true
NPM_LINK_SPECS = \
	stele:libstele corm:libcorm joint:libjoint islet:libislet lemma:liblemma sepal:libsepal \
	hyle:libhyle bud:libbud xylem:libxylem hyle-bud:libhyle-bud hyle-source:libhyle-source \
	lamina:liblamina pitch:libpitch transp:libpitch chaff:libchaff noise:libchaff \
	areole:libareole chunk:libareole axil:axil

stage-assets: htdocs/.assets-staged

htdocs/.assets-staged: $(ASSET_SOURCES)
	@mkdir -p htdocs node_modules/@tty-pt
	@rm -rf node_modules/@ttypt
	@for pair in $(NPM_LINK_SPECS); do \
		pkg=$${pair%%:*}; dir=$${pair#*:}; \
		ln -sfn "../../external/$$dir/npm" "node_modules/@tty-pt/$$pkg"; \
	done
	@if [ -d ../axil-auren/npm ]; then \
		ln -sfn ../../../axil-auren/npm node_modules/@tty-pt/auren; \
	elif [ -d "$(HOME)/.pi/agent/npm/node_modules/@tty-pt/auren" ]; then \
		ln -sfn "$(HOME)/.pi/agent/npm/node_modules/@tty-pt/auren" node_modules/@tty-pt/auren; \
	elif [ -h node_modules/@tty-pt/auren ] && [ ! -e node_modules/@tty-pt/auren ]; then \
		rm -f node_modules/@tty-pt/auren; \
	fi
	@for d in external/*/npm; do \
		if [ -d "$$d/node_modules/@tty-pt" ]; then \
			rm -rf "$$d/node_modules/@tty-pt/stele" && \
			ln -sfn "$$PWD/external/libstele/npm" "$$d/node_modules/@tty-pt/stele"; \
		fi; \
	done
	@for d in external/* mods/*; do \
		[ -d "$$d/htdocs" ] || continue; \
		if [ -e "$$d/.git" ]; then \
			git -C "$$d" ls-files htdocs | sed 's|^htdocs/||'; \
		elif [ -e .git ]; then \
			git ls-files "$$d/htdocs" | sed "s|^$$d/htdocs/||"; \
		else \
			(cd "$$d/htdocs" && find . -type f | sed 's|^\./||'); \
		fi | while IFS= read -r rel; do \
			[ -n "$$rel" ] || continue; \
			case "$$rel" in index.html|*.map) continue ;; esac; \
			mkdir -p "htdocs/$$(dirname "$$rel")" && \
			cp -f "$$d/htdocs/$$rel" "htdocs/$$rel"; \
		done; \
	done
	@if [ -e htdocs/index.html ]; then \
		echo "ERROR: forbidden static htdocs/index.html would shadow GET /" >&2; \
		exit 1; \
	fi
	@for d in external/axil-nd external/nd-*; do \
		if [ -d "$$d/art" ]; then \
			mkdir -p htdocs/nd/art && cp -f -R "$$d/art/." htdocs/nd/art/; \
		fi; \
	done
	@missing=""; \
	for a in $(DEPLOY_ASSETS); do \
		if [ ! -f "htdocs/$$a" ]; then missing="$$missing htdocs/$$a"; fi; \
	done; \
	if [ -n "$$missing" ]; then \
		echo "ERROR: missing deploy assets:$$missing" >&2; \
		exit 1; \
	fi
	@touch $@

assets-sync: stage-assets

# External packages own their install into $(DESTDIR)$(PREFIX)/{lib,bin,include};
# PREFIX and uname are inherited from external/libstele/mk/portable.mk.
UNAME_S := $(uname)

SUDO_DEFAULT != if [ "$$(id -u)" -ne 0 ]; then \
	case "$(PREFIX)" in /usr*|/opt*) \
		if command -v sudo >/dev/null 2>&1; then echo sudo; \
		elif command -v doas >/dev/null 2>&1; then echo doas; fi ;; \
	esac; \
fi
SUDO ?= $(SUDO_DEFAULT)

HAVE_LAMINA_GL != if [ "$(UNAME_S)" = "Darwin" ]; then \
	for d in "$(PREFIX)" /opt/homebrew /usr/local; do [ -f "$$d/include/GLFW/glfw3.h" ] && { echo 1; exit 0; }; done; echo 0; \
else \
	glew=0; glfw=0; \
	for d in "$(PREFIX)" /usr /usr/local /usr/X11R6 /usr/X11R7; do \
		[ -f "$$d/include/GL/glew.h" ] && glew=1; \
		[ -f "$$d/include/GLFW/glfw3.h" ] && glfw=1; \
	done; \
	[ "$$glew" = 1 ] && [ "$$glfw" = 1 ] && echo 1 || echo 0; \
fi

EXT_RPATH_LINK != if [ "$(UNAME_S)" = "Linux" ]; then for d in $(REPO_DIR)/external/*; do [ -d "$$d" ] && printf '%s ' "-Wl,-rpath-link,$$d/lib"; done; fi
EXT_MAKE_ARGS = add-prefix-glob="../*" LDFLAGS-Unix="$(EXT_RPATH_LINK)"
_SAN_ARG-1 = SANITIZE=1
SANITIZE_ARG = $(_SAN_ARG-$(SANITIZE))
LIB_MAKE_ARGS = $(EXT_MAKE_ARGS) PREFIX="$(PREFIX)" PROFILE="$(PROFILE)" $(SANITIZE_ARG)

LIB_STD_TARGETS = stele-lib corm-lib xylem-lib lemma-lib joint-lib islet-lib \
	chaff-lib areole-lib corolla-lib sepal-lib hyle-lib pitch-lib bud-lib
LIB_AXIL_TARGETS = axil-lib axil-auth-lib axil-tty-lib axil-nd-lib

corm-lib:       stele-lib
xylem-lib:      stele-lib corm-lib
lemma-lib:      stele-lib corm-lib
joint-lib:      stele-lib corm-lib
islet-lib:      stele-lib corm-lib
chaff-lib:      stele-lib
areole-lib:     islet-lib
corolla-lib:    chaff-lib
sepal-lib:      stele-lib corm-lib
hyle-lib:       lemma-lib corm-lib
pitch-lib:      stele-lib
bud-lib:        stele-lib
lamina-lib:     stele-lib corm-lib
	@if [ "$(HAVE_LAMINA_GL)" = "1" ]; then \
		if [ "$(V)" = "0" ]; then echo "  LIB     liblamina"; fi; \
		$(MAKE) $(SUB_MAKE_INC) $(SUB_MAKE_FLAGS) -C external/liblamina $(LIB_MAKE_ARGS); \
	else \
		echo "Skipping liblamina — GL/glew.h or GLFW/glfw3.h unavailable"; \
	fi
hyle-source:    hyle-lib corm-lib lemma-lib stele-lib
hyle-bud:       hyle-lib bud-lib hyle-source
axil-lib:       stele-lib corm-lib xylem-lib
axil-auth-lib:  axil-lib corm-lib xylem-lib
axil-hyle:      axil-lib hyle-source axil-auth-lib
axil-tty-lib:   axil-lib corm-lib xylem-lib
axil-nd-lib:    axil-tty-lib axil-lib corm-lib xylem-lib islet-lib stele-lib

nd-native: lamina-lib bud-lib hyle-bud corm-lib stele-lib xylem-lib mods
	@if [ "$(HAVE_LAMINA_GL)" != "1" ]; then \
		echo "Skipping apps/nd-native — liblamina unavailable"; \
	else \
		bp=""; \
		for d in "$(BARK_PREFIX)" "$(PREFIX)" "$(HOME)/.local" /usr/local /usr; do \
			[ -n "$$d" ] || continue; \
			if [ -f "$$d/include/bark/view.h" ] && { [ -f "$$d/lib/libbark.so" ] || [ -f "$$d/lib/libbark.dylib" ]; }; then \
				bp="$$d"; break; \
			fi; \
		done; \
		if [ -n "$$bp" ]; then \
			if [ "$(V)" = "0" ]; then echo "  APP     apps/nd-native"; fi; \
			$(MAKE) $(SUB_MAKE_FLAGS) -C apps/nd-native BARK_PREFIX="$$bp"; \
		else \
			echo "Skipping apps/nd-native — libbark (<bark/view.h>) unavailable"; \
		fi; \
	fi

$(LIB_STD_TARGETS):
	$(ECHO_V) "  LIB     $(@:%-lib=lib%)"
	$(Q)$(MAKE) $(SUB_MAKE_INC) $(SUB_MAKE_FLAGS) -C external/$(@:%-lib=lib%) $(LIB_MAKE_ARGS)

$(LIB_AXIL_TARGETS):
	$(ECHO_V) "  LIB     $(@:%-lib=%)"
	$(Q)$(MAKE) $(SUB_MAKE_INC) $(SUB_MAKE_FLAGS) -C external/$(@:%-lib=%) $(LIB_MAKE_ARGS)

hyle-source hyle-bud:
	$(ECHO_V) "  LIB     lib$@"
	$(Q)$(MAKE) $(SUB_MAKE_INC) $(SUB_MAKE_FLAGS) -C external/lib$@ $(LIB_MAKE_ARGS)

axil-hyle:
	$(ECHO_V) "  LIB     $@"
	$(Q)$(MAKE) $(SUB_MAKE_INC) $(SUB_MAKE_FLAGS) -C external/$@ $(LIB_MAKE_ARGS)

qsys-lib: stele-lib
noise-lib: chaff-lib
chunk-lib: areole-lib
transp-lib: pitch-lib

pi-mm-zip:
	$(Q)$(MAKE) $(SUB_MAKE_FLAGS) -C .pi/extensions/pi-mm zip

nd-libs: axil-nd-lib chaff-lib areole-lib corolla-lib
	@$(MAKE) $(SUB_MAKE_INC) $(SUB_MAKE_FLAGS) -C external/nd-bus $(LIB_MAKE_ARGS) || exit 1
	@for d in external/nd-*; do \
		[ "$$d" = "external/nd-bus" ] && continue; \
		if [ -f "$$d/Makefile" ]; then $(MAKE) $(SUB_MAKE_INC) $(SUB_MAKE_FLAGS) -C "$$d" $(LIB_MAKE_ARGS) || exit 1; fi; \
	done

INSTALL_ND_CORE = nd-bus nd-core nd-obj nd-region nd-world
INSTALL_ND_OTHER != for d in external/nd-*; do [ -d "$$d" ] || continue; b=$$(basename "$$d"); case " $(INSTALL_ND_CORE) " in *" $$b "*) ;; *) echo "$$b" ;; esac; done
INSTALL_PKGS = libstele libcorm libxylem liblemma libjoint libislet libsepal \
	libhyle libpitch libbud libhyle-source libhyle-bud libchaff libareole libcorolla \
	axil axil-auth axil-hyle axil-tty axil-nd \
	$(INSTALL_ND_CORE) $(INSTALL_ND_OTHER)

business: stele-lib corm-lib xylem-lib bud-lib lamina-lib axil-lib
	@if [ "$(BUSINESS)" = "1" ] && [ -f .business/Makefile ]; then \
		$(MAKE) $(SUB_MAKE_INC) $(SUB_MAKE_FLAGS) -C .business PREFIX="$(PREFIX)" V="$(V)" PROFILE="$(PROFILE)"; \
	fi

install: install-libs

install-libs:
	@for p in $(INSTALL_PKGS); do \
		$(SUDO) $(MAKE) $(SUB_MAKE_INC) -C external/$$p $(EXT_MAKE_ARGS) PREFIX="$(PREFIX)" install || exit 1; \
	done
	@if [ "$(BUSINESS)" = "1" ] && [ -f .business/Makefile ]; then \
		$(SUDO) $(MAKE) $(SUB_MAKE_INC) -C .business PREFIX="$(PREFIX)" install || exit 1; \
	fi
	@echo "runtime libraries + axil installed under $(PREFIX)"

# --- Monorepo Turnkey Node.js & WebAssembly Targets ---
NPM_PACKAGES = external/libstele external/libcorm external/libjoint external/libislet \
	external/libhyle external/liblemma external/libsepal external/libpitch \
	external/libbud external/libxylem external/liblamina external/libhyle-bud \
	external/libhyle-source external/libhyle-react external/libchaff external/libareole mods/common

WASM_UNIT_TESTS = \
	run-wasm-single-instantiation.mjs test_site_wasm_kernel.mjs \
	test_wasm_event_bus.mjs test_wasm_optimistic.mjs \
	test_wasm_lazy.mjs test_bud_binary_state.mjs

npm-build-all:
	@for p in $(NPM_PACKAGES); do \
		echo "=== Building npm package in $$p ==="; \
		$(MAKE) $(SUB_MAKE_INC) -C $$p npm-build || exit 1; \
	done

npm-test-all: npm-build-all
	@for p in $(NPM_PACKAGES); do \
		echo "=== Testing npm package in $$p ==="; \
		$(MAKE) $(SUB_MAKE_INC) -C $$p npm-test || exit 1; \
	done
	@for t in $(WASM_UNIT_TESTS); do \
		echo "=== Testing $$t ==="; \
		node --test "tests/unit/$$t" || exit 1; \
	done
	@if [ -d /home/quirinpa/duna ]; then \
		echo "=== Testing consumer: ~/duna ==="; \
		npm --prefix /home/quirinpa/duna run test:unit || exit 1; \
	elif [ -d ../duna ]; then \
		echo "=== Testing consumer: ../duna ==="; \
		npm --prefix ../duna run test:unit || exit 1; \
	else \
		echo "=== Skipping ~/duna (not present in environment) ==="; \
	fi

# The `axil -C` chroot jail (manifest: scripts/jail-manifest.sh).
JAIL ?= /var/www

install-jail:
	@sh scripts/seed-jail.sh $(JAIL)
	@sh scripts/check-jail.sh $(JAIL)

print-prefix:
	@echo $(PREFIX)

dev:
	@./scripts/dev.sh

run:
	$(Q)$(MAKE) DEV=1 all
	./start.sh

MODS != cat mods.load

test-data-dirs:
	mkdir -p var/poem var/song var/gig var/grp var/software var/song.types var/song.authors var/nd
	@sh scripts/seed-software.sh >/dev/null 2>&1 || true
	@sh scripts/seed-test-songs.sh >/dev/null 2>&1 || true

unit-tests: all test-data-dirs
	@./scripts/run-with-server.sh sh -c '\
		for d in $(MODS); do \
			if [ ! -d mods/$$d ]; then \
				echo "=== SKIPPING $$d (no mods/$$d dir -- installed-soname or path-form entry) ==="; \
				continue; \
			fi; \
			echo "=== TESTING $$d ==="; \
			(cd mods/$$d && ./test.sh) || exit 1; \
		done'
	@$(MAKE) standalone-unit-tests

STANDALONE_UNIT_SCRIPTS = \
	run-mpfd-content-length.sh run-mpfd-multivalue.sh run-dsv-legacy.sh \
	run-source-options.sh run-bud-picker-collect.sh run-bud-form.sh run-bud-table.sh \
	run-source-utils.sh run-auth-disk-permissions.sh run-axil-auth-groups.sh \
	run-axil-auth-account.sh run-axil-auth-privsep.sh run-axil-tty-privsep.sh \
	run-xy-hook-default.sh run-auth-group-permissions.sh \
	run-site-media.sh run-site-ui-helpers.sh run-index-helpers.sh \
	run-externals-abstractions.sh run-ordered-sync.sh run-source-dataset-options.sh \
	run-hyle-source-cache.sh run-viewer-prefs.sh run-slugify.sh run-i18n.sh \
	run-nd-bcp.sh run-nd-table.sh run-nd-ext-state.sh run-test-bcp-meta.sh \
	run-test-stone-roll.sh run-test-hyle-table-bin.sh run-nd-ui-slot.sh run-markdown-test.sh run-man-test.sh

GRAPHICS_UNIT_SCRIPTS = \
	run-test-nd-seven-scene.sh run-test-nd-seven-camera-math.sh \
	run-test-nd-impostor-math.sh run-test-nd-seven-boot.sh run-test-nd-seven-telemetry.sh \
	run-test-nd-flora-world.sh \
	run-test-nd-biome-table.sh run-test-nd-room-objects.sh run-test-nd-plant-art-parity.sh \
	run-test-scene-sync.sh run-test-ssr-hydration.sh run-test-seven-world.sh \
	run-test-map-render.sh run-test-seven-render.sh run-test-seven-perf.sh \
	run-test-seven-gl-ffi.sh run-test-lod-zoom-consistency.sh \
	run-test-ground-zoom-lod.sh run-test-viewport-registry.sh run-test-seven-stage-html.sh \
	run-test-lamina-bridge.sh run-test-axil-ws-multiplex.sh run-test-torus-planetary-renderer.sh \
	run-test-areole-chaff-occlusion.sh run-test-field-simd.sh run-xylem-wasm.sh

PAGES_TEST_SCRIPTS = \
	10-pages-render.sh 20-song-search.sh 25-list-metadata.sh 26-binary-table-streaming.sh \
	27-column-sorting.sh 30-song-multiselect.sh 40-traversal.sh 50-pickers.sh

standalone-unit-tests:
	@tmpdir=$$(mktemp -d); \
	trap 'rm -rf "$$tmpdir"' EXIT HUP INT TERM; \
	for test in mpfd_contract_test caller_contract_test; do \
		echo "=== TESTING $$test ==="; \
		$(CC) -Wall -Wextra -Werror -o "$$tmpdir/$$test" "tests/unit/$$test.c" || exit 1; \
		"$$tmpdir/$$test" || exit 1; \
	done; \
	echo "=== TESTING test_iso_json ==="; \
	$(CC) -Wall -Wextra -Werror -Iexternal/libstele/include -o "$$tmpdir/test_iso_json" external/libstele/tests/test_iso_json.c || exit 1; \
	"$$tmpdir/test_iso_json" || exit 1
	@for s in $(STANDALONE_UNIT_SCRIPTS); do sh "tests/unit/$$s" || exit 1; done

test-graphics:
	@$(MAKE) $(SUB_MAKE_INC) -C external/libareole test
	@for s in $(GRAPHICS_UNIT_SCRIPTS); do sh "tests/unit/$$s" || exit 1; done

pages-test: all test-data-dirs
	@echo "Running pages smoke tests"
	@./scripts/run-with-server.sh sh -c 'for s in $(PAGES_TEST_SCRIPTS); do sh "tests/pages/$$s" || exit 1; done'

unit-c-tests:
	@sh tests/scripts/repro-matrix.sh --build

integration-tests: all
	@./scripts/run-with-server.sh sh tests/integration/run_all.sh

test-mod: all test-data-dirs
	@if [ -z "$(MOD)" ]; then \
		echo "Error: MOD is required. Example: make test-mod MOD=song"; \
		exit 1; \
	fi
	@echo "=== Running targeted tests for module: $(MOD) ==="
	@./scripts/run-with-server.sh sh -c '\
		if [ -f "mods/$(MOD)/test.sh" ]; then (cd mods/$(MOD) && ./test.sh); fi'

test-nd-harvest: test-data-dirs
	@AUTH_SKIP_CONFIRM=1 ./scripts/run-with-server.sh deno test --allow-all tests/e2e/nd-multi-room-harvest.test.ts

test-seven-regression:
	@node tests/e2e/nd-seven-regression.mjs

test-fast: boundary-check standalone-unit-tests
	@echo "Fast test suite passed!"

test-integration: unit-c-tests pages-test test-nd-harvest test-wasm test-graphics
	@echo "Integration test suite passed!"

test-wasm: npm-build-all
	@echo "=== Running WebAssembly and NPM test suites across external/ ==="
	@for d in stele bud corm joint islet lamina lemma sepal pitch hyle hyle-bud xylem chaff areole; do \
		if [ -d "external/lib$$d/npm" ]; then \
			echo "--> Testing @tty-pt/$$d..."; \
			if command -v timeout >/dev/null 2>&1; then \
				timeout 30s npm --prefix "external/lib$$d/npm" test || exit 1; \
			else \
				npm --prefix "external/lib$$d/npm" test || exit 1; \
			fi; \
		fi; \
	done
	@if [ -f "$$HOME/duna/scripts/unit.test.mjs" ]; then \
		echo "--> Verifying duna C99 & WASM unit tests..."; \
		(cd "$$HOME/duna" && node --test scripts/unit.test.mjs) || exit 1; \
	fi
	@echo "All external WebAssembly packages and duna verified successfully!"

test-e2e: test-data-dirs
	@if [ -n "$(FILE)" ]; then \
		AUTH_SKIP_CONFIRM=1 ./scripts/run-with-server.sh deno test --allow-all "tests/e2e/$(FILE)"; \
	else \
		AUTH_SKIP_CONFIRM=1 ./scripts/run-with-server.sh deno test --allow-all $(E2E_ARGS) tests/e2e/; \
	fi

e2e-tests: test-data-dirs
	AUTH_SKIP_CONFIRM=1 deno test --allow-all $(E2E_ARGS) tests/e2e/

restart:
	@pkill -f 'axil -C .* mods/core/core' || true
	@sleep 0.5
	@./start.sh &
	@sleep 1
	@curl -s --max-time 3 http://localhost:8080/ > /dev/null 2>&1 || { echo "Failed to start server"; exit 1; }
	@echo "Server restarted on :8080"

test: boundary-check unit-c-tests unit-tests pages-test integration-tests test-e2e

# depends on mods: check-no-tree-rpath inspects built artifacts, which must not
# be mid-relink when the check runs under -j
boundary-check: mods
	sh scripts/check-asset-sync.sh && sh scripts/check-module-boundaries.sh && sh scripts/check-ux-purity.sh && sh scripts/check-no-site-specific-js.sh && sh scripts/check-wasm-imports.sh && sh $(MPATH)/scripts/wasm-audit.sh $(WASM_AUDIT_FLAGS) htdocs/*.wasm && sh $(MPATH)/scripts/wasm-audit.sh --check-substrate --stele-wasm=external/libstele/npm/dist/stele.wasm external/*/npm/dist/*.wasm && sh scripts/check-no-tree-rpath.sh && sh scripts/check-no-impl-guards.sh && sh scripts/check-nd-encapsulation.sh && sh scripts/check-nd-no-static-load.sh && sh scripts/check-seven-architecture.sh && sh scripts/check-pkgconfig-versions.sh && sh scripts/check-docs.sh

check-makefiles:
	sh scripts/check-makefiles.sh

watch:
	./scripts/watch.sh

format:
	find mods external/libbud \( -name "*.c" -o -name "*.h" \) | xargs clang-format -i

lint:
	find mods external/libbud -name "*.c" -exec clang-tidy {} -- \
		-Iexternal/axil/include -Iexternal/libcorm/include \
		-Iexternal/libxylem/include -Iexternal/libbud/include \
		-Iexternal/libhyle/include \;

clean:
	@for p in $(INSTALL_PKGS); do \
		if [ -f "external/$$p/Makefile" ]; then $(MAKE) $(SUB_MAKE_INC) -C external/$$p wasmtarget= clean; fi; \
	done
	@for d in $(MOD_DIRS) $(CLIENT_DIRS); do $(MAKE) $(SUB_MAKE_INC) -C $$d clean; done
	@$(MAKE) -C apps/nd-native clean
	@$(MAKE) -C lib/bud-lamina clean
	@if [ "$(BUSINESS)" = "1" ] && [ -f .business/Makefile ]; then $(MAKE) $(SUB_MAKE_INC) -C .business clean; fi
	rm -rf $(SITE_WASM_BUILD_DIR) /tmp/site_wasm_build /tmp/site_unit_cache_$(REPO_CKSUM) htdocs/site.wasm

distclean: clean

# Debug/compilation capture targets
DEBUG_DIR := debug
BUILD_LOG_DIR := $(DEBUG_DIR)/builds
RUNTIME_LOG_DIR := $(DEBUG_DIR)/runtime
TEST_LOG_DIR := $(DEBUG_DIR)/tests

# Capture build output with timestamp
build-capture:
	@mkdir -p $(BUILD_LOG_DIR)
	@timestamp=$$(date +%Y-%m-%d_%H-%M-%S); \
	touch $(BUILD_LOG_DIR)/build_$$timestamp.log; \
	echo "=== Build started at $$(date) ===" >> $(BUILD_LOG_DIR)/build_$$timestamp.log; \
	$(Q)$(MAKE) 2>&1 | tee -a $(BUILD_LOG_DIR)/build_$$timestamp.log; \
	echo "=== Build completed at $$(date) ===" >> $(BUILD_LOG_DIR)/build_$$timestamp.log
	@echo "Build log saved to $(BUILD_LOG_DIR)/build_$$timestamp.log"

# Capture e2e test output
test-capture: test-data-dirs
	@mkdir -p $(TEST_LOG_DIR)
	@timestamp=$$(date +%Y-%m-%d_%H-%M-%S); \
	touch $(TEST_LOG_DIR)/test_$$timestamp.log; \
	echo "=== Tests started at $$(date) ===" >> $(TEST_LOG_DIR)/test_$$timestamp.log; \
	AUTH_SKIP_CONFIRM=1 DENO_JOBS=$${DENO_JOBS:-4} deno test --allow-all --parallel tests/e2e/ 2>&1 | tee -a $(TEST_LOG_DIR)/test_$$timestamp.log; \
	echo "=== Tests completed at $$(date) ===" >> $(TEST_LOG_DIR)/test_$$timestamp.log
	@echo "Test log saved to $(TEST_LOG_DIR)/test_$$timestamp.log"

# Capture single test output
test-single-capture: test-data-dirs
	@mkdir -p $(TEST_LOG_DIR)
	@timestamp=$$(date +%Y-%m-%d_%H-%M-%S); \
	test_file="$(TEST)"; \
	log="$(TEST_LOG_DIR)/test_$${test_file}_$${timestamp}.log"; \
	echo "=== Test $(TEST) started at $$(date) ===" > "$$log"; \
	AUTH_SKIP_CONFIRM=1 deno test --allow-all tests/e2e/$(TEST) 2>&1 | tee -a "$$log"; \
	echo "=== Test $(TEST) completed at $$(date) ===" >> "$$log"; \
	echo "Test log saved to $$log"

# Show recent debug logs
debug-logs:
	@echo "=== Recent Build Logs ==="; \
	ls -la $(BUILD_LOG_DIR)/*.log 2>/dev/null | tail -5; \
	echo ""; \
	echo "=== Recent Test Logs ==="; \
	ls -la $(TEST_LOG_DIR)/*.log 2>/dev/null | tail -5; \
	echo ""; \
	echo "=== Runtime Log (last 20 lines) ==="; \
	tail -20 $(RUNTIME_LOG_DIR)/axil.log 2>/dev/null || echo "No runtime log found"

# Clean debug logs
# Run hyle workspace crate tests (core, axil, source-corm)
hyle-tests:
	LIBRARY_PATH="$(REPO_DIR)/external/liblemma/lib:$${LIBRARY_PATH:-}" RUSTFLAGS="-l corm -l lemma" cargo test --workspace \
		--manifest-path external/libhyle/Cargo.toml 2>&1

debug-clean:
	rm -rf $(DEBUG_DIR)/*

doctor:
	@./scripts/doctor.sh

compile_commands.json:
	@./scripts/gen-compile-commands.sh

new-mod:
	@if [ -z "$(NAME)" ]; then \
		echo "Error: NAME is required. Example: make new-mod NAME=artist DISPLAY=Artist"; \
		exit 1; \
	fi
	@./scripts/scaffold-module.sh "$(NAME)" "$(DISPLAY)"

# Deploy JS/WASM/CSS to remote server (build wasm locally, deploy to OpenBSD)
DEPLOY_HOST ?= tty.pt
DEPLOY_PATH ?= /var/www/htdocs
PROD_ASSETS = $(DEPLOY_ASSETS) site.wasm

deploy-wasm: clients
	scp $(PROD_ASSETS:%=htdocs/%) \
	    $(DEPLOY_HOST):$(DEPLOY_PATH)/
	scp -r htdocs/snippets/ $(DEPLOY_HOST):$(DEPLOY_PATH)/

# End-to-end production deploy: detect subrepo release diffs -> gated release wave ->
# refresh prebuilt bundle & platform slices -> single-doas remote runtime & lease server cutover.
# Use `make deploy-plan` (or `make deploy DRY_RUN=1`) for a read-only preview.
DEPLOY_PREFIX ?= $(HOME)/.local

deploy:
	@if [ "$(BUSINESS)" = "1" ] && [ -f .business/scripts/deploy-tty-pt.sh ]; then \
		extra=""; \
		if [ "$(DRY_RUN)" = "1" ]; then extra="--dry-run"; fi; \
		PREFIX="$(DEPLOY_PREFIX)" sh .business/scripts/deploy-tty-pt.sh --host "$(DEPLOY_HOST)" $$extra $(DEPLOY_ARGS); \
	else \
		if [ "$(DRY_RUN)" = "1" ]; then \
			sh scripts/release-wave.sh plan; \
		else \
			sh scripts/release-wave.sh bump --apply && \
			sh scripts/release-preflight.sh --no-business && \
			sh scripts/release-wave.sh advance --from 0 --to 12 --apply && \
			$(MAKE) deploy-wasm DEPLOY_HOST="$(DEPLOY_HOST)"; \
		fi; \
	fi

deploy-plan:
	@$(MAKE) deploy DRY_RUN=1 BUSINESS="$(BUSINESS)" DEPLOY_HOST="$(DEPLOY_HOST)" DEPLOY_PREFIX="$(DEPLOY_PREFIX)" DEPLOY_ARGS="$(DEPLOY_ARGS)"

# NeverDark Full Universe Orchestration
ND_PORT ?= 8080
ND_PLANETS ?= 1
ND_DB ?= var/nd/universe.db

seed-universe:
	@./scripts/seed-nd-universe.sh "$(ND_DB)" $(ND_PLANETS)

test-universe:
	@sh tests/e2e/test_full_universe.sh

run-universe:
	@if [ ! -f "$(ND_DB)" ] || [ "$${RESEED:-0}" = "1" ]; then \
		echo "Seeding NeverDark universe into $(ND_DB) ($(ND_PLANETS) planets)..."; \
		./scripts/seed-nd-universe.sh "$(ND_DB)" $(ND_PLANETS); \
	fi
	@echo "Starting NeverDark universe on single port http://localhost:$(ND_PORT)/nd (Press Ctrl+C to stop) ..."
	@export PATH="$$PWD/external/axil/bin:$$PATH"; \
	export AXIL_ND_DB="$$PWD/$(ND_DB)"; \
	export AXIL_ND_HTDOCS="$$PWD/htdocs"; \
	. "$$PWD/scripts/nd-kernel-mods.sh"; \
	cd external/axil-nd && axil -d -A -p $(ND_PORT) -m "./lib/axil-nd:$$ND_KERNEL_MODS"

run-sector32:
	@$(MAKE) run-universe ND_PLANETS=32 ND_DB=var/nd/sector32.db

PLANT_ICON_BAKER = /tmp/bake-plant-icons_$(REPO_CKSUM)
plant-art:
	$(ECHO_V) "  BAKE    plant-art (31 canonical species)"
	$(Q)$(CC) -std=c99 -O2 -Wall -Wextra -Werror \
		-Iexternal/nd-plant/include -Iexternal/nd-world/include -Iexternal/libchaff/include \
		-o $(PLANT_ICON_BAKER) tools/bake-plant-icons.c \
		$$(pkg-config --cflags --libs libpng 2>/dev/null || echo -lpng -lz) -lm
	$(Q)rm -rf external/nd-plant/art/plant
	$(Q)$(PLANT_ICON_BAKER) --out external/nd-plant/art/plant
	$(Q)if [ -d external/axil-nd/art ]; then \
		rm -rf external/axil-nd/art/plant && mkdir -p external/axil-nd/art/plant && \
		cp -f -R external/nd-plant/art/plant/. external/axil-nd/art/plant/; \
	fi
	$(Q)rm -rf htdocs/nd/art/plant && mkdir -p htdocs/nd/art/plant && \
		cp -f -R external/nd-plant/art/plant/. htdocs/nd/art/plant/
	$(Q)rm -f $(PLANT_ICON_BAKER)

setup-hooks:
	@sh scripts/install-hooks.sh "$(CURDIR)"

preflight:
	@sh scripts/preflight.sh $(PREFLIGHT_ARGS) "$(or $(REPO),.)"

.PHONY: all business mods clients site-wasm _site_wasm_skip nd-native lamina-lib run dev clean distclean format lint test unit-c-tests unit-tests standalone-unit-tests pages-test integration-tests e2e-tests hyle-tests test-data-dirs build-capture test-capture test-single-capture debug-logs debug-clean deploy deploy-plan deploy-wasm $(LIB_STD_TARGETS) $(LIB_AXIL_TARGETS) hyle-source hyle-bud axil-hyle qsys-lib noise-lib chunk-lib transp-lib pi-mm-zip nd-libs install install-libs install-jail print-prefix boundary-check check-makefiles doctor compile_commands.json new-mod test-mod test-fast test-integration test-wasm test-graphics test-nd-harvest test-seven-regression test-e2e restart npm-build-all npm-test-all stage-assets assets-sync seed-universe test-universe run-universe run-sector32 plant-art setup-hooks preflight
