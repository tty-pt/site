#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ttypt/axil.h>
#include <ttypt/xy-mod.h>

#include "../common/common.h"
#include "../common/ux/site_ui.h"
#include "../index/index.h"
#include "ux/resume_core.h"
#include "ux/resume_ui.h"

static int resume_page_handler(int fd, char *body)
{
	(void)body;
	char qs[4096] = { 0 };
	char user[ENV_VALUE_LEN] = { 0 };
	char state_json[2048] = { 0 };
	resume_ctx_t ctx;

	axil_env_get(fd, qs, sizeof(qs), "QUERY_STRING");
	axil_env_get(fd, user, sizeof(user), "REMOTE_USER");

	resume_ctx_init(&ctx);
	snprintf(ctx.user, sizeof(ctx.user), "%s", user);
	if (qs[0])
		resume_apply_qs(&ctx, qs);

	resume_state_to_json(&ctx, state_json, sizeof(state_json));
	char *state_head = site_ui_state_head(state_json);

	size_t head_sz = (state_head ? strlen(state_head) : 0) + 128;
	char *extra_head = malloc(head_sz);
	if (!extra_head) {
		free(state_head);
		return server_error(fd, "OOM");
	}
	snprintf(extra_head, head_sz,
	         "<link rel=\"stylesheet\" href=\"/resume.css\">\n%s",
	         state_head ? state_head : "");
	free(state_head);

	bud_arena *arena = bud_arena_new(16384);
	bud_arena *prev = bud_arena_push(arena);
	bud_node *root = resume_ui_render(&ctx, NULL);
	bud_arena_pop(prev);

	int rc = site_ui_respond_page(
	        fd, "Resume Search", "/resume", "\xf0\x9f\x93\x84",
	        user, extra_head, "resume", root);

	if (root)
		bud_free(root);
	bud_arena_free(arena);
	free(extra_head);
	return rc;
}

XY_MODULE_API void xy_install(void)
{
	xy_load("./mods/common/common");

	axil_register_handler("GET:/resume", resume_page_handler);
	axil_register_handler("GET:/resume/", resume_page_handler);
}
