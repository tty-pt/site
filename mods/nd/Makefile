REPO_ROOT != cd ../.. && pwd
WASM_PATH ?= $(REPO_ROOT)/htdocs

include nd-common.mk

TARGET ?= $(MOD_OUT_DIR)nd.so

ND_UX_SRCS = $(ND_UX_C_REL:%=ux/%) $(ND_UX_CX_REL:%=ux/%)
ND_SEVEN_SHADER_GEN = $(ND_SEVEN_SHADER_BASES:%=seven/%.gen.c)
ND_SEVEN_PARTS = $(ND_SEVEN_CORE_REL:%=seven/%) $(ND_SEVEN_SHADER_GEN)
ND_SHARED_SRCS = $(ND_UX_SRCS) $(ND_SEVEN_PARTS) $(ND_COMMON_EXTRA_SRCS)

SRC = nd.c $(ND_SHARED_SRCS)
EXTRA_CFLAGS += $(ND_COMMON_INCS)
EXTRA_LDLIBS += -lbud -laxil -lxylem -lhyle-bud -lstele -lm

WASM_TARGETS = $(WASM_PATH)/nd.wasm $(WASM_PATH)/nd_worker.wasm
nd-src = $(ND_SHARED_SRCS) $(REPO_ROOT)/external/libxylem/src/libxylem-wasm.c $(REPO_ROOT)/mods/common/site_wasm_app.c
nd-cflags = $(ND_COMMON_INCS)
nd-wasm-allowed = $(REPO_ROOT)/external/axil/wasm-allowed-imports.lst $(REPO_ROOT)/external/axil-tty/wasm-allowed-imports.lst $(REPO_ROOT)/external/liblamina/wasm-allowed-imports.lst
nd-opt-cflags = -O3 -msimd128 -DXXH_NO_XXH3
nd-ldflags = -Wl,-z,stack-size=524288 -Wl,--stack-first
WASM_EXTRA_DEPS = $(ND_SEVEN_SHADER_GEN)

include ../../external/libhyle-bud/hyle-bud-wasm.mk
nd-src += $(HYLE_BUD_WASM_SRC)
nd-cflags += $(HYLE_BUD_WASM_CFLAGS)

USE_SITE_UI = 1

include ../../build.mk

ND_GLSL_MACRO_HDRS = $(REPO_ROOT)/external/libchaff/include/ttypt/chaff_glsl.h $(REPO_ROOT)/external/nd-world/include/nd/field_glsl.h seven/nd_seven_shader.h
seven/nd_seven_gl_shaders.gen.c: seven/nd_seven_gl_shaders.c seven/nd_biome_table.h
seven/nd_seven_gl_shaders_terrain.gen.c: seven/nd_seven_gl_shaders_terrain.c
seven/nd_seven_gl_shaders_water.gen.c: seven/nd_seven_gl_shaders_water.c
seven/nd_seven_gl_shaders_clouds.gen.c: seven/nd_seven_gl_shaders_clouds.c
seven/nd_seven_gl_shaders_entities.gen.c: seven/nd_seven_gl_shaders_entities.c
seven/nd_seven_gl_shaders_post.gen.c: seven/nd_seven_gl_shaders_post.c
$(ND_SEVEN_SHADER_GEN): $(ND_GLSL_MACRO_HDRS) $(REPO_ROOT)/scripts/minify-glsl-c.py
	$(ECHO_V) "  MINIFY  $@"
	$(Q)python3 -B $(REPO_ROOT)/scripts/minify-glsl-c.py \
		--macro-header $(REPO_ROOT)/external/libchaff/include/ttypt/chaff_glsl.h \
		--macro-header $(REPO_ROOT)/external/nd-world/include/nd/field_glsl.h \
		--macro-header seven/nd_seven_shader.h \
		$(@:.gen.c=.c) $@

ND_UX_HDRS = ux/nd_ui.h ux/nd_ui_internal.h ux/nd_lamina.h
ND_SEVEN_HDRS = seven/nd_seven.h seven/nd_seven_internal.h seven/nd_seven_scene.h seven/nd_seven_boot.h seven/nd_biome_table.h seven/nd_flora_world.h seven/nd_room_objects.h seven/nd_seven_atlas.h seven/nd_seven_atlas_draw.h seven/nd_seven_compute.h seven/nd_seven_customizer.h seven/nd_seven_gl.h seven/nd_seven_gl_internal.h seven/nd_seven_gl_shaders_internal.h seven/nd_seven_ground.h seven/nd_seven_jobs.h seven/nd_seven_mesh3d.h seven/nd_seven_motion.h seven/nd_seven_objects.h seven/nd_seven_shader.h seven/nd_seven_veg.h

ND_AREOLE_DEPS != for f in $(REPO_ROOT)/external/libareole/src/*.c $(REPO_ROOT)/external/libareole/src/*.h $(REPO_ROOT)/external/libareole/include/ttypt/*.h; do [ -f "$$f" ] && echo "$$f"; done || true
ND_PLANT_HDRS != for f in $(REPO_ROOT)/external/nd-plant/include/nd/*.h; do [ -f "$$f" ] && echo "$$f"; done || true

$(TARGET): $(ND_SEVEN_SHADER_GEN) $(ND_UX_HDRS) $(ND_SEVEN_HDRS) $(ND_AREOLE_DEPS) $(ND_PLANT_HDRS) $(REPO_ROOT)/external/nd-world/include/nd/field.h $(REPO_ROOT)/external/nd-world/include/nd/cover.h

$(WASM_PATH)/nd.wasm: $(ND_SEVEN_SHADER_GEN) $(nd-src) $(ND_UX_HDRS) $(ND_SEVEN_HDRS) $(ND_AREOLE_DEPS) $(ND_PLANT_HDRS) $(REPO_ROOT)/external/nd-seven/include/nd/seven-world.h $(REPO_ROOT)/external/nd-world/include/nd/field.h $(REPO_ROOT)/external/nd-world/include/nd/cover.h $(REPO_ROOT)/external/axil-nd/include/nd/bcp.h $(REPO_ROOT)/external/axil/include/ttypt/axil-ws.h $(REPO_ROOT)/external/liblamina/include/ttypt/lam.h

ND_WORKER_SRC = seven/nd_seven_worker.c seven/nd_seven_jobs.c seven/nd_seven_mesh3d.c seven/nd_flora_world.c seven/nd_room_objects.c
ND_WORKER_HDRS = seven/nd_seven_compute.h seven/nd_seven_jobs.h seven/nd_seven_mesh3d.h seven/nd_flora_world.h seven/nd_room_objects.h \
	$(ND_PLANT_HDRS) \
	$(REPO_ROOT)/external/nd-mob/include/nd/mob_atlas.h \
	$(REPO_ROOT)/external/nd-world/include/nd/field.h \
	$(REPO_ROOT)/external/nd-world/include/nd/cover.h \
	$(REPO_ROOT)/external/nd-seven/include/nd/seven-world.h \
	$(REPO_ROOT)/external/libareole/include/ttypt/areole.h \
	$(REPO_ROOT)/external/libstele/include/ttypt/iso.h
ND_WORKER_CFLAGS = -O3 -msimd128 -DXXH_NO_XXH3 \
	-fno-math-errno -ffunction-sections -fdata-sections -DNDEBUG -D__wasm__ \
	--target=wasm32-wasi -fvisibility=hidden \
	-I$(REPO_ROOT)/mods/nd/seven \
	-I$(REPO_ROOT)/external/libstele/include \
	-I$(REPO_ROOT)/external/libareole/include \
	-I$(REPO_ROOT)/external/libchaff/include \
	-I$(REPO_ROOT)/external/nd-world/include \
	-I$(REPO_ROOT)/external/nd-seven/include \
	-I$(REPO_ROOT)/external/nd-plant/include \
	-I$(REPO_ROOT)/external/nd-mob/include \
	-I$(REPO_ROOT)/external/nd-stone/include \
	-I$(REPO_ROOT)/include
ND_WORKER_LDFLAGS = -mexec-model=reactor -Wl,--gc-sections -Wl,--no-entry -Wl,--strip-debug \
	-Wl,--export=stl_job_alloc -Wl,--export=stl_job_free -Wl,--export=stl_job_exec -Wl,--export=_initialize \
	-Wl,-z,stack-size=262144 -Wl,--stack-first

$(WASM_PATH)/nd_worker.wasm: $(ND_WORKER_SRC) $(ND_WORKER_HDRS)
	@if printf '\043include <stdlib.h>\nint main(void){return 0;}\n' | $(WASI_CC) $(WASM_CFLAGS) -x c - -c -o /dev/null >/dev/null 2>&1; then \
		mkdir -p "$(WASM_PATH)"; \
		$(WASI_CC) $(ND_WORKER_CFLAGS) $(ND_WORKER_SRC) $(ND_WORKER_LDFLAGS) -lm -o "$@.tmp.$$$$" || { rm -f "$@.tmp.$$$$"; exit 1; }; \
		mv -f "$@.tmp.$$$$" "$@"; \
		sh $(REPO_ROOT)/scripts/check-wasm-imports.sh "$@" || { rm -f "$@"; exit 1; }; \
		echo "  WASM    $@ ($$(wc -c < "$@") bytes)"; \
	else \
		echo "  SKIP    $@ (WASI toolchain not available)"; \
	fi
