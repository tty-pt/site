#ifndef FORGE_VIEWS_H
#define FORGE_VIEWS_H

#include "bud/bud.h"
#include "../forge_acl.h"
#include "../forge_git.h"
#include "../forge_collab.h"
#include <stddef.h>

typedef struct {
	char tag[FORGE_MAX_REF];
	char sha_short[12];
	char date[32];
	char message[256];
	char sha256sums[2048];
	char pkg_url[256];
	char bark_url[256];
	char npm_url[256];
} forge_release_t;

bud_node *forge_repo_header(
        const forge_repo_meta_t *meta, const char *active_tab,
        const char *cur_ref, const char *user, const char *csrf);

bud_node *forge_render_index(
        const char *org_filter,
        const forge_repo_summary_t *repos, size_t repo_count);

bud_node *forge_render_tree(
        const forge_repo_meta_t *meta, const char *ref, const char *subpath,
        const char *user, const char *csrf,
        const forge_ref_t *refs, size_t ref_count,
        const forge_commit_t *latest_commit,
        const forge_tree_entry_t *entries, size_t entry_count,
        const char *readme_html);

bud_node *forge_render_blob(
        const forge_repo_meta_t *meta, const char *ref, const char *filepath,
        const char *lang_name, size_t byte_size, size_t line_count,
        int is_binary, int is_markdown, int show_source, int truncated,
        const char *content_html);

bud_node *forge_render_commits(
        const forge_repo_meta_t *meta, const char *ref,
        const forge_commit_t *commits, size_t commit_count,
        size_t page, int has_more);

bud_node *forge_render_commit(
        const forge_repo_meta_t *meta, const forge_commit_t *commit,
        const char *diff_html);

bud_node *forge_render_compare(
        const forge_repo_meta_t *meta, const char *base, const char *head,
        int three_dot, const forge_commit_t *commits, size_t commit_count,
        const char *diff_html);

bud_node *forge_render_refs(
        const forge_repo_meta_t *meta, const forge_ref_t *refs, size_t ref_count);

bud_node *forge_render_releases(
        const forge_repo_meta_t *meta, const forge_release_t *releases,
        size_t release_count);

/* Phase 3: Issues & Pull Requests */
bud_node *forge_render_issues_list(
        const forge_repo_meta_t *meta, const char *user,
        int state_filter, const char *query, const char *label_filter,
        const forge_issue_t *issues, size_t issue_count);

bud_node *forge_render_issue_new(
        const forge_repo_meta_t *meta, const char *csrf, const char *error);

bud_node *forge_render_issue_detail(
        const forge_repo_meta_t *meta, const char *user, const char *csrf,
        int can_toggle_state,
        const forge_issue_t *issue, const char *body_html,
        const forge_comment_t *comments, const char *const *comment_htmls,
        size_t comment_count);

bud_node *forge_render_pulls_list(
        const forge_repo_meta_t *meta, const char *user,
        int state_filter, const forge_pr_t *prs, size_t pr_count);

bud_node *forge_render_pull_new(
        const forge_repo_meta_t *meta, const char *user, const char *csrf,
        const char *default_base, const char *error);

bud_node *forge_render_pull_detail(
        const forge_repo_meta_t *meta, const char *user, const char *csrf,
        int can_write, int can_toggle_state,
        const forge_pr_t *pr, const char *body_html,
        int mergeable, const char *conflicts,
        const forge_commit_t *commits, size_t commit_count,
        const char *diff_html,
        const forge_comment_t *comments, const char *const *comment_htmls,
        size_t comment_count);

#endif /* FORGE_VIEWS_H */
