/* Native companion to ux/list.c: schema-driven column
 * collection, filter-option resolution, query whitelisting and the
 * source_query fill for any list-grade surface (index lists, grp/gig
 * song pickers). Compiled once into index and exposed through XY.
 * NEVER include from a WASM TU (axil/corm/source calls). */

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <hyle-source/hyle_source.h>

/* ── moved verbatim from mods/index/index.c ────────────────── */

static int idx_resolve_filter_options(
        const char *target_source, unsigned target_hd, list_opt_t *pool,
        int pool_avail)
{
	unsigned row_hd;
	char display_field[64] = "";
	int nopts = 0;
	uint32_t cur;
	const void *key;
	const void *val;

	(void)target_hd;
	if (!target_source || !target_source[0] || pool_avail <= 0)
		return 0;

	row_hd = source_get_data_hd(target_source);
	if (!row_hd)
		return 0;

	hyle_source_get_display_field(
	        target_source, display_field, sizeof(display_field));

	cur = corm_iter(row_hd, NULL, 0);
	while (corm_next(&key, &val, cur) && nopts < pool_avail) {
		const char *row_id = (const char *)key;
		strncpy(pool[nopts].id, row_id, sizeof(pool[nopts].id) - 1);
		pool[nopts].id[sizeof(pool[nopts].id) - 1] = '\0';
		hyle_source_get_item_label(
		        target_source, row_id, display_field, pool[nopts].label,
		        sizeof(pool[nopts].label));
		nopts++;
	}
	corm_fin(cur);

	return nopts;
}

static void idx_schema_col_set(
        col_t *col, const char *key, const char *label, const char *schema)
{
	int t;
	char ts[64] = "";
	char fs[16] = "";
	int m;

	memset(col, 0, sizeof(*col));
	strncpy(col->key, key, sizeof(col->key) - 1);
	if (label && label[0])
		strncpy(col->label, label, sizeof(col->label) - 1);
	else {
		col_tok_label(col->label, sizeof(col->label), key);
		if (col->label[0] >= 'a')
			col->label[0] -= 32;
	}

	if (!schema || schema[0] != '{')
		return;
	m = sscanf(
	        schema, "{\"t\":%d,\"s\":\"%63[^\"]\",\"f\":\"%15[^\"]\"", &t,
	        ts, fs);
	if (m >= 1)
		col->type = t;
	if (m >= 2 && ts[0])
		strncpy(col->target_source, ts, sizeof(col->target_source) - 1);
	if (m >= 3 && fs[0])
		strncpy(col->filter, fs, sizeof(col->filter) - 1);
}

static int idx_schema_collect(
        const char *dataset_id, const source_list_view_t *view, col_t *cols,
        int max_cols)
{
	unsigned schema_hd;
	int n = 0;
	size_t i;
	uint32_t cur;
	const void *key;
	const void *val;

	schema_hd = source_get_schema_hd(dataset_id);
	if (!schema_hd)
		return 0;

	if (view && view->fields && view->field_count > 0) {
		for (i = 0; i < view->field_count && n < max_cols; i++) {
			val = corm_get(schema_hd, view->fields[i].name);
			if (!val)
				continue;
			idx_schema_col_set(
			        &cols[n], view->fields[i].name,
			        view->fields[i].label, val);
			n++;
		}
	} else {
		val = corm_get(schema_hd, "title");
		if (val) {
			idx_schema_col_set(
			        &cols[0], "title", "Title", (const char *)val);
			return 1;
		}
		cur = corm_iter(schema_hd, NULL, 0);
		while (n < max_cols && corm_next(&key, &val, cur)) {
			if (strcmp((const char *)key, "id") == 0)
				continue;
			idx_schema_col_set(
			        &cols[n], (const char *)key, NULL,
			        (const char *)val);
			n++;
		}
		corm_fin(cur);
	}
	return n;
}

static const char *idx_resolve_refs(const col_t *col, const char *raw)
{
	static char buf[4096];
	static char last_target[64] = "";
	static char display_field[64] = "";
	const char *df;

	if (!raw || !raw[0] || !col->target_hd)
		return raw;

	if (strcmp(last_target, col->target_source) != 0) {
		display_field[0] = '\0';
		hyle_source_get_display_field(
		        col->target_source, display_field, sizeof(display_field));
		strncpy(last_target, col->target_source,
		        sizeof(last_target) - 1);
	}

	df = display_field[0] ? display_field : NULL;
	if (!df)
		return raw;

	buf[0] = '\0';
	{
		const char *p = raw;
		while (*p) {
			const char *nl = strchr(p, '\n');
			size_t llen = nl ? (size_t)(nl - p) : strlen(p);
			if (llen > 0) {
				char num[32];
				size_t cplen = llen < sizeof(num) - 1
				                       ? llen
				                       : sizeof(num) - 1;
				memcpy(num, p, cplen);
				num[cplen] = '\0';
				const char *slug = NULL;
				const char *name = NULL;
				/* Try position lookup first */
				if (num[0] >= '0' && num[0] <= '9') {
					uint32_t pos = (uint32_t)atoi(num);
					slug = corm_get_key(
					        col->target_hd, pos);
				}
				/* If not a position or not found, treat as
				 * raw slug */
				if (!slug)
					slug = num;
				if (slug) {
					char name_key[320];
					snprintf(
					        name_key, sizeof(name_key),
					        "%s:%s", slug, df);
					name = (const char *)corm_get(
					        col->target_hd, name_key);
					if (buf[0])
						strncat(buf, ", ",
						        sizeof(buf) -
						                strlen(buf) -
						                1);
					strncat(buf, name ? name : slug,
					        sizeof(buf) - strlen(buf) - 1);
				}
			}
			if (!nl)
				break;
			p = nl + 1;
		}
	}

	if (!buf[0])
		return raw;

	return buf;
}

/* ── query-string shaping ────────────────────────────────────────────
 * Two modes:
 *  - Picker (allow_fields=0): strict WHITELIST — only control keys
 *    survive. Detail pages carry viewer prefs (t/b/f/l/m/z) which must
 *    never become bogus field filters.
 *  - Index list (allow_fields=1): BLACKLIST — arbitrary schema fields
 *    (title=, author=, ...) ARE legitimate filters; strip only the
 *    reserved single-letter pref keys. */

static const char *const LF_PREF_KEYS[] = {
	"t", "b", "f", "l", "m", "z", "format", NULL
};

static int lf_key_is(const char *k, size_t n, const char *name)
{
	size_t l = strlen(name);

	return n == l && memcmp(k, name, l) == 0;
}

/* Rewrite the per_page value inside an already-cleaned query string so
 * the source engine never materializes more rows than list_state_t can
 * hold (LIST_MAX_ROWS). */
static void lf_qs_rewrite_per_page(char *qs, size_t cap, unsigned v)
{
	char val[16];
	char *p, *e;
	size_t vl, rest;

	snprintf(val, sizeof(val), "%u", v);
	vl = strlen(val);
	p = strstr(qs, "per_page=");
	if (!p)
		return;
	p += 9;
	e = p;
	while (*e && *e != '&')
		e++;
	rest = strlen(e);
	if ((size_t)(p - qs) + vl + rest >= cap)
		return;
	memmove(p + vl, e, rest + 1);
	memcpy(p, val, vl);
}

static int lf_str_case_cmp(const char *s1, const char *s2)
{
	if (!s1) s1 = "";
	if (!s2) s2 = "";
	while (*s1 && *s2) {
		unsigned char c1 = (unsigned char)*s1;
		unsigned char c2 = (unsigned char)*s2;
		if (c1 >= 'A' && c1 <= 'Z') c1 += ('a' - 'A');
		if (c2 >= 'A' && c2 <= 'Z') c2 += ('a' - 'A');
		if (c1 != c2)
			return (int)c1 - (int)c2;
		s1++;
		s2++;
	}
	return (int)(unsigned char)*s1 - (int)(unsigned char)*s2;
}

static void lf_sort_ids(const char **ids, int nids, unsigned fields_hd,
                        const char *sort_field, int sort_asc)
{
	if (!ids || nids <= 1 || !sort_field || !sort_field[0] || !fields_hd)
		return;

	const char **vals = (const char **)malloc((size_t)nids * sizeof(char *));
	if (!vals)
		return;

	for (int i = 0; i < nids; i++) {
		if (!ids[i]) {
			vals[i] = "";
			continue;
		}
		char fkey[256];
		snprintf(fkey, sizeof(fkey), "%s:%s", ids[i], sort_field);
		const char *v = (const char *)corm_get(fields_hd, fkey);
		vals[i] = (v && v[0]) ? v : ids[i];
	}

	for (int gap = nids / 2; gap > 0; gap /= 2) {
		for (int i = gap; i < nids; i++) {
			const char *temp_id = ids[i];
			const char *temp_val = vals[i];
			int j;
			for (j = i; j >= gap; j -= gap) {
				int cmp = lf_str_case_cmp(vals[j - gap], temp_val);
				if (!sort_asc)
					cmp = -cmp;
				if (cmp > 0) {
					ids[j] = ids[j - gap];
					vals[j] = vals[j - gap];
				} else {
					break;
				}
			}
			ids[j] = temp_id;
			vals[j] = temp_val;
		}
	}
	free(vals);
}

static void list_fill_qs_clean(const char *raw, char *out, size_t outlen)
{
	const char *p;
	size_t pos = 0;
	int first = 1;

	out[0] = '\0';
	if (!raw)
		return;
	p = raw;
	while (*p) {
		const char *amp = strchr(p, '&');
		size_t plen = amp ? (size_t)(amp - p) : strlen(p);
		const char *eq = memchr(p, '=', plen);
		size_t klen = eq ? (size_t)(eq - p) : 0;
		int keep = 0;

		if (eq) {
			keep = lf_key_is(p, klen, "q") ||
			       lf_key_is(p, klen, "custom") ||
			       lf_key_is(p, klen, "sort") ||
			       lf_key_is(p, klen, "page") ||
			       lf_key_is(p, klen, "per_page") ||
			       lf_key_is(p, klen, "data") ||
			       lf_key_is(p, klen, "format") ||
			       lf_key_is(p, klen, "type");
		}
		if (keep && plen > 0) {
			size_t n;
			if (!first && pos + 1 < outlen)
				out[pos++] = '&';
			n = plen;
			if (pos + n > outlen - 1)
				n = outlen - 1 - pos;
			memcpy(out + pos, p, n);
			pos += n;
			out[pos] = '\0';
			first = 0;
		}
		p += plen;
		if (*p)
			p++;
	}
}

static void list_fill_qs_strip_prefs(const char *raw, char *out, size_t outlen)
{
	const char *p;
	size_t pos = 0;
	int first = 1;
	int i;

	out[0] = '\0';
	if (!raw)
		return;
	p = raw;
	while (*p) {
		const char *amp = strchr(p, '&');
		size_t plen = amp ? (size_t)(amp - p) : strlen(p);
		const char *eq = memchr(p, '=', plen);
		size_t klen = eq ? (size_t)(eq - p) : 0;
		int drop = 0;

		if (eq) {
			for (i = 0; LF_PREF_KEYS[i]; i++) {
				if (lf_key_is(p, klen, LF_PREF_KEYS[i])) {
					drop = 1;
					break;
				}
			}
		}
		if (!drop && plen > 0) {
			size_t n;
			if (!first && pos + 1 < outlen)
				out[pos++] = '&';
			n = plen;
			if (pos + n > outlen - 1)
				n = outlen - 1 - pos;
			memcpy(out + pos, p, n);
			pos += n;
			out[pos] = '\0';
			first = 0;
		}
		p += plen;
		if (*p)
			p++;
	}
}

/* Fill `state` (caller zeroes it and sets module[/username] first) from
 * `raw_qs`: parse params, collect schema columns + currents + options,
 * run source_query on the shaped qs (see query-string shaping note
 * above; allow_fields=1 for index lists, 0 for detail-page pickers),
 * slice locally like the list page does, strdup display window into
 * state.ids/values. state->query mirrors the qs handed to source_query.
 * Returns 0 ok; -1 when source_query failed (cols/q/custom remain
 * valid so the filter chrome still renders; nids=total=0).
 * Free with list_fill_free() after render. */
XY_IMPL(int, list_fill_state,
	list_state_t *, state,
	const char *, dataset_id,
	const char *, raw_qs,
	int, allow_fields)
{
	col_t cols[LIST_MAX_COLS];
	const char *all_ids[1024];
	char page_buf[64] = { 0 }, per_page_buf[64] = { 0 };
	char sort_field[64] = { 0 }, custom_buf[8] = { 0 };
	uint32_t page = 1, per_page = LIST_DEFAULT_PER_PAGE;
	int sort_asc;
	int ncols, nid_all = 0;
	unsigned result_hd, fields_hd;
	const char *total_str;
	uint32_t cur;
	const void *key;
	const void *val;
	uint32_t offset, disp_count;
	int disp_nids, i, j;
	int per_page_clamped;
	const source_list_view_t *view;

	view = source_get_list_view(dataset_id);
	snprintf(
	        state->display_name, sizeof(state->display_name), "%s",
	        view && view->display_name ? view->display_name
	                                   : state->module);
	if (view && view->content_field) {
		snprintf(
		        state->content_field, sizeof(state->content_field),
		        "%s", view->content_field);
		snprintf(
		        state->content_label, sizeof(state->content_label),
		        "%s",
		        view->content_label ? view->content_label : "Content");
		snprintf(
		        state->content_placeholder,
		        sizeof(state->content_placeholder), "%s",
		        view->content_placeholder ? view->content_placeholder
		                                  : "");
	}

	idx_query_param(raw_qs, "page", page_buf, sizeof(page_buf));
	if (page_buf[0]) {
		page = (uint32_t)atoi(page_buf);
		state->has_page = 1;
	}
	idx_query_param(raw_qs, "per_page", per_page_buf, sizeof(per_page_buf));
	per_page_clamped = 0;
	if (per_page_buf[0]) {
		per_page = (uint32_t)atoi(per_page_buf);
		if (per_page > LIST_MAX_ROWS) {
			per_page = LIST_MAX_ROWS;
			per_page_clamped = 1;
		}
	}
	idx_parse_sort(raw_qs, sort_field, sizeof(sort_field), &sort_asc);
	snprintf(
	        state->sort_field, sizeof(state->sort_field), "%s", sort_field);
	state->sort_asc = sort_asc;
	state->page = (int)page;
	state->per_page = (int)per_page;
	idx_query_param(raw_qs, "custom", custom_buf, sizeof(custom_buf));
	state->custom = strcmp(custom_buf, "1") == 0;
	idx_query_param(raw_qs, "q", state->q, sizeof(state->q));

	ncols = idx_schema_collect(dataset_id, view, cols, LIST_MAX_COLS);
	state->ncols = ncols;

	state->nopts = 0;
	for (i = 0; i < ncols; i++) {
		char cur_buf[512] = "";

		snprintf(
		        state->cols[i].key, sizeof(state->cols[i].key), "%s",
		        cols[i].key);
		snprintf(
		        state->cols[i].label, sizeof(state->cols[i].label),
		        "%s", cols[i].label);
		state->cols[i].type = cols[i].type;
		snprintf(
		        state->cols[i].target_source,
		        sizeof(state->cols[i].target_source), "%s",
		        cols[i].target_source);
		snprintf(
		        state->cols[i].filter, sizeof(state->cols[i].filter),
		        "%s", cols[i].filter);

		if (cols[i].target_source[0] && !cols[i].target_hd)
			cols[i].target_hd =
			        source_get_fields_hd(cols[i].target_source);

		{
			int is_multi =
			        cols[i].type == HYLE_FIELD_MULTI_REFERENCE;

			if (!is_multi &&
			    cols[i].type == HYLE_FIELD_REFERENCE &&
			    (strcmp(cols[i].filter, "multiselect") == 0 ||
			     strcmp(cols[i].filter, "grid") == 0))
				is_multi = 1;
			if (is_multi && cols[i].target_hd) {
				idx_query_params_join(
				        raw_qs, cols[i].key,
				        state->cols[i].current,
				        sizeof(state->cols[i].current));
			} else {
				idx_query_param(
				        raw_qs, cols[i].key, cur_buf,
				        sizeof(cur_buf));
				snprintf(
				        state->cols[i].current,
				        sizeof(state->cols[i].current), "%s",
				        cur_buf);
			}
		}

		if (cols[i].target_hd &&
		    (cols[i].type == HYLE_FIELD_REFERENCE ||
		     cols[i].type == HYLE_FIELD_MULTI_REFERENCE))
		{
			int n = idx_resolve_filter_options(
			        cols[i].target_source, cols[i].target_hd,
			        state->opts + state->nopts,
			        LIST_MAX_OPTS - state->nopts);
			state->cols[i].opt_start = state->nopts;
			state->cols[i].opt_count = n;
			state->nopts += n;
		}
	}

	if (allow_fields)
		list_fill_qs_strip_prefs(
		        raw_qs, state->query, sizeof(state->query));
	else
		list_fill_qs_clean(raw_qs, state->query, sizeof(state->query));

	char query_for_source[512] = { 0 };
	const char *qp = state->query;
	size_t qpos = 0;
	int qfirst = 1;
	while (*qp) {
		const char *amp = strchr(qp, '&');
		size_t seg_len = amp ? (size_t)(amp - qp) : strlen(qp);
		if (seg_len > 0) {
			int is_p = (seg_len >= 5 && strncmp(qp, "page=", 5) == 0) ||
			           (seg_len >= 9 && strncmp(qp, "per_page=", 9) == 0);
			if (!is_p) {
				if (!qfirst && qpos + 1 < sizeof(query_for_source) - 1)
					query_for_source[qpos++] = '&';
				size_t cp = (qpos + seg_len < sizeof(query_for_source) - 1)
				        ? seg_len
				        : (sizeof(query_for_source) - 1 - qpos);
				memcpy(query_for_source + qpos, qp, cp);
				qpos += cp;
				query_for_source[qpos] = '\0';
				qfirst = 0;
			}
		}
		qp += seg_len;
		if (*qp == '&')
			qp++;
	}

	result_hd = source_query(dataset_id, query_for_source);
	if (!result_hd) {
		state->nids = 0;
		state->total = 0;
		return -1;
	}

	total_str = (const char *)corm_get(result_hd, "__total__");
	state->total = total_str ? atoi(total_str) : 0;

	{
		const source_def_t *sdef = source_find(dataset_id);
		const char *items_path =
		        (sdef && sdef->items_path && sdef->items_path[0])
		                ? sdef->items_path
		                : NULL;
		const char *doc_root = getenv("DOCUMENT_ROOT");
		int filtered = 0;

		if (!doc_root || !doc_root[0])
			doc_root = ".";

		cur = corm_iter(result_hd, NULL, 0);
		while (nid_all < 1024 && corm_next(&key, &val, cur)) {
			const char *item_id = (const char *)key;
			if (strcmp(item_id, "__total__") == 0)
				continue;
			if (items_path) {
				char item_dir[PATH_MAX];
				struct stat st;
				if (snprintf(item_dir, sizeof(item_dir),
				             "%s/%s/%s", doc_root, items_path,
				             item_id) < (int)sizeof(item_dir) &&
				    stat(item_dir, &st) == 0 &&
				    S_ISDIR(st.st_mode) &&
				    !item_can_read(item_dir, state->username))
				{
					filtered++;
					continue;
				}
			}
			all_ids[nid_all++] = item_id;
		}
		corm_fin(cur);
		if (filtered > 0)
			state->total = (state->total > filtered)
			                       ? (state->total - filtered)
			                       : 0;
	}

	fields_hd = source_get_fields_hd(dataset_id);
	if (state->sort_field[0] && nid_all > 1)
		lf_sort_ids(all_ids, nid_all, fields_hd, state->sort_field, state->sort_asc);

	/* Local slicing: apply page/per_page window over all matching ids.
	 * disp_count is clamped to LIST_MAX_ROWS: state->ids/values are
	 * fixed-size arrays and a wider window overflows into values[] and
	 * corrupts the heap (double free in list_fill_free). */
	if (per_page_clamped)
		lf_qs_rewrite_per_page(
		        state->query, sizeof(state->query), per_page);

	offset = (page > 0 ? page - 1 : 0) * per_page;
	if (offset >= (uint32_t)nid_all) {
		offset = 0;
		disp_count = 0;
	} else {
		disp_count = per_page;
		if (offset + disp_count > (uint32_t)nid_all)
			disp_count = (uint32_t)nid_all - offset;
	}
	if (disp_count > LIST_MAX_ROWS)
		disp_count = LIST_MAX_ROWS;

	disp_nids = (int)disp_count;
	for (i = 0; i < disp_nids; i++) {
		state->ids[i] = strdup(all_ids[offset + i]);
		if (!state->ids[i])
			break;
	}
	disp_nids = i;
	state->nids = disp_nids;

	for (i = 0; i < disp_nids; i++) {
		for (j = 0; j < ncols; j++) {
			char fkey[256];
			const char *fval;

			snprintf(
			        fkey, sizeof(fkey), "%s:%s", state->ids[i],
			        cols[j].key);
			fval = (const char *)corm_get(fields_hd, fkey);
			if (!fval || !fval[0]) {
				if (j == 0 && state->ids[i])
					fval = state->ids[i];
				else
					fval = "";
			}
			if (j > 0 &&
			    (cols[j].type == HYLE_FIELD_MULTI_REFERENCE ||
			     cols[j].type == HYLE_FIELD_REFERENCE) &&
			    cols[j].target_hd)
				fval = idx_resolve_refs(&cols[j], fval);
			state->values[i * ncols + j] = strdup(fval);
		}
	}

	corm_close(result_hd);
	return 0;
}

XY_IMPL(int, list_fill_free, list_state_t *, state)
{
	int i, j;

	if (!state)
		return -1;
	for (i = 0; i < state->nids; i++) {
		free((void *)state->ids[i]);
		for (j = 0; j < state->ncols; j++)
			free((void *)state->values[i * state->ncols + j]);
	}
	state->nids = 0;
	return 0;
}
