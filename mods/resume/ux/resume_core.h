#ifndef RESUME_CORE_H
#define RESUME_CORE_H

#include <stddef.h>

#define RESUME_MAX_ENTRIES   24
#define RESUME_VEC_DIM       64
#define RESUME_ID_MAX        48
#define RESUME_NAME_MAX      64
#define RESUME_ROLE_MAX      96
#define RESUME_LOC_MAX       64
#define RESUME_SKILLS_MAX    256
#define RESUME_SUMMARY_MAX   384
#define RESUME_QUERY_MAX     256
#define RESUME_USER_MAX      128
#define RESUME_STATUS_MAX    160

typedef enum {
	RESUME_MODE_HYBRID = 0,
	RESUME_MODE_SEMANTIC = 1,
	RESUME_MODE_LEXICAL = 2
} resume_mode_t;

typedef struct {
	char id[RESUME_ID_MAX];
	char name[RESUME_NAME_MAX];
	char role[RESUME_ROLE_MAX];
	char location[RESUME_LOC_MAX];
	char skills[RESUME_SKILLS_MAX];
	char summary[RESUME_SUMMARY_MAX];
	int experience_years;
	int is_custom;
	float vec[RESUME_VEC_DIM];
} resume_entry_t;

typedef struct {
	int index;
	float score;
	float semantic_score;
	float lexical_score;
	int matched_terms;
} resume_hit_t;

typedef struct {
	resume_entry_t entries[RESUME_MAX_ENTRIES];
	int entry_count;

	char query[RESUME_QUERY_MAX];
	int min_years;
	resume_mode_t mode;
	int show_add_panel;
	char selected_id[RESUME_ID_MAX];
	char status_msg[RESUME_STATUS_MAX];
	char user[RESUME_USER_MAX];

	resume_hit_t hits[RESUME_MAX_ENTRIES];
	int hit_count;
} resume_ctx_t;

void resume_ctx_init(resume_ctx_t *ctx);
void resume_ctx_seed_defaults(resume_ctx_t *ctx);
int resume_ctx_add(
        resume_ctx_t *ctx,
        const char *name,
        const char *role,
        const char *location,
        const char *skills,
        const char *summary,
        int experience_years);
void resume_search_run(resume_ctx_t *ctx);
const char *resume_mode_name(resume_mode_t mode);
resume_mode_t resume_mode_parse(const char *s);
int resume_apply_qs(resume_ctx_t *ctx, const char *qs);
int resume_state_to_json(const resume_ctx_t *ctx, char *buf, size_t sz);
int resume_state_from_json(resume_ctx_t *ctx, const char *json, size_t len);

#endif /* RESUME_CORE_H */
