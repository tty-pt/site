/*
 * resume_fe.c — Pure-C WebAssembly frontend for browser-local resume search.
 * Runs 100% client-side with zero server inference calls.
 */

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "bud/bud.h"
#include "bud/bud_app.h"
#include <ttypt/stele_wasm.h>
#include "../../common/site_wasm_app.h"

#include "resume_core.h"
#include "resume_ui.h"

static resume_ctx_t g_ctx;
static int g_initialized = 0;

static void ensure_init(void)
{
	if (!g_initialized) {
		resume_ctx_init(&g_ctx);
		g_initialized = 1;
	}
}

static int on_query_input(bud_event *event)
{
	const char *val = (const char *)event->user;
	ensure_init();
	snprintf(g_ctx.query, sizeof(g_ctx.query), "%s", val ? val : "");
	g_ctx.status_msg[0] = '\0';
	resume_search_run(&g_ctx);
	bud_app_set_state();
	return 1;
}

static int on_min_years_change(bud_event *event)
{
	const char *val = (const char *)event->user;
	int y = val ? atoi(val) : 0;
	if (y < 0) y = 0;
	if (y > 30) y = 30;
	ensure_init();
	g_ctx.min_years = y;
	resume_search_run(&g_ctx);
	bud_app_set_state();
	return 1;
}

static int resume_stl_init(const char *json, int len)
{
	resume_state_from_json(&g_ctx, json, len > 0 ? (size_t)len : 0);
	g_initialized = 1;
	return 0;
}

static bud_node *resume_stl_render(void)
{
	static const resume_ui_hooks_t hooks = {
		.on_query_input = on_query_input,
		.on_min_years_change = on_min_years_change
	};
	ensure_init();
	return resume_ui_render(&g_ctx, &hooks);
}

static void resume_stl_action(int action_id, const char *data)
{
	ensure_init();
	if (!data) data = "";

	switch (action_id) {
	case RESUME_ACT_MODE:
		g_ctx.mode = resume_mode_parse(data);
		g_ctx.status_msg[0] = '\0';
		resume_search_run(&g_ctx);
		break;
	case RESUME_ACT_PRESET:
		snprintf(g_ctx.query, sizeof(g_ctx.query), "%s", data);
		g_ctx.status_msg[0] = '\0';
		resume_search_run(&g_ctx);
		break;
	case RESUME_ACT_FORM:
		resume_apply_qs(&g_ctx, data);
		break;
	case RESUME_ACT_TOGGLE_ADD:
		if (strcmp(data, "close") == 0)
			g_ctx.show_add_panel = 0;
		else
			g_ctx.show_add_panel = !g_ctx.show_add_panel;
		break;
	case RESUME_ACT_SELECT:
		snprintf(g_ctx.selected_id, sizeof(g_ctx.selected_id), "%s", data);
		break;
	case RESUME_ACT_RESET: {
		char user_copy[RESUME_USER_MAX];
		snprintf(user_copy, sizeof(user_copy), "%s", g_ctx.user);
		resume_ctx_init(&g_ctx);
		snprintf(g_ctx.user, sizeof(g_ctx.user), "%s", user_copy);
		break;
	}
	default:
		break;
	}
}

static void resume_stl_cleanup(void)
{
	memset(&g_ctx, 0, sizeof(g_ctx));
	g_initialized = 0;
}

BUD_WASM_MODULE_EXT(resume, resume_stl_init, resume_stl_render, resume_stl_action, NULL, resume_stl_cleanup, NULL);
