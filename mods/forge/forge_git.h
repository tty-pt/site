#ifndef FORGE_GIT_H
#define FORGE_GIT_H

/*
 * mods/forge/forge_git.h — Bounded, read-only bare-repository inspection engine.
 *
 * Uses direct fork/execvp of git plumbing (zero shell invocation, zero working
 * trees, zero libgit2 dependency) with strict ref/path/SHA validation and
 * hard memory caps. Portable across Linux and OpenBSD.
 */

#include "forge_acl.h"
#include <stddef.h>
#include <stdint.h>

#define FORGE_MAX_REF      128
#define FORGE_MAX_PATH     512
#define FORGE_MAX_SHA      41
#define FORGE_MAX_TREE     512
#define FORGE_MAX_COMMITS  100
#define FORGE_MAX_REFS     256
#define FORGE_MAX_REPOS    256

#define FORGE_BLOB_MAX_BYTES    (4u * 1024u * 1024u)   /* 4 MiB raw/blob cap */
#define FORGE_DIFF_MAX_BYTES    (2u * 1024u * 1024u)   /* 2 MiB diff cap */
#define FORGE_ARCHIVE_MAX_BYTES (32u * 1024u * 1024u)  /* 32 MiB tar.gz cap */

typedef struct {
	char    org[FORGE_MAX_ORG];
	char    repo[FORGE_MAX_REPO];
	char    owner[FORGE_MAX_USER];
	char    software_id[FORGE_MAX_REPO];
	char    default_branch[64];
	char    head_sha_short[12];
	char    head_date[32];
	char    head_subject[160];
	uint8_t is_private;
} forge_repo_summary_t;

typedef struct {
	char    mode[8];
	char    type[8];    /* "tree", "blob", "commit" */
	char    sha[FORGE_MAX_SHA];
	int64_t size;       /* -1 for trees */
	char    name[256];
	char    path[FORGE_MAX_PATH];
} forge_tree_entry_t;

typedef struct {
	char sha[FORGE_MAX_SHA];
	char short_sha[12];
	char parent[FORGE_MAX_SHA];
	char author[128];
	char email[128];
	char date[32];
	char subject[256];
	char *body;         /* heap-allocated full commit body (optional, caller frees) */
} forge_commit_t;

typedef struct {
	char    name[FORGE_MAX_REF];
	char    sha[FORGE_MAX_SHA];
	char    short_sha[12];
	char    date[32];
	char    subject[256];
	uint8_t is_tag;
} forge_ref_t;

/* Strict validators (return 1 if safe, 0 otherwise). */
int forge_valid_ref(const char *ref);
int forge_valid_rel_path(const char *path);
int forge_valid_sha(const char *sha);

/* Parse "<base>..<head>" or "<base>...<head>" compare spec.
 * Returns 0 on success, -1 on invalid spec. */
int forge_parse_compare_spec(const char *spec,
                             char *out_base, size_t base_sz,
                             char *out_head, size_t head_sz,
                             int *out_three_dot);

/* Build validated bare repo directory path "<git_root>/<org>/<repo>.git".
 * Returns 0 on success, -1 on invalid inputs or overflow. */
int forge_repo_dir_path(const char *git_root, const char *org, const char *repo,
                        char *out, size_t out_sz);

/* List repos accessible to `username` (NULL = anonymous).
 * If `org_filter` is non-NULL and non-empty, only lists that org.
 * Returns count >= 0. */
int forge_git_list_repos(const char *git_root, const char *username,
                         const char *org_filter,
                         forge_repo_summary_t *out, size_t max_out);

/* Resolve default branch / ref for a bare repo (checks meta->default_branch,
 * then HEAD symbolic-ref, then first branch in refs/heads).
 * Returns 0 on success (empty repo still sets "main"), -1 on error. */
int forge_git_default_ref(const char *repo_dir, const forge_repo_meta_t *meta,
                          char *out_ref, size_t out_sz);

/* Verify a ref or commit exists in repo_dir. Returns 1 if resolvable, 0 otherwise. */
int forge_git_ref_exists(const char *repo_dir, const char *ref);

/* List directory entries at `ref` and optional `subpath` (NULL or "" for root).
 * Sorted directories-first, then lexicographically by name.
 * Returns entry count >= 0, or -1 on error (invalid ref/path or git failure). */
int forge_git_tree(const char *repo_dir, const char *ref, const char *subpath,
                   forge_tree_entry_t *out, size_t max_out);

/* Read blob bytes at `ref:path` (verifies object type is "blob").
 * Allocates NUL-terminated buffer into *out_data (length *out_len).
 * Sets *out_truncated = 1 if blob exceeded max_bytes.
 * Returns 0 on success, -1 on not-found / not-a-blob / error. */
int forge_git_blob(const char *repo_dir, const char *ref, const char *path,
                   uint8_t **out_data, size_t *out_len,
                   size_t max_bytes, int *out_truncated);

/* Fetch commit log starting at `ref`, optionally filtered by `subpath`.
 * Returns commit count >= 0, or -1 on error. */
int forge_git_log(const char *repo_dir, const char *ref, const char *subpath,
                  size_t limit, size_t skip,
                  forge_commit_t *out, size_t max_out);

/* Fetch single commit metadata (including heap `out->body`) + unified diff.
 * Caller must free(out->body) and free(*out_diff).
 * Returns 0 on success, -1 on not found / error. */
int forge_git_commit_show(const char *repo_dir, const char *sha,
                          forge_commit_t *out_commit,
                          char **out_diff, size_t *out_diff_len,
                          size_t max_diff_bytes);

/* Compare `base` and `head` (`three_dot`: 0 for `..`, 1 for `...`).
 * Populates commits in `base..head` and unified diff.
 * Caller frees *out_diff. Returns 0 on success, -1 on error. */
int forge_git_compare(const char *repo_dir,
                      const char *base, const char *head, int three_dot,
                      forge_commit_t *out_commits, size_t max_commits,
                      size_t *out_commit_count,
                      char **out_diff, size_t *out_diff_len,
                      size_t max_diff_bytes);

/* List branches (is_tag=0) and tags (is_tag=1) sorted newest-first.
 * Returns count >= 0, or -1 on error. */
int forge_git_refs(const char *repo_dir, forge_ref_t *out, size_t max_out);

/* Fast zero-fork ref listing (name, sha, short_sha, is_tag) directly from
 * loose refs + packed-refs. Branches first, then tags. Returns count >= 0. */
int forge_git_refs_fast(const char *repo_dir, forge_ref_t *out, size_t max_out);

/* Stream deterministic .tar.gz archive for `ref` with prefix `<prefix>/`.
 * Uses `git archive --format=tar` piped through `gzip -n` so identical refs
 * always produce byte-for-byte identical tarballs (zero mtime variance).
 * Caller frees *out_data. Returns 0 on success, -1 on error / cap exceeded. */
int forge_git_archive_targz(const char *repo_dir, const char *ref,
                            const char *prefix,
                            uint8_t **out_data, size_t *out_len,
                            size_t max_bytes);

#endif /* FORGE_GIT_H */
