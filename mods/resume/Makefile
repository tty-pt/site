EXTRA_LDLIBS += -lbud -lhyle-bud -lstele -lm

SRC = resume.c ux/resume_core.c ux/resume_ui.c
WASM_TARGETS = $(WASM_PATH)/resume.wasm
resume-src = ux/resume_fe.c ux/resume_core.c ux/resume_ui.c $(REPO_ROOT)/mods/common/site_wasm_app.c

USE_SITE_UI = 1

include ../../build.mk
