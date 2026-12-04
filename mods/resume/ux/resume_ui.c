#include "resume_ui.h"
#include "site_ui.h"

#include <stdio.h>
#include <string.h>

static int resume_noop_handler(bud_event *event)
{
	(void)event;
	return 0;
}

static bud_node *el_cls(const char *tag, const char *cls)
{
	bud_node *n = bud_element(tag);
	if (cls && cls[0])
		bud_set_attr(n, "class", cls);
	return n;
}

static bud_node *text_el(const char *tag, const char *cls, const char *txt)
{
	bud_node *n = el_cls(tag, cls);
	bud_append(n, bud_text(txt ? txt : ""));
	return n;
}

static bud_node *action_btn(
        const char *cls, const char *label, int action_id, const char *payload)
{
	bud_node *b = el_cls("button", cls);
	bud_set_attr_lit(b, "type", "button");
	bud_set_attr_fmt(b, "data-action", "%d", action_id);
	bud_set_attr(b, "data-action-payload", payload ? payload : "");
	bud_append(b, bud_text(label));
	return b;
}

static bud_node *render_mode_tabs(const resume_ctx_t *ctx)
{
	static const struct {
		resume_mode_t mode;
		const char *key;
		const char *label;
	} modes[] = {
		{ RESUME_MODE_HYBRID,   "hybrid",   "Hybrid (Vector + Lexical)" },
		{ RESUME_MODE_SEMANTIC, "semantic", "Semantic (64-d Vectors)" },
		{ RESUME_MODE_LEXICAL,  "lexical",  "Lexical (Exact Terms)" }
	};

	bud_node *row = el_cls("div", "resume-mode-row");
	for (size_t i = 0; i < 3; i++) {
		int active = (ctx->mode == modes[i].mode);
		const char *cls = active ? "resume-tab is-active" : "resume-tab";
		bud_node *btn = action_btn(cls, modes[i].label, RESUME_ACT_MODE, modes[i].key);
		bud_set_attr_lit(btn, "aria-pressed", active ? "true" : "false");
		bud_append(row, btn);
	}
	return row;
}

static bud_node *render_quick_chips(void)
{
	static const struct {
		const char *label;
		const char *query;
	} presets[] = {
		{ "Systems / Kernel",   "linux kernel eBPF C" },
		{ "Local ML / OCR",     "quantization inference embeddings" },
		{ "Backend / Storage",  "distributed postgres rust" },
		{ "WASM / Frontend",    "webassembly browser ssr" },
		{ "Security / Fuzzing", "appsec fuzzing tls" },
		{ "Portugal",           "portugal" }
	};

	bud_node *row = el_cls("div", "resume-presets");
	bud_append(row, text_el("span", "resume-presets-label", "Try query:"));
	for (size_t i = 0; i < sizeof(presets) / sizeof(presets[0]); i++) {
		bud_append(row, action_btn("resume-chip", presets[i].label,
		                           RESUME_ACT_PRESET, presets[i].query));
	}
	return row;
}

static bud_node *render_add_panel(const resume_ctx_t *ctx)
{
	if (!ctx->show_add_panel)
		return NULL;

	bud_node *panel = el_cls("section", "resume-add-panel");
	bud_append(panel, text_el("h2", "resume-panel-title", "Index a Custom Resume (Browser-Only)"));
	bud_append(panel, text_el("p", "resume-panel-sub",
	        "Compiles a 64-dimensional FNV-1a concept vector directly inside WebAssembly memory. Nothing is uploaded to the server."));

	bud_node *form = el_cls("form", "resume-add-form");
	bud_set_attr_lit(form, "method", "GET");
	bud_set_attr_lit(form, "action", "/resume");

	bud_node *grid = el_cls("div", "resume-add-grid");

	bud_node *f_name = el_cls("label", "resume-field");
	bud_append(f_name, text_el("span", NULL, "Candidate Name *"));
	bud_node *in_name = bud_element("input");
	bud_set_attr_lit(in_name, "type", "text");
	bud_set_attr_lit(in_name, "name", "add_name");
	bud_set_attr_lit(in_name, "placeholder", "e.g. Ada Lovelace");
	bud_set_attr_lit(in_name, "required", "required");
	bud_append(f_name, in_name);
	bud_append(grid, f_name);

	bud_node *f_role = el_cls("label", "resume-field");
	bud_append(f_role, text_el("span", NULL, "Role / Title"));
	bud_node *in_role = bud_element("input");
	bud_set_attr_lit(in_role, "type", "text");
	bud_set_attr_lit(in_role, "name", "add_role");
	bud_set_attr_lit(in_role, "placeholder", "e.g. Compilers & WASM Engineer");
	bud_append(f_role, in_role);
	bud_append(grid, f_role);

	bud_node *f_loc = el_cls("label", "resume-field");
	bud_append(f_loc, text_el("span", NULL, "Location"));
	bud_node *in_loc = bud_element("input");
	bud_set_attr_lit(in_loc, "type", "text");
	bud_set_attr_lit(in_loc, "name", "add_location");
	bud_set_attr_lit(in_loc, "placeholder", "e.g. Lisbon, PT");
	bud_append(f_loc, in_loc);
	bud_append(grid, f_loc);

	bud_node *f_yrs = el_cls("label", "resume-field");
	bud_append(f_yrs, text_el("span", NULL, "Years Experience"));
	bud_node *in_yrs = bud_element("input");
	bud_set_attr_lit(in_yrs, "type", "number");
	bud_set_attr_lit(in_yrs, "name", "add_years");
	bud_set_attr_lit(in_yrs, "min", "0");
	bud_set_attr_lit(in_yrs, "max", "50");
	bud_set_attr_lit(in_yrs, "value", "5");
	bud_append(f_yrs, in_yrs);
	bud_append(grid, f_yrs);

	bud_append(form, grid);

	bud_node *f_skills = el_cls("label", "resume-field");
	bud_append(f_skills, text_el("span", NULL, "Skills (comma-separated)"));
	bud_node *in_skills = bud_element("input");
	bud_set_attr_lit(in_skills, "type", "text");
	bud_set_attr_lit(in_skills, "name", "add_skills");
	bud_set_attr_lit(in_skills, "placeholder", "C, WebAssembly, Linux, SQLite, Cryptography");
	bud_append(f_skills, in_skills);
	bud_append(form, f_skills);

	bud_node *f_sum = el_cls("label", "resume-field");
	bud_append(f_sum, text_el("span", NULL, "Summary"));
	bud_node *in_sum = bud_element("textarea");
	bud_set_attr_lit(in_sum, "name", "add_summary");
	bud_set_attr_lit(in_sum, "rows", "2");
	bud_set_attr_lit(in_sum, "placeholder", "Key achievements, systems built, domain focus...");
	bud_append(f_sum, in_sum);
	bud_append(form, f_sum);

	bud_node *actions = el_cls("div", "resume-form-actions");
	bud_node *submit = el_cls("button", "btn");
	bud_set_attr_lit(submit, "type", "submit");
	bud_append(submit, bud_text("Index Candidate in WASM"));
	bud_append(actions, submit);
	bud_append(actions, action_btn("resume-btn-ghost", "Cancel",
	                               RESUME_ACT_TOGGLE_ADD, "close"));
	bud_append(form, actions);
	bud_append(panel, form);
	return panel;
}

static bud_node *render_hit_card(const resume_ctx_t *ctx, const resume_hit_t *hit)
{
	const resume_entry_t *e = &ctx->entries[hit->index];
	int is_sel = (ctx->selected_id[0] && strcmp(ctx->selected_id, e->id) == 0);
	bud_node *card = el_cls("article", is_sel ? "resume-card is-selected" : "resume-card");

	bud_node *head = el_cls("div", "resume-card-head");
	bud_node *ident = el_cls("div", "resume-card-ident");
	bud_append(ident, text_el("h3", "resume-name", e->name));
	bud_append(ident, text_el("div", "resume-role", e->role));
	bud_append(head, ident);

	bud_node *scores = el_cls("div", "resume-scores");
	char score_buf[48];
	snprintf(score_buf, sizeof(score_buf), "%d%% match", (int)(hit->score * 100.0f + 0.5f));
	bud_append(scores, text_el("span", "resume-score-pill", score_buf));
	if (ctx->query[0]) {
		char bd[64];
		snprintf(bd, sizeof(bd), "vec %d%% · lex %d%%",
		         (int)(hit->semantic_score * 100.0f + 0.5f),
		         (int)(hit->lexical_score * 100.0f + 0.5f));
		bud_append(scores, text_el("span", "resume-score-sub", bd));
	}
	bud_append(head, scores);
	bud_append(card, head);

	char meta_buf[128];
	snprintf(meta_buf, sizeof(meta_buf), "%s · %d yrs exp%s",
	         e->location, e->experience_years, e->is_custom ? " · Local" : "");
	bud_append(card, text_el("div", "resume-meta", meta_buf));
	bud_append(card, text_el("p", "resume-summary", e->summary));

	/* Render comma-separated skill badges */
	bud_node *tags = el_cls("div", "resume-tags");
	const char *sp = e->skills;
	while (*sp) {
		while (*sp == ' ' || *sp == ',') sp++;
		if (!*sp) break;
		const char *comma = strchr(sp, ',');
		size_t len = comma ? (size_t)(comma - sp) : strlen(sp);
		while (len > 0 && sp[len - 1] == ' ') len--;
		if (len > 0) {
			char tag_buf[64];
			if (len >= sizeof(tag_buf)) len = sizeof(tag_buf) - 1;
			memcpy(tag_buf, sp, len);
			tag_buf[len] = '\0';
			bud_append(tags, text_el("span", "resume-tag", tag_buf));
		}
		sp += comma ? (size_t)(comma - sp) + 1 : strlen(sp);
	}
	bud_append(card, tags);

	bud_node *foot = el_cls("div", "resume-card-foot");
	bud_append(foot, action_btn("resume-btn-ghost",
	                            is_sel ? "Hide Vector Profile" : "Inspect Vector Profile",
	                            RESUME_ACT_SELECT, is_sel ? "" : e->id));
	bud_append(card, foot);

	if (is_sel) {
		bud_node *det = el_cls("div", "resume-vector-box");
		char vec_buf[256];
		snprintf(vec_buf, sizeof(vec_buf),
		         "64-d L2-normalized FNV-1a vector preview: [%.3f, %.3f, %.3f, %.3f, %.3f, %.3f, %.3f, %.3f, ...]",
		         e->vec[0], e->vec[1], e->vec[2], e->vec[3],
		         e->vec[4], e->vec[5], e->vec[6], e->vec[7]);
		bud_append(det, text_el("code", "resume-vector-code", vec_buf));
		bud_append(card, det);
	}

	return card;
}

bud_node *resume_ui_render(const resume_ctx_t *ctx, const resume_ui_hooks_t *hooks)
{
	bud_event_handler_fn q_cb = (hooks && hooks->on_query_input)
	        ? hooks->on_query_input : resume_noop_handler;
	bud_event_handler_fn y_cb = (hooks && hooks->on_min_years_change)
	        ? hooks->on_min_years_change : resume_noop_handler;

	bud_node *app = el_cls("div", "resume-demo");

	/* Header */
	bud_node *hdr = el_cls("header", "resume-hero");
	bud_node *title_row = el_cls("div", "resume-title-row");
	bud_append(title_row, text_el("h1", NULL, "Resume Hybrid Search"));
	bud_append(title_row, text_el("span", "resume-badge", "Pure-C WASM · Zero Server Inference"));
	bud_append(hdr, title_row);
	bud_append(hdr, text_el("p", "resume-subtitle",
	        "Browser-executable port of axil-resume-search. Ranks candidates using 64-dimensional hashed concept vectors plus weighted lexical matching directly in client memory."));
	bud_append(app, hdr);

	if (ctx->status_msg[0])
		bud_append(app, text_el("div", "resume-status", ctx->status_msg));

	/* Search & Filter bar (GET form: instant WASM action 3 + No-JS SSR fallback) */
	bud_node *form = el_cls("form", "resume-search-form");
	bud_set_attr_lit(form, "method", "GET");
	bud_set_attr_lit(form, "action", "/resume");

	bud_node *h_form = bud_element("input");
	bud_set_attr_lit(h_form, "type", "hidden");
	bud_set_attr_lit(h_form, "name", "form");
	bud_set_attr_lit(h_form, "value", "search");
	bud_append(form, h_form);

	bud_node *h_mode = bud_element("input");
	bud_set_attr_lit(h_mode, "type", "hidden");
	bud_set_attr_lit(h_mode, "name", "mode");
	bud_set_attr(h_mode, "value", resume_mode_name(ctx->mode));
	bud_append(form, h_mode);

	bud_node *controls = el_cls("div", "resume-controls");

	bud_node *q_in = el_cls("input", "resume-query-input");
	bud_set_attr_lit(q_in, "type", "search");
	bud_set_attr_lit(q_in, "name", "q");
	bud_set_attr_lit(q_in, "placeholder", "Search skills, roles, or concepts (e.g. kernel, backend, OCR, portugal)...");
	bud_set_attr(q_in, "value", ctx->query);
	bud_set_attr_lit(q_in, "autocomplete", "off");
	bud_bind_ctx_lit(q_in, "input", 1, q_cb, NULL, 0);
	bud_append(controls, q_in);

	bud_node *yrs_sel = el_cls("select", "resume-select");
	bud_set_attr_lit(yrs_sel, "name", "min_years");
	bud_set_attr_lit(yrs_sel, "aria-label", "Minimum experience");
	bud_bind_ctx_lit(yrs_sel, "change", 1, y_cb, NULL, 0);
	static const struct { int val; const char *label; } yrs_opts[] = {
		{ 0, "Any experience" },
		{ 3, "3+ years" },
		{ 5, "5+ years" },
		{ 8, "8+ years" },
		{ 10, "10+ years" }
	};
	for (size_t i = 0; i < sizeof(yrs_opts) / sizeof(yrs_opts[0]); i++) {
		bud_node *opt = bud_element("option");
		bud_set_attr_fmt(opt, "value", "%d", yrs_opts[i].val);
		if (ctx->min_years == yrs_opts[i].val)
			bud_set_attr_lit(opt, "selected", "selected");
		bud_append(opt, bud_text(yrs_opts[i].label));
		bud_append(yrs_sel, opt);
	}
	bud_append(controls, yrs_sel);

	bud_node *submit = el_cls("button", "btn");
	bud_set_attr_lit(submit, "type", "submit");
	bud_append(submit, bud_text("Search"));
	bud_append(controls, submit);

	bud_append(controls, action_btn("resume-btn-ghost",
	                                ctx->show_add_panel ? "Close Add Form" : "+ Add Resume",
	                                RESUME_ACT_TOGGLE_ADD, "toggle"));
	bud_append(controls, action_btn("resume-btn-ghost", "Reset",
	                                RESUME_ACT_RESET, "reset"));

	bud_append(form, controls);
	bud_append(form, render_mode_tabs(ctx));
	bud_append(app, form);

	bud_append(app, render_quick_chips());

	bud_node *add_panel = render_add_panel(ctx);
	if (add_panel)
		bud_append(app, add_panel);

	/* Summary bar */
	char count_buf[128];
	snprintf(count_buf, sizeof(count_buf),
	         "Showing %d of %d candidates · mode: %s",
	         ctx->hit_count, ctx->entry_count, resume_mode_name(ctx->mode));
	bud_append(app, text_el("div", "resume-count-bar", count_buf));

	/* Results list */
	bud_node *list = el_cls("div", "resume-results");
	if (ctx->hit_count == 0) {
		bud_append(list, text_el("div", "resume-empty",
		        "No candidates match your current query and experience filter. Try switching to Semantic mode or resetting filters."));
	} else {
		for (int i = 0; i < ctx->hit_count; i++)
			bud_append(list, render_hit_card(ctx, &ctx->hits[i]));
	}
	bud_append(app, list);

	bud_node *inner = site_ui_layout(
	        "Resume Search", "/resume", "\xf0\x9f\x93\x84",
	        ctx->user, NULL, app);

	bud_node *root = bud_element("div");
	bud_set_attr_lit(root, "id", "bud-root");
	bud_set_attr_lit(root, "data-slot", "1");
	bud_append(root, inner);
	return root;
}
