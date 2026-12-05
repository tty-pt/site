#ifndef AUTH_CRED_H
#define AUTH_CRED_H

/*
 * mods/auth/auth_cred.h — SSH public keys & scoped Personal Access Tokens (PATs).
 *
 * Self-contained POSIX C99 credential store used both by mods/auth (web UI)
 * and by standalone privsep forge helpers (forge-git-worker, ttypt-ssh-keys,
 * ttypt-git-shell). Stores only SHA-256 hashes of PATs (never plaintext) with
 * mode 0700 directories and mode 0600 files.
 */

#include <stddef.h>
#include <stdint.h>

#define AUTH_CRED_MAX_USER        32
#define AUTH_CRED_MAX_ID          32
#define AUTH_CRED_MAX_LABEL       64
#define AUTH_CRED_MAX_KEY_TYPE    40
#define AUTH_CRED_MAX_KEY_BLOB   768
#define AUTH_CRED_MAX_FPR         64
#define AUTH_CRED_PAT_PREFIX     "tty_pat_"
#define AUTH_CRED_PAT_RAW_MAX     96

/* Bitmask scopes for Personal Access Tokens */
#define AUTH_SCOPE_GIT_READ    (1u << 0)
#define AUTH_SCOPE_GIT_WRITE   (1u << 1)
#define AUTH_SCOPE_ADMIN       (1u << 2)
#define AUTH_SCOPE_ALL         (AUTH_SCOPE_GIT_READ | AUTH_SCOPE_GIT_WRITE | AUTH_SCOPE_ADMIN)

typedef struct {
	char    id[AUTH_CRED_MAX_ID];
	char    username[AUTH_CRED_MAX_USER];
	char    label[AUTH_CRED_MAX_LABEL];
	char    key_type[AUTH_CRED_MAX_KEY_TYPE];
	char    pubkey_b64[AUTH_CRED_MAX_KEY_BLOB];
	char    fingerprint[AUTH_CRED_MAX_FPR]; /* "SHA256:<unpadded-b64>" */
	int64_t created_at;
} auth_ssh_key_t;

typedef struct {
	char     id[AUTH_CRED_MAX_ID];
	char     username[AUTH_CRED_MAX_USER];
	char     label[AUTH_CRED_MAX_LABEL];
	uint8_t  token_sha256[32];
	uint32_t scopes;
	int64_t  created_at;
	int64_t  expires_at; /* 0 = non-expiring */
	uint8_t  revoked;
} auth_pat_t;

/* Validation & crypto helpers */
int  auth_cred_valid_user(const char *user);
int  auth_cred_valid_id(const char *id);
void auth_cred_wipe(void *ptr, size_t len);
void auth_cred_sha256(const uint8_t *data, size_t len, uint8_t out[32]);
int  auth_cred_ct_eq(const void *a, const void *b, size_t len);

/* Base64 decode (RFC 4648 standard alphabet, handles optional '=' padding).
 * Returns decoded byte count on success, or -1 on malformed input / overflow. */
int  auth_cred_b64_decode(const char *in, uint8_t *out, size_t out_cap);

/* Format a scope bitmask into human-readable CSV (e.g. "git:read,git:write"). */
void auth_cred_format_scopes(uint32_t scopes, char *out, size_t out_sz);

/* SSH public keys (stored under <auth_root>/keys/<user>/<id>.key) */
int auth_ssh_key_add(const char *auth_root, const char *user,
                     const char *label, const char *raw_key_line,
                     auth_ssh_key_t *out_key);
int auth_ssh_key_list(const char *auth_root, const char *user,
                      auth_ssh_key_t *out, size_t max_out);
int auth_ssh_key_del(const char *auth_root, const char *user, const char *id);

/* Lookup key owner by exact (key_type, pubkey_b64) pair for sshd AuthorizedKeysCommand.
 * Returns 0 on match (populating out_user), -1 if not found or invalid. */
int auth_ssh_key_lookup_by_blob(const char *auth_root, const char *key_type,
                                const char *pubkey_b64,
                                char *out_user, size_t out_user_sz);

/* Personal Access Tokens (stored under <auth_root>/tokens/<user>/<id>.pat) */
int auth_pat_create(const char *auth_root, const char *user,
                    const char *label, uint32_t scopes, int64_t ttl_sec,
                    char *out_plaintext, size_t out_plaintext_sz,
                    auth_pat_t *out_meta);
int auth_pat_list(const char *auth_root, const char *user,
                  auth_pat_t *out, size_t max_out);
int auth_pat_revoke(const char *auth_root, const char *user, const char *id);

/* Verify raw PAT against all users (or specific user if expected_user != NULL).
 * Checks constant-time SHA-256 match, !revoked, expiry against now_sec (if 0,
 * uses time(NULL)), and (pat.scopes & required_scopes) == required_scopes.
 * Returns 0 on valid authorized match, -1 otherwise. */
int auth_pat_verify(const char *auth_root, const char *raw_token,
                    const char *expected_user, uint32_t required_scopes,
                    int64_t now_sec, char *out_user, size_t out_user_sz);

#endif /* AUTH_CRED_H */
