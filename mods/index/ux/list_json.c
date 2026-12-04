#ifndef INDEX_UX_LIST_JSON_C
#define INDEX_UX_LIST_JSON_C

#include <ttypt/iso_json.h>

/* Serialize the list state for the WASM enhancement bundle.
 * Returns 0 on success, -1 when the buffer was too small (caller should
 * fall back to pure SSR — the enhancement is additive). */
int list_state_to_json(const list_state_t *state, char *out, size_t out_sz)
{
	iso_json_w_t w;
	int i;

	if (!out || out_sz == 0 || !state)
		return -1;

	iso_json_w_init(&w, out, out_sz);
	w.html_safe = 1;
	iso_json_obj_begin(&w);
	iso_json_kv_str(&w, "module", state->module);
	iso_json_kv_str(&w, "display_name", state->display_name);
	iso_json_kv_str(&w, "content_field", state->content_field);
	iso_json_kv_str(&w, "content_label", state->content_label);
	iso_json_kv_str(&w, "content_placeholder", state->content_placeholder);
	iso_json_kv_str(&w, "username", state->username);
	iso_json_kv_str(&w, "query", state->query);
	iso_json_kv_int(&w, "custom", state->custom);
	iso_json_kv_str(&w, "q", state->q);
	iso_json_kv_str(&w, "sort_field", state->sort_field);
	iso_json_kv_str(&w, "lang", state->lang);
	iso_json_kv_int(&w, "sort_asc", state->sort_asc);
	iso_json_kv_int(&w, "page", state->page);
	iso_json_kv_int(&w, "per_page", state->per_page);
	iso_json_kv_int(&w, "total", state->total);
	iso_json_kv_int(&w, "has_page", state->has_page);
	iso_json_kv_int(&w, "ncols", state->ncols);

	iso_json_key(&w, "cols");
	iso_json_arr_begin(&w);
	for (i = 0; i < state->ncols; i++) {
		const list_col_t *col = &state->cols[i];
		iso_json_obj_begin(&w);
		iso_json_kv_str(&w, "key", col->key);
		iso_json_kv_str(&w, "label", col->label);
		iso_json_kv_int(&w, "type", col->type);
		iso_json_kv_str(&w, "target_source", col->target_source);
		iso_json_kv_str(&w, "filter", col->filter);
		iso_json_kv_str(&w, "current", col->current);
		if (col->opt_count > 0) {
			int k;
			iso_json_kv_int(&w, "noptions", col->opt_count);
			iso_json_key(&w, "opts");
			iso_json_arr_begin(&w);
			for (k = 0; k < col->opt_count; k++) {
				const list_opt_t *o =
				        &state->opts[col->opt_start + k];
				iso_json_obj_begin(&w);
				iso_json_kv_str(&w, "id", o->id);
				iso_json_kv_str(&w, "label", o->label);
				iso_json_obj_end(&w);
			}
			iso_json_arr_end(&w);
		}
		iso_json_obj_end(&w);
	}
	iso_json_arr_end(&w);

	iso_json_kv_int(&w, "nids", state->nids);
	iso_json_key(&w, "ids");
	iso_json_arr_begin(&w);
	for (i = 0; i < state->nids; i++)
		iso_json_str(&w, state->ids[i]);
	iso_json_arr_end(&w);

	iso_json_key(&w, "rows");
	iso_json_arr_begin(&w);
	for (i = 0; i < state->nids; i++) {
		int j;
		iso_json_arr_begin(&w);
		for (j = 0; j < state->ncols; j++)
			iso_json_str(&w, state->values[i * state->ncols + j]);
		iso_json_arr_end(&w);
	}
	iso_json_arr_end(&w);

	iso_json_obj_end(&w);
	return w.err ? -1 : 0;
}

/* ── JSON state reader (WASM side) ────────────────────────── */

static void
list_json_unescape_elem(const char *elem, size_t len, char *out, size_t out_sz)
{
	char wrap[4096];

	if (len + 6 >= sizeof(wrap))
		len = sizeof(wrap) - 7;
	snprintf(wrap, sizeof(wrap), "{\"v\":%.*s}", (int)len, elem);
	bud_json_str(wrap, "v", out, out_sz);
}

typedef struct {
	list_state_t *state;
	int slot;
	int max;
} list_fj_opts_ctx;

typedef struct {
	list_state_t *state;
	int col_index;
} list_fj_col_ctx;

typedef struct {
	const char **ids;
	int n;
	int max;
} list_fj_ids_ctx;

typedef struct {
	list_state_t *state;
	int row;
	int ncols;
	int col;
} list_fj_cell_ctx;

typedef struct {
	list_state_t *state;
	int row;
	int ncols;
} list_fj_row_ctx;

static void list_fj_opt(const char *elem, size_t len, void *user)
{
	list_fj_opts_ctx *ctx = (list_fj_opts_ctx *)user;
	list_opt_t *o;
	char opt_json[512];
	size_t n;

	if (ctx->slot >= ctx->max)
		return;
	n = len < sizeof(opt_json) - 1 ? len : sizeof(opt_json) - 1;
	memcpy(opt_json, elem, n);
	opt_json[n] = '\0';
	o = &ctx->state->opts[ctx->slot];
	bud_json_str(opt_json, "id", o->id, sizeof(o->id));
	bud_json_str(opt_json, "label", o->label, sizeof(o->label));
	ctx->slot++;
}

static void list_fj_col(const char *elem, size_t len, void *user)
{
	list_fj_col_ctx *ctx = (list_fj_col_ctx *)user;
	list_state_t *state = ctx->state;
	list_col_t *col;
	int nopts;

	if (ctx->col_index >= LIST_MAX_COLS)
		return;

	col = &state->cols[ctx->col_index];
	bud_json_str_len(elem, len, "key", col->key, sizeof(col->key));
	bud_json_str_len(elem, len, "label", col->label, sizeof(col->label));
	col->type = bud_json_int_len(elem, len, "type", 0);
	bud_json_str_len(
	        elem, len, "target_source", col->target_source,
	        sizeof(col->target_source));
	bud_json_str_len(elem, len, "filter", col->filter, sizeof(col->filter));
	bud_json_str_len(
	        elem, len, "current", col->current, sizeof(col->current));
	col->opt_start = state->nopts;
	col->opt_count = 0;

	nopts = bud_json_int_len(elem, len, "noptions", 0);
	if (nopts > 0) {
		list_fj_opts_ctx octx;

		octx.state = state;
		octx.slot = state->nopts;
		octx.max = LIST_MAX_OPTS;
		bud_json_array_for_each_key_len(
		        elem, len, "opts", list_fj_opt, &octx);
		col->opt_count = octx.slot - state->nopts;
		state->nopts = octx.slot;
	}
	state->ncols = ctx->col_index + 1;
	ctx->col_index++;
}

static void list_fj_id(const char *elem, size_t len, void *user)
{
	list_fj_ids_ctx *ctx = (list_fj_ids_ctx *)user;
	char tmp[256];

	if (ctx->n >= ctx->max)
		return;
	list_json_unescape_elem(elem, len, tmp, sizeof(tmp));
	ctx->ids[ctx->n] = strdup(tmp);
	if (ctx->ids[ctx->n])
		ctx->n++;
}

static void list_fj_cell(const char *elem, size_t len, void *user)
{
	list_fj_cell_ctx *ctx = (list_fj_cell_ctx *)user;
	char tmp[2048];

	if (ctx->col >= ctx->ncols || ctx->row >= LIST_MAX_ROWS)
		return;
	list_json_unescape_elem(elem, len, tmp, sizeof(tmp));
	ctx->state->values[ctx->row * ctx->ncols + ctx->col] = strdup(tmp);
	ctx->col++;
}

static void list_fj_row(const char *elem, size_t len, void *user)
{
	list_fj_row_ctx *ctx = (list_fj_row_ctx *)user;
	char row_json[8192];
	list_fj_cell_ctx cctx;
	size_t n;

	if (ctx->row >= LIST_MAX_ROWS)
		return;
	n = len < sizeof(row_json) - 1 ? len : sizeof(row_json) - 1;
	memcpy(row_json, elem, n);
	row_json[n] = '\0';

	cctx.state = ctx->state;
	cctx.row = ctx->row;
	cctx.ncols = ctx->ncols;
	cctx.col = 0;
	bud_json_array_for_each(row_json, list_fj_cell, &cctx);
	ctx->row++;
}

void list_state_from_json_len(list_state_t *state, const char *json, size_t len)
{
	list_fj_col_ctx cctx;
	list_fj_ids_ctx ictx;
	list_fj_row_ctx rctx;

	if (!state || !json)
		return;
	if (len == 0)
		len = strlen(json);
	memset(state, 0, sizeof(*state));

	bud_json_str_len(
	        json, len, "module", state->module, sizeof(state->module));
	bud_json_str_len(
	        json, len, "display_name", state->display_name,
	        sizeof(state->display_name));
	bud_json_str_len(
	        json, len, "content_field", state->content_field,
	        sizeof(state->content_field));
	bud_json_str_len(
	        json, len, "content_label", state->content_label,
	        sizeof(state->content_label));
	bud_json_str_len(
	        json, len, "content_placeholder", state->content_placeholder,
	        sizeof(state->content_placeholder));
	bud_json_str_len(
	        json, len, "username", state->username,
	        sizeof(state->username));
	bud_json_str_len(
	        json, len, "query", state->query, sizeof(state->query));
	state->custom = bud_json_int_len(json, len, "custom", 0) ? 1 : 0;
	bud_json_str_len(json, len, "q", state->q, sizeof(state->q));
	bud_json_str_len(
	        json, len, "sort_field", state->sort_field,
	        sizeof(state->sort_field));
	bud_json_str_len(
	        json, len, "lang", state->lang,
	        sizeof(state->lang));
	state->sort_asc = bud_json_int_len(json, len, "sort_asc", 1);
	state->page = bud_json_int_len(json, len, "page", 1);
	state->per_page = bud_json_int_len(json, len, "per_page", LIST_DEFAULT_PER_PAGE);
	state->total = bud_json_int_len(json, len, "total", 0);
	state->has_page = bud_json_int_len(json, len, "has_page", 0);

	cctx.state = state;
	cctx.col_index = 0;
	bud_json_array_for_each_key_len(json, len, "cols", list_fj_col, &cctx);

	state->nids = bud_json_int_len(json, len, "nids", 0);
	ictx.ids = state->ids;
	ictx.n = 0;
	ictx.max = LIST_MAX_ROWS;
	bud_json_array_for_each_key_len(json, len, "ids", list_fj_id, &ictx);
	if (ictx.n > 0 || state->nids == 0)
		state->nids = ictx.n;

	rctx.state = state;
	rctx.row = 0;
	rctx.ncols = state->ncols;
	bud_json_array_for_each_key_len(json, len, "rows", list_fj_row, &rctx);
}

void list_state_from_json(list_state_t *state, const char *json)
{
	size_t len = json ? strlen(json) : 0;
	list_state_from_json_len(state, json, len);
}

#endif
