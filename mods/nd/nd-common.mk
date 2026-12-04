# Shared ND UX / Seven source lists and include paths for mods/nd and apps/nd-native.
# Expects REPO_ROOT to be defined by the includer.

ND_UX_CX_REL = \
	nd_settings_ui.cx \
	nd_customizer_ui.cx \
	nd_hud_ui.cx \
	nd_shell_ui.cx \
	nd_map_ui.cx \
	nd_dock_ui.cx \
	glue/attr_ui.cx \
	glue/equip_ui.cx

ND_UX_C_REL = \
	nd_ui.c \
	nd_win.c \
	nd_state_io.c \
	nd_scene.c \
	nd_lamina.c \
	glue/spell_ui.c \
	glue/fight_ui.c \
	glue/mortal_ui.c

ND_SEVEN_SHADER_BASES = \
	nd_seven_gl_shaders \
	nd_seven_gl_shaders_terrain \
	nd_seven_gl_shaders_water \
	nd_seven_gl_shaders_clouds \
	nd_seven_gl_shaders_entities \
	nd_seven_gl_shaders_post

ND_SEVEN_CORE_REL = \
	nd_seven.c \
	nd_seven_world_cull.c \
	nd_seven_customizer.c \
	nd_seven_meadow.c \
	nd_seven_scene_build.c \
	nd_seven_flora_emit.c \
	nd_seven_boot.c \
	nd_flora_world.c \
	nd_room_objects.c \
	nd_seven_atlas.c \
	nd_seven_atlas_draw.c \
	nd_seven_mesh3d.c \
	nd_seven_jobs.c \
	nd_seven_ground.c \
	nd_seven_motion.c \
	nd_seven_objects.c \
	nd_seven_scene.c \
	nd_seven_camera_math.c \
	nd_seven_noise_lut.c \
	nd_seven_env_eval.c \
	nd_seven_horizon.c \
	nd_seven_impostor_math.c \
	nd_seven_gl_mesh3d.c \
	nd_seven_gl_sprite.c \
	nd_seven_gl_impostor.c \
	nd_seven_gl_grass.c \
	nd_seven_gl_occ.c \
	nd_seven_gl_clouds.c \
	nd_seven_gl_core.c \
	nd_seven_gl_pipes.c \
	nd_seven_gl_terrain.c

ND_COMMON_EXTRA_SRCS = \
	$(REPO_ROOT)/external/libareole/src/areole.c \
	$(REPO_ROOT)/external/libcorolla/src/corolla.c \
	$(REPO_ROOT)/external/liblamina/src/particle.c \
	$(REPO_ROOT)/external/nd-mob-gl/src/libnd-mob-gl.c

ND_EXT_INC_PKGS = \
	libstele axil axil-nd axil-tty liblamina libxylem \
	libchaff libislet libareole libcorolla \
	nd-seven nd-plant nd-mob nd-mob-gl nd-stone \
	nd-attr nd-equip nd-spell nd-fight nd-mortal nd-world

ND_COMMON_INCS = \
	-I$(REPO_ROOT)/mods/common \
	-I$(REPO_ROOT)/mods/common/ux \
	-I$(REPO_ROOT)/mods/nd/ux \
	-I$(REPO_ROOT)/mods/nd/seven \
	-I$(REPO_ROOT)/include \
	$(ND_EXT_INC_PKGS:%=-I$(REPO_ROOT)/external/%/include)
