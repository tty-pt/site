#ifndef FORGE_COLLAB_H
#define FORGE_COLLAB_H

/*
 * mods/forge/forge_collab.h — Issues, comments, bounded bare forks,
 * format-patch PRs, in-memory bare-repo mergeability & Merge/Squash.
 *
 * State layout under <state_root>/<org>/<repo>/:
 *   next_id               (atomic sequential counter shared by issues & PRs)
 *   issues/<id>/meta      (key=value, 0640)
 *   issues/<id>/body.md
 *   issues/<id>/comments/<cid>.meta + <cid>.md
 *   pulls/<id>/meta       (key=value, 0640)
 *   pulls/<id>/body.md
 *   pulls/<id>/patch.diff (for format-patch PRs)
 *   pulls/<id>/comments/<cid>.meta + <cid>.md
 */

#include "forge_acl.h"
#include "forge_git.h"
#include <stddef.h>
#include <stdint.h>

#define FORGE_STATE_OPEN   0
#define FORGE_STATE_CLOSED 1
#define FORGE_STATE_MERGED 2

#define FORGE_VERDICT_COMMENT 0
#define FORGE_VERDICT_APPROVE 1
#define FORGE_VERDICT_CHANGES 2

#define FORGE_MAX_ISSUES      256
#define FORGE_MAX_PRS         256
#define FORGE_MAX_COMMENTS    256
#define FORGE_MAX_USER_FORKS  25
#define FORGE_MAX_BODY_BYTES  (256u * 1024u)
#define FORGE_MAX_PATCH_BYTES (2u * 1024u * 1024u)

typedef struct {
	uint32_t id;
	uint8_t  state; /* FORGE_STATE_OPEN / CLOSED */
	char     title[256];
	char     author[FORGE_MAX_USER];
	char     assignee[FORGE_MAX_USER];
	char     labels[256]; /* CSV */
	int64_t  created_at;
	int64_t  updated_at;
	char    *body;        /* heap-allocated on single get (caller frees); NULL on list */
} forge_issue_t;

typedef struct {
	uint32_t id;
	char     author[FORGE_MAX_USER];
	char     file_path[256]; /* optional for PR line comments */
	int32_t  line_num;       /* 0 = general comment; >0 = line */
	uint8_t  verdict;        /* FORGE_VERDICT_* */
	int64_t  created_at;
	char    *body;           /* heap-allocated (caller frees) */
} forge_comment_t;

typedef struct {
	uint32_t id;
	uint8_t  state;    /* FORGE_STATE_OPEN / CLOSED / MERGED */
	uint8_t  is_patch; /* 0 = git branch/fork PR, 1 = format-patch upload */
	char     title[256];
	char     author[FORGE_MAX_USER];
	char     base_ref[FORGE_MAX_REF];
	char     head_org[FORGE_MAX_ORG];
	char     head_repo[FORGE_MAX_REPO];
	char     head_ref[FORGE_MAX_REF];
	char     head_sha[FORGE_MAX_SHA];
	char     merge_sha[FORGE_MAX_SHA];
	int64_t  created_at;
	int64_t  updated_at;
	char    *body;     /* heap-allocated on single get (caller frees); NULL on list */
} forge_pr_t;

void forge_comments_free(forge_comment_t *arr, size_t n);

/* ── Issues ───────────────────────────────────────────────────── */

int forge_issue_create(const char *state_root, const char *org, const char *repo,
                       const char *author, const char *title, const char *body,
                       const char *labels, const char *assignee,
                       uint32_t *out_id);

int forge_issue_get(const char *state_root, const char *org, const char *repo,
                    uint32_t id, forge_issue_t *out);

/* state_filter: -1 = all, 0 = open, 1 = closed.
 * label_filter / query: optional case-insensitive filters (NULL or "" = none).
 * Returns count >= 0 sorted newest-first (by id desc). */
int forge_issue_list(const char *state_root, const char *org, const char *repo,
                     int state_filter, const char *label_filter,
                     const char *query,
                     forge_issue_t *out, size_t max_out);

int forge_issue_set_state(const char *state_root, const char *org, const char *repo,
                          uint32_t id, uint8_t new_state);

int forge_issue_comment_add(const char *state_root, const char *org, const char *repo,
                            uint32_t issue_id, const char *author, const char *body,
                            uint32_t *out_cid);

int forge_issue_comments_list(const char *state_root, const char *org, const char *repo,
                              uint32_t issue_id, forge_comment_t *out, size_t max_out);

/* ── Bounded Bare Forks (--shared) ────────────────────────────── */

/* Fork <git_root>/<src_org>/<src_repo>.git -> <git_root>/<user>/<src_repo>.git.
 * Returns: 0 on success, -2 if fork already exists, -3 if user fork quota exceeded,
 *          -4 if permission denied, -1 on other error. */
int forge_repo_fork(const char *git_root, const char *src_org, const char *src_repo,
                    const char *user, size_t max_user_forks, const char *hook_src);

/* ── Pull Requests & Bare-Repo Merge/Squash ───────────────────── */

/* Create PR from a branch (same repo or fork) by fetching head_ref into
 * target bare repo's refs/pulls/<id>/head. */
int forge_pr_create_ref(const char *state_root, const char *git_root,
                        const char *org, const char *repo,
                        const char *author, const char *title, const char *body,
                        const char *base_ref,
                        const char *head_org, const char *head_repo,
                        const char *head_ref,
                        uint32_t *out_id);

/* Create PR from uploaded/pasted `git format-patch` text (zero fork needed). */
int forge_pr_create_patch(const char *state_root, const char *org, const char *repo,
                          const char *author, const char *title, const char *body,
                          const char *base_ref,
                          const char *patch_text, size_t patch_len,
                          uint32_t *out_id);

int forge_pr_get(const char *state_root, const char *org, const char *repo,
                 uint32_t id, forge_pr_t *out);

/* state_filter: -1 = all, 0 = open, 1 = closed, 2 = merged. */
int forge_pr_list(const char *state_root, const char *org, const char *repo,
                  int state_filter, forge_pr_t *out, size_t max_out);

int forge_pr_set_state(const char *state_root, const char *org, const char *repo,
                       uint32_t id, uint8_t new_state);

int forge_pr_comment_add(const char *state_root, const char *org, const char *repo,
                         uint32_t pr_id, const char *author,
                         const char *file_path, int32_t line_num,
                         uint8_t verdict, const char *body,
                         uint32_t *out_cid);

int forge_pr_comments_list(const char *state_root, const char *org, const char *repo,
                           uint32_t pr_id, forge_comment_t *out, size_t max_out);

/* In-memory mergeability check via `git merge-tree --write-tree` (no checkout!).
 * Sets *out_mergeable = 1 if clean, 0 if conflicting (details in conflict_buf).
 * Returns 0 on successful check, -1 on git/ref error. */
int forge_pr_check_mergeable(const char *repo_dir, const char *base_ref,
                             uint32_t pr_id, int *out_mergeable,
                             char *conflict_buf, size_t conflict_sz);

/* Fetch commits and unified diff for a PR (supports both ref PRs and patch PRs). */
int forge_pr_diff_and_commits(const char *state_root, const char *repo_dir,
                              const char *org, const char *repo,
                              const forge_pr_t *pr,
                              forge_commit_t *out_commits, size_t max_commits,
                              size_t *out_commit_count,
                              char **out_diff, size_t *out_diff_len);

/* Perform bare-repo Merge (squash=0) or Squash (squash=1) via:
 *   git merge-tree --write-tree -> git commit-tree -> git update-ref (CAS).
 * Returns: 0 on success, -2 on merge conflict, -3 if PR not open/mergeable,
 *          -1 on other error. */
int forge_pr_merge(const char *state_root, const char *repo_dir,
                   const char *org, const char *repo,
                   uint32_t pr_id, const char *merger,
                   int squash, const char *commit_msg,
                   char *out_sha, size_t out_sha_sz);

#endif /* FORGE_COLLAB_H */
