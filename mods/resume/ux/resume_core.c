#include "resume_core.h"

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bud/bud.h"

/* Lightweight concept bridges mapped to dedicated orthogonal vector axes (dims 48..63)
 * so semantic mode connects related technical terms with zero hash-sign cancellation
 * and zero server-side LLM/embedding dependency. */
typedef struct {
	const char *term;
	int axis; /* 0..15 -> mapped to vec[48 + axis] */
} concept_map_t;

#define RESUME_LEX_DIMS 48

static const concept_map_t g_concepts[] = {
	{ "c", 0 }, { "c99", 0 }, { "posix", 0 }, { "systems", 0 },
	{ "kernel", 0 }, { "linux", 0 }, { "embedded", 0 },
	{ "rtos", 0 }, { "firmware", 0 }, { "ebpf", 0 },
	{ "driver", 0 }, { "drivers", 0 }, { "memory", 0 },
	{ "wasm", 1 }, { "webassembly", 1 }, { "webgl", 1 }, { "browser", 1 },
	{ "react", 2 }, { "typescript", 2 }, { "javascript", 2 },
	{ "css", 2 }, { "ui", 2 }, { "ux", 2 }, { "frontend", 2 }, { "ssr", 2 },
	{ "go", 3 }, { "golang", 3 }, { "rust", 3 },
	{ "distributed", 3 }, { "microservices", 3 }, { "grpc", 3 },
	{ "kafka", 3 }, { "backend", 3 },
	{ "postgres", 4 }, { "postgresql", 4 }, { "sql", 4 },
	{ "sqlite", 4 }, { "redis", 4 }, { "storage", 4 }, { "database", 4 },
	{ "kubernetes", 5 }, { "docker", 5 }, { "terraform", 5 },
	{ "aws", 5 }, { "devops", 5 }, { "sre", 5 }, { "infra", 5 },
	{ "ml", 6 }, { "llm", 6 }, { "pytorch", 6 }, { "cuda", 6 },
	{ "nlp", 6 }, { "transformers", 6 }, { "rag", 6 }, { "ai", 6 },
	{ "embeddings", 6 }, { "inference", 6 }, { "neural", 6 },
	{ "quantization", 6 }, { "gguf", 6 }, { "ocr", 6 },
	{ "security", 7 }, { "appsec", 7 }, { "cryptography", 7 },
	{ "tls", 7 }, { "audit", 7 }, { "fuzzing", 7 },
	{ "lisbon", 8 }, { "porto", 8 }, { "braga", 8 }, { "pt", 8 }, { "portugal", 8 },
	{ "remote", 9 },
	{ NULL, -1 }
};

static uint32_t fnv1a_bytes(const char *s, size_t len)
{
	uint32_t h = 2166136261u;
	for (size_t i = 0; i < len; i++) {
		h ^= (unsigned char)s[i];
		h *= 16777619u;
	}
	return h;
}

static void add_feature(float vec[RESUME_VEC_DIM], const char *s, size_t len, float weight)
{
	uint32_t h = fnv1a_bytes(s, len);
	uint32_t idx = h % RESUME_LEX_DIMS;
	float sign = (h & 0x80000000u) ? -1.0f : 1.0f;
	vec[idx] += sign * weight;
}

static void normalize_vec(float vec[RESUME_VEC_DIM])
{
	float sum = 0.0f;
	for (int i = 0; i < RESUME_VEC_DIM; i++)
		sum += vec[i] * vec[i];
	if (sum <= 1e-12f)
		return;
	float inv = 1.0f / sqrtf(sum);
	for (int i = 0; i < RESUME_VEC_DIM; i++)
		vec[i] *= inv;
}

static void embed_text_into(float vec[RESUME_VEC_DIM], const char *text, float scale)
{
	if (!text || !text[0])
		return;

	char tok[64];
	size_t tlen = 0;
	const unsigned char *p = (const unsigned char *)text;

	while (1) {
		unsigned char c = *p;
		int is_word = isalnum(c) || c == '+' || c == '#' || c == '_';
		if (is_word && tlen + 1 < sizeof(tok)) {
			tok[tlen++] = (char)tolower(c);
		} else if (tlen > 0) {
			tok[tlen] = '\0';
			/* Whole-token feature */
			add_feature(vec, tok, tlen, 2.0f * scale);
			/* Character trigram features for typo/morphological resilience */
			if (tlen >= 3) {
				for (size_t i = 0; i + 3 <= tlen; i++)
					add_feature(vec, tok + i, 3, 0.55f * scale);
			}
			/* Orthogonal concept axis expansion */
			for (size_t k = 0; g_concepts[k].term; k++) {
				if (strcmp(tok, g_concepts[k].term) == 0) {
					int dim = RESUME_LEX_DIMS + g_concepts[k].axis;
					if (dim < RESUME_VEC_DIM)
						vec[dim] += 3.5f * scale;
				}
			}
			tlen = 0;
		}
		if (!c)
			break;
		p++;
	}
}

static void compute_entry_vec(resume_entry_t *e)
{
	memset(e->vec, 0, sizeof(e->vec));
	embed_text_into(e->vec, e->name, 0.8f);
	embed_text_into(e->vec, e->role, 1.8f);
	embed_text_into(e->vec, e->skills, 2.2f);
	embed_text_into(e->vec, e->summary, 1.2f);
	embed_text_into(e->vec, e->location, 0.9f);
	normalize_vec(e->vec);
}

static float cosine_sim(const float a[RESUME_VEC_DIM], const float b[RESUME_VEC_DIM])
{
	float dot = 0.0f;
	for (int i = 0; i < RESUME_VEC_DIM; i++)
		dot += a[i] * b[i];
	if (dot < 0.0f)
		return 0.0f;
	if (dot > 1.0f)
		return 1.0f;
	return dot;
}

static int str_contains_ci(const char *hay, const char *needle)
{
	if (!hay || !needle || !needle[0])
		return 0;
	size_t nlen = strlen(needle);
	for (const char *p = hay; *p; p++) {
		size_t i = 0;
		while (i < nlen && p[i] &&
		       tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
			i++;
		}
		if (i == nlen)
			return 1;
	}
	return 0;
}

static float lexical_score_entry(const resume_entry_t *e, const char *query, int *matched_terms_out)
{
	if (!query || !query[0]) {
		if (matched_terms_out) *matched_terms_out = 0;
		return 1.0f;
	}

	int total_terms = 0;
	int matched_terms = 0;
	float weighted = 0.0f;

	char tok[64];
	size_t tlen = 0;
	const unsigned char *p = (const unsigned char *)query;

	while (1) {
		unsigned char c = *p;
		int is_word = isalnum(c) || c == '+' || c == '#' || c == '_';
		if (is_word && tlen + 1 < sizeof(tok)) {
			tok[tlen++] = (char)tolower(c);
		} else if (tlen > 0) {
			tok[tlen] = '\0';
			total_terms++;
			float term_hit = 0.0f;
			if (str_contains_ci(e->skills, tok)) term_hit = 1.0f;
			else if (str_contains_ci(e->role, tok)) term_hit = 0.9f;
			else if (str_contains_ci(e->name, tok)) term_hit = 0.85f;
			else if (str_contains_ci(e->summary, tok)) term_hit = 0.7f;
			else if (str_contains_ci(e->location, tok)) term_hit = 0.65f;
			if (term_hit > 0.0f) {
				matched_terms++;
				weighted += term_hit;
			}
			tlen = 0;
		}
		if (!c)
			break;
		p++;
	}

	if (matched_terms_out)
		*matched_terms_out = matched_terms;
	if (total_terms == 0)
		return 1.0f;
	float s = weighted / (float)total_terms;
	return s > 1.0f ? 1.0f : s;
}

static void make_slug(const char *src, char *dst, size_t dst_sz)
{
	size_t w = 0;
	int prev_dash = 0;
	if (!src || !dst || dst_sz == 0)
		return;
	for (const unsigned char *p = (const unsigned char *)src; *p && w + 1 < dst_sz; p++) {
		if (isalnum(*p)) {
			dst[w++] = (char)tolower(*p);
			prev_dash = 0;
		} else if (!prev_dash && w > 0) {
			dst[w++] = '-';
			prev_dash = 1;
		}
	}
	if (w > 0 && dst[w - 1] == '-')
		w--;
	dst[w] = '\0';
	if (w == 0)
		snprintf(dst, dst_sz, "candidate");
}

void resume_ctx_init(resume_ctx_t *ctx)
{
	if (!ctx)
		return;
	memset(ctx, 0, sizeof(*ctx));
	ctx->mode = RESUME_MODE_HYBRID;
	resume_ctx_seed_defaults(ctx);
	resume_search_run(ctx);
}

static void push_builtin(
        resume_ctx_t *ctx,
        const char *id,
        const char *name,
        const char *role,
        const char *location,
        const char *skills,
        const char *summary,
        int years)
{
	if (!ctx || ctx->entry_count >= RESUME_MAX_ENTRIES)
		return;
	resume_entry_t *e = &ctx->entries[ctx->entry_count++];
	memset(e, 0, sizeof(*e));
	snprintf(e->id, sizeof(e->id), "%s", id);
	snprintf(e->name, sizeof(e->name), "%s", name);
	snprintf(e->role, sizeof(e->role), "%s", role);
	snprintf(e->location, sizeof(e->location), "%s", location);
	snprintf(e->skills, sizeof(e->skills), "%s", skills);
	snprintf(e->summary, sizeof(e->summary), "%s", summary);
	e->experience_years = years;
	e->is_custom = 0;
	compute_entry_vec(e);
}

void resume_ctx_seed_defaults(resume_ctx_t *ctx)
{
	if (!ctx)
		return;
	ctx->entry_count = 0;

	push_builtin(ctx,
	        "elena-rostova",
	        "Elena Rostova",
	        "Staff Systems & Kernel Engineer",
	        "Lisbon, PT (Remote)",
	        "C, Linux Kernel, eBPF, POSIX, WebAssembly, Lock-Free Queues, Performance",
	        "10 years designing low-latency networking stacks, custom memory arenas, and pure-C HTTP servers. Reduced p99 tail latency by 62% on bare-metal Linux clusters.",
	        10);

	push_builtin(ctx,
	        "mateo-silva",
	        "Mateo Silva",
	        "Senior ML & Local Inference Engineer",
	        "Porto, PT",
	        "PyTorch, CUDA, C++, Quantization, GGUF, RAG, Embeddings, OCR, NLP",
	        "Built hybrid vector+BM25 retrieval pipelines and 4-bit quantized vision-language OCR models running on consumer GPUs and edge devices.",
	        7);

	push_builtin(ctx,
	        "sofia-almeida",
	        "Sofia Almeida",
	        "Principal Distributed Backend Engineer",
	        "Berlin, DE (Remote)",
	        "Go, Rust, PostgreSQL, SQLite, Kafka, gRPC, Kubernetes, Microservices",
	        "Architected multi-region event-sourced ledgers handling 40k TPS with zero-downtime migrations and deterministic replay tests.",
	        9);

	push_builtin(ctx,
	        "kenji-takahashi",
	        "Kenji Takahashi",
	        "Senior Frontend & WebAssembly Architect",
	        "Tokyo, JP (Remote)",
	        "WebAssembly, TypeScript, React, WebGL, CSS, SSR, Accessibility, VDOM",
	        "Specializes in zero-framework progressive hydration, WebGL data visualizers, and offline-first browser tools compiling C/Rust to compact WASM bundles.",
	        6);

	push_builtin(ctx,
	        "inês-ferreira",
	        "Ines Ferreira",
	        "Embedded Firmware & RTOS Engineer",
	        "Braga, PT",
	        "C, ARM Cortex-M, RTOS, SPI, I2C, CAN, Hardware Bring-Up, Safety",
	        "Leads firmware bring-up and deterministic real-time control loops for industrial telemetry sensors and ultra-low-power BLE gateways.",
	        5);

	push_builtin(ctx,
	        "david-okafor",
	        "David Okafor",
	        "Security & Infrastructure Engineer",
	        "London, UK",
	        "AppSec, Cryptography, TLS, Fuzzing, Linux, Terraform, AWS, SRE",
	        "Runs continuous libFuzzer harnesses over C parsers, hardens CSP/chroot sandboxes, and automates zero-trust container deployments.",
	        8);
}

int resume_ctx_add(
        resume_ctx_t *ctx,
        const char *name,
        const char *role,
        const char *location,
        const char *skills,
        const char *summary,
        int experience_years)
{
	if (!ctx || !name || !name[0])
		return -1;
	if (ctx->entry_count >= RESUME_MAX_ENTRIES)
		return -2;

	resume_entry_t *e = &ctx->entries[ctx->entry_count];
	memset(e, 0, sizeof(*e));

	char base[36];
	make_slug(name, base, sizeof(base));
	snprintf(e->id, sizeof(e->id), "custom-%d-%s", ctx->entry_count + 1, base);
	snprintf(e->name, sizeof(e->name), "%s", name);
	snprintf(e->role, sizeof(e->role), "%s", (role && role[0]) ? role : "Software Engineer");
	snprintf(e->location, sizeof(e->location), "%s", (location && location[0]) ? location : "Remote");
	snprintf(e->skills, sizeof(e->skills), "%s", (skills && skills[0]) ? skills : "C, Systems");
	snprintf(e->summary, sizeof(e->summary), "%s",
	         (summary && summary[0]) ? summary : "Browser-indexed candidate profile.");
	if (experience_years < 0) experience_years = 0;
	if (experience_years > 50) experience_years = 50;
	e->experience_years = experience_years;
	e->is_custom = 1;
	compute_entry_vec(e);

	ctx->entry_count++;
	snprintf(ctx->selected_id, sizeof(ctx->selected_id), "%s", e->id);
	snprintf(ctx->status_msg, sizeof(ctx->status_msg),
	         "Indexed \"%s\" locally in browser WASM memory (0 server calls).", e->name);
	resume_search_run(ctx);
	return 0;
}

void resume_search_run(resume_ctx_t *ctx)
{
	if (!ctx)
		return;

	ctx->hit_count = 0;

	int has_query = (ctx->query[0] != '\0');
	float qvec[RESUME_VEC_DIM];
	memset(qvec, 0, sizeof(qvec));
	if (has_query) {
		embed_text_into(qvec, ctx->query, 1.0f);
		normalize_vec(qvec);
	}

	for (int i = 0; i < ctx->entry_count; i++) {
		const resume_entry_t *e = &ctx->entries[i];
		if (e->experience_years < ctx->min_years)
			continue;

		int matched = 0;
		float lex = lexical_score_entry(e, ctx->query, &matched);
		float sem = has_query ? cosine_sim(qvec, e->vec) : 1.0f;
		float combined = 1.0f;

		if (has_query) {
			if (ctx->mode == RESUME_MODE_LEXICAL) {
				combined = lex;
				if (combined <= 0.001f)
					continue;
			} else if (ctx->mode == RESUME_MODE_SEMANTIC) {
				combined = sem;
				if (combined <= 0.05f)
					continue;
			} else {
				/* Hybrid: 55% semantic vector similarity + 45% weighted lexical match */
				combined = 0.55f * sem + 0.45f * lex;
				if (combined <= 0.04f)
					continue;
			}
		} else {
			/* No query: rank gently by experience + custom recency */
			combined = 0.60f + 0.03f * (float)e->experience_years + (e->is_custom ? 0.15f : 0.0f);
			if (combined > 1.0f) combined = 1.0f;
		}

		resume_hit_t *h = &ctx->hits[ctx->hit_count++];
		h->index = i;
		h->score = combined;
		h->semantic_score = sem;
		h->lexical_score = lex;
		h->matched_terms = matched;
	}

	/* Simple insertion sort (N <= 24: branch-predictable, zero recursion/alloc) */
	for (int i = 1; i < ctx->hit_count; i++) {
		resume_hit_t key = ctx->hits[i];
		int j = i - 1;
		while (j >= 0 && ctx->hits[j].score < key.score) {
			ctx->hits[j + 1] = ctx->hits[j];
			j--;
		}
		ctx->hits[j + 1] = key;
	}
}

const char *resume_mode_name(resume_mode_t mode)
{
	switch (mode) {
	case RESUME_MODE_SEMANTIC: return "semantic";
	case RESUME_MODE_LEXICAL:  return "lexical";
	default:                   return "hybrid";
	}
}

resume_mode_t resume_mode_parse(const char *s)
{
	if (!s || !s[0])
		return RESUME_MODE_HYBRID;
	if (strcmp(s, "semantic") == 0)
		return RESUME_MODE_SEMANTIC;
	if (strcmp(s, "lexical") == 0)
		return RESUME_MODE_LEXICAL;
	return RESUME_MODE_HYBRID;
}

static int hex_val(char c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

static void url_decode_slice(const char *src, size_t len, char *dst, size_t dst_sz)
{
	size_t w = 0;
	if (!dst || dst_sz == 0)
		return;
	for (size_t i = 0; i < len && w + 1 < dst_sz; i++) {
		char c = src[i];
		if (c == '+') {
			dst[w++] = ' ';
		} else if (c == '%' && i + 2 < len) {
			int hi = hex_val(src[i + 1]);
			int lo = hex_val(src[i + 2]);
			if (hi >= 0 && lo >= 0) {
				dst[w++] = (char)((hi << 4) | lo);
				i += 2;
			} else {
				dst[w++] = c;
			}
		} else {
			dst[w++] = c;
		}
	}
	dst[w] = '\0';
}

int resume_apply_qs(resume_ctx_t *ctx, const char *qs)
{
	if (!ctx || !qs)
		return 0;

	const char *p = (*qs == '?') ? qs + 1 : qs;
	int saw_search_form = 0;
	char add_name[RESUME_NAME_MAX] = {0};
	char add_role[RESUME_ROLE_MAX] = {0};
	char add_loc[RESUME_LOC_MAX] = {0};
	char add_skills[RESUME_SKILLS_MAX] = {0};
	char add_summary[RESUME_SUMMARY_MAX] = {0};
	int add_years = 3;
	int has_q = 0;
	int has_min = 0;

	while (*p) {
		const char *amp = strchr(p, '&');
		size_t seg = amp ? (size_t)(amp - p) : strlen(p);
		const char *eq = memchr(p, '=', seg);
		if (eq) {
			char key[48];
			char val[RESUME_SUMMARY_MAX];
			size_t klen = (size_t)(eq - p);
			size_t vlen = seg - klen - 1;
			url_decode_slice(p, klen, key, sizeof(key));
			url_decode_slice(eq + 1, vlen, val, sizeof(val));

			if (strcmp(key, "q") == 0) {
				snprintf(ctx->query, sizeof(ctx->query), "%s", val);
				has_q = 1;
				saw_search_form = 1;
			} else if (strcmp(key, "mode") == 0) {
				ctx->mode = resume_mode_parse(val);
				saw_search_form = 1;
			} else if (strcmp(key, "min_years") == 0) {
				int y = atoi(val);
				if (y < 0) y = 0;
				if (y > 30) y = 30;
				ctx->min_years = y;
				has_min = 1;
				saw_search_form = 1;
			} else if (strcmp(key, "select") == 0) {
				snprintf(ctx->selected_id, sizeof(ctx->selected_id), "%s", val);
			} else if (strcmp(key, "add") == 0) {
				ctx->show_add_panel = (val[0] == '1');
			} else if (strcmp(key, "form") == 0 && strcmp(val, "search") == 0) {
				saw_search_form = 1;
			} else if (strcmp(key, "add_name") == 0) {
				snprintf(add_name, sizeof(add_name), "%s", val);
			} else if (strcmp(key, "add_role") == 0) {
				snprintf(add_role, sizeof(add_role), "%s", val);
			} else if (strcmp(key, "add_location") == 0) {
				snprintf(add_loc, sizeof(add_loc), "%s", val);
			} else if (strcmp(key, "add_skills") == 0) {
				snprintf(add_skills, sizeof(add_skills), "%s", val);
			} else if (strcmp(key, "add_summary") == 0) {
				snprintf(add_summary, sizeof(add_summary), "%s", val);
			} else if (strcmp(key, "add_years") == 0) {
				add_years = atoi(val);
			}
		}
		p += seg;
		if (*p == '&') p++;
	}

	/* If search form submitted with empty q/min_years (stele omits empty fields), clear them. */
	if (saw_search_form && !has_q)
		ctx->query[0] = '\0';
	if (saw_search_form && !has_min)
		ctx->min_years = 0;

	if (add_name[0]) {
		resume_ctx_add(ctx, add_name, add_role, add_loc, add_skills, add_summary, add_years);
		ctx->show_add_panel = 0;
	} else {
		resume_search_run(ctx);
	}
	return 0;
}

static size_t json_esc(const char *src, char *dst, size_t dst_sz)
{
	size_t w = 0;
	if (!dst || dst_sz == 0)
		return 0;
	if (!src)
		src = "";
	while (*src && w + 2 < dst_sz) {
		unsigned char c = (unsigned char)*src++;
		if (c == '"' || c == '\\') {
			dst[w++] = '\\';
			dst[w++] = (char)c;
		} else if (c == '\n') {
			dst[w++] = '\\';
			dst[w++] = 'n';
		} else if (c == '\r' || c == '\t') {
			dst[w++] = ' ';
		} else if (c == '<') {
			if (w + 6 >= dst_sz) break;
			memcpy(dst + w, "\\u003c", 6);
			w += 6;
		} else if (c >= 0x20) {
			dst[w++] = (char)c;
		}
	}
	dst[w] = '\0';
	return w;
}

int resume_state_to_json(const resume_ctx_t *ctx, char *buf, size_t sz)
{
	if (!ctx || !buf || sz < 64)
		return -1;
	char q_esc[RESUME_QUERY_MAX * 2];
	char sel_esc[RESUME_ID_MAX * 2];
	char usr_esc[RESUME_USER_MAX * 2];
	char st_esc[RESUME_STATUS_MAX * 2];
	json_esc(ctx->query, q_esc, sizeof(q_esc));
	json_esc(ctx->selected_id, sel_esc, sizeof(sel_esc));
	json_esc(ctx->user, usr_esc, sizeof(usr_esc));
	json_esc(ctx->status_msg, st_esc, sizeof(st_esc));

	int n = snprintf(buf, sz,
	        "{\"q\":\"%s\",\"mode\":\"%s\",\"min_years\":%d,"
	        "\"show_add\":%d,\"selected\":\"%s\",\"user\":\"%s\",\"status\":\"%s\"}",
	        q_esc, resume_mode_name(ctx->mode), ctx->min_years,
	        ctx->show_add_panel ? 1 : 0, sel_esc, usr_esc, st_esc);
	return (n > 0 && (size_t)n < sz) ? n : -1;
}

int resume_state_from_json(resume_ctx_t *ctx, const char *json, size_t len)
{
	if (!ctx)
		return -1;
	resume_ctx_init(ctx);
	if (!json || len == 0)
		return 0;

	char mode_buf[32] = {0};
	char num_buf[32] = {0};

	bud_json_str_len(json, len, "q", ctx->query, sizeof(ctx->query));
	bud_json_str_len(json, len, "mode", mode_buf, sizeof(mode_buf));
	if (mode_buf[0])
		ctx->mode = resume_mode_parse(mode_buf);

	bud_json_str_len(json, len, "min_years", num_buf, sizeof(num_buf));
	if (num_buf[0])
		ctx->min_years = atoi(num_buf);

	num_buf[0] = '\0';
	bud_json_str_len(json, len, "show_add", num_buf, sizeof(num_buf));
	if (num_buf[0])
		ctx->show_add_panel = (atoi(num_buf) != 0);

	bud_json_str_len(json, len, "selected", ctx->selected_id, sizeof(ctx->selected_id));
	bud_json_str_len(json, len, "user", ctx->user, sizeof(ctx->user));
	bud_json_str_len(json, len, "status", ctx->status_msg, sizeof(ctx->status_msg));

	resume_search_run(ctx);
	return 0;
}
