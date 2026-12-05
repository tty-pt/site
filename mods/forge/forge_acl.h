#ifndef FORGE_ACL_H
#define FORGE_ACL_H

/*
 * mods/forge/forge_acl.h — Repository metadata, strict Git path/SSH command
 * validation, and fail-closed ACL enforcement for tty.pt self-hosted Git.
 */

#include <stddef.h>
#include <stdint.h>

#define FORGE_MAX_ORG     64
#define FORGE_MAX_REPO    128
#define FORGE_MAX_USER    32
#define FORGE_MAX_SUBPATH 256
#define FORGE_MAX_LIST    512

typedef enum {
	FORGE_ACL_OK        =  0,
	FORGE_ACL_NOT_FOUND = -1,
	FORGE_ACL_UNAUTH    = -2, /* anonymous denied -> HTTP 401 */
	FORGE_ACL_FORBIDDEN = -3, /* authenticated user lacks permission -> HTTP 403 */
} forge_acl_rc_t;

typedef struct {
	char    org[FORGE_MAX_ORG];
	char    name[FORGE_MAX_REPO];
	char    owner[FORGE_MAX_USER];
	char    software_id[FORGE_MAX_REPO];
	char    default_branch[64];
	char    mirror_url[256];
	char    collaborators[FORGE_MAX_LIST]; /* CSV usernames with push access */
	char    readers[FORGE_MAX_LIST];       /* CSV usernames with private read access */
	uint8_t is_private;
	uint8_t allow_forks;
} forge_repo_meta_t;

/* Identifier check: [a-zA-Z0-9._-], no leading '.' or '-', no "..", max 127. */
int forge_valid_ident(const char *s);

/* Parse Smart HTTP URI "/git/<org>/<repo>.git/<subpath>" and optional query string.
 * Sets *out_need_write = 1 for git-receive-pack (either POST or info/refs?service=...).
 * Returns 0 on valid Smart HTTP request, -1 otherwise. */
int forge_parse_git_http_path(const char *uri, const char *query,
                              char *out_org, size_t org_sz,
                              char *out_repo, size_t repo_sz,
                              char *out_subpath, size_t subpath_sz,
                              int *out_need_write);

/* Parse SSH_ORIGINAL_COMMAND: strictly "git-upload-pack '<org>/<repo>.git'"
 * or "git-receive-pack '<org>/<repo>.git'" (optional leading '/').
 * Rejects any shell metacharacters, traversal, or extra arguments.
 * Returns 0 on valid command, -1 otherwise. */
int forge_parse_ssh_command(const char *cmd,
                            char *out_service, size_t service_sz,
                            char *out_org, size_t org_sz,
                            char *out_repo, size_t repo_sz,
                            int *out_need_write);

/* Read <git_root>/<org>/<repo>.git/ttypt-meta into *out (and stat dir mode).
 * Returns 0 if the bare repo exists, -1 if missing or invalid path. */
int forge_repo_read_meta(const char *git_root, const char *org, const char *repo,
                         forge_repo_meta_t *out);

/* Fail-closed ACL check for read or write access to <git_root>/<org>/<repo>.git. */
forge_acl_rc_t forge_repo_check_access(const char *git_root,
                                       const char *org, const char *repo,
                                       const char *username, int need_write,
                                       forge_repo_meta_t *out_meta);

#endif /* FORGE_ACL_H */
