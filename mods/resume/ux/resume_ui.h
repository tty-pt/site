#ifndef RESUME_UI_H
#define RESUME_UI_H

#include "bud/bud.h"
#include "resume_core.h"

#define RESUME_ACT_MODE       1
#define RESUME_ACT_PRESET     2
#define RESUME_ACT_FORM       3
#define RESUME_ACT_TOGGLE_ADD 4
#define RESUME_ACT_SELECT     5
#define RESUME_ACT_RESET      6

typedef struct {
	bud_event_handler_fn on_query_input;
	bud_event_handler_fn on_min_years_change;
} resume_ui_hooks_t;

bud_node *resume_ui_render(const resume_ctx_t *ctx, const resume_ui_hooks_t *hooks);

#endif /* RESUME_UI_H */
