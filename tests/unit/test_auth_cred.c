#define _POSIX_C_SOURCE 200809L

#include "../../mods/auth/auth_cred.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Valid synthetic ssh-ed25519 public key (type="ssh-ed25519", 32-byte pubkey = 0x01..0x20) */
static const char *TEST_ED25519_BLOB =
	"AAAAC3NzaC1lZDI1NTE5AAAAIAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8g";

static const char *TEST_ED25519_LINE =
	"ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8g alice@laptop";

static void
check_file_mode_0600(const char *path)
{
	struct stat st;
	assert(stat(path, &st) == 0);
	assert((st.st_mode & 0777) == 0600);
}

int
main(void)
{
	char tmpl[] = "/tmp/test_auth_cred_XXXXXX";
	char *root = mkdtemp(tmpl);
	assert(root != NULL);

	/* 1. Validation checks */
	assert(auth_cred_valid_user("alice") == 1);
	assert(auth_cred_valid_user("quirinpa") == 1);
	assert(auth_cred_valid_user("bob-1.2_3") == 1);
	assert(auth_cred_valid_user("") == 0);
	assert(auth_cred_valid_user(".hidden") == 0);
	assert(auth_cred_valid_user("-dash") == 0);
	assert(auth_cred_valid_user("a..b") == 0);
	assert(auth_cred_valid_user("a/b") == 0);
	assert(auth_cred_valid_user("a b") == 0);

	/* 2. SSH key rejection of malformed / injection attempts */
	auth_ssh_key_t k;
	assert(auth_ssh_key_add(root, "alice", "bad1", "ssh-ed25519 NOT_VALID_BASE64!!!", &k) != 0);
	assert(auth_ssh_key_add(root, "alice", "bad2", "command=\"id\" ssh-ed25519 AAAA", &k) != 0);
	assert(auth_ssh_key_add(root, "alice", "bad3",
		"ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8g\nssh-ed25519 injected", &k) != 0);
	assert(auth_ssh_key_add(root, "../evil", "bad4", TEST_ED25519_LINE, &k) != 0);

	/* 3. Valid SSH key add + OpenSSH SHA256 fingerprint + 0600 permissions */
	assert(auth_ssh_key_add(root, "alice", "Workstation", TEST_ED25519_LINE, &k) == 0);
	assert(strcmp(k.username, "alice") == 0);
	assert(strcmp(k.label, "Workstation") == 0);
	assert(strcmp(k.key_type, "ssh-ed25519") == 0);
	assert(strcmp(k.pubkey_b64, TEST_ED25519_BLOB) == 0);
	assert(strncmp(k.fingerprint, "SHA256:", 7) == 0);
	assert(strlen(k.fingerprint) == 7 + 43);

	char kpath[512];
	snprintf(kpath, sizeof(kpath), "%s/keys/alice/%s.key", root, k.id);
	check_file_mode_0600(kpath);

	/* 4. Duplicate key rejected (same user or another user) */
	assert(auth_ssh_key_add(root, "bob", "stolen", TEST_ED25519_LINE, NULL) == -2);

	/* 5. List & blob lookup (sshd AuthorizedKeysCommand path) */
	auth_ssh_key_t klist[8];
	int nkeys = auth_ssh_key_list(root, "alice", klist, 8);
	assert(nkeys == 1);
	assert(strcmp(klist[0].id, k.id) == 0);

	char found_user[32] = { 0 };
	assert(auth_ssh_key_lookup_by_blob(root, "ssh-ed25519", TEST_ED25519_BLOB,
	                                   found_user, sizeof(found_user)) == 0);
	assert(strcmp(found_user, "alice") == 0);
	assert(auth_ssh_key_lookup_by_blob(root, "ssh-rsa", TEST_ED25519_BLOB,
	                                   found_user, sizeof(found_user)) != 0);

	/* 6. Delete key removes lookup match */
	assert(auth_ssh_key_del(root, "bob", k.id) != 0);
	assert(auth_ssh_key_del(root, "alice", k.id) == 0);
	assert(auth_ssh_key_list(root, "alice", klist, 8) == 0);
	assert(auth_ssh_key_lookup_by_blob(root, "ssh-ed25519", TEST_ED25519_BLOB,
	                                   found_user, sizeof(found_user)) != 0);

	/* 7. PAT creation, plaintext NOT stored on disk, scope & expiry checks */
	char tok_ro[AUTH_CRED_PAT_RAW_MAX] = { 0 };
	char tok_rw[AUTH_CRED_PAT_RAW_MAX] = { 0 };
	auth_pat_t pat_ro, pat_rw;

	assert(auth_pat_create(root, "alice", "CI reader", AUTH_SCOPE_GIT_READ, 3600,
	                       tok_ro, sizeof(tok_ro), &pat_ro) == 0);
	assert(strncmp(tok_ro, AUTH_CRED_PAT_PREFIX, strlen(AUTH_CRED_PAT_PREFIX)) == 0);
	assert(auth_pat_create(root, "alice", "Laptop RW",
	                       AUTH_SCOPE_GIT_READ | AUTH_SCOPE_GIT_WRITE, 0,
	                       tok_rw, sizeof(tok_rw), &pat_rw) == 0);

	char ppath[512];
	snprintf(ppath, sizeof(ppath), "%s/tokens/alice/%s.pat", root, pat_ro.id);
	check_file_mode_0600(ppath);

	/* Confirm plaintext token never appears in stored file */
	FILE *fp = fopen(ppath, "r");
	assert(fp != NULL);
	char fbuf[1024] = { 0 };
	size_t nr = fread(fbuf, 1, sizeof(fbuf) - 1, fp);
	fclose(fp);
	assert(nr > 0);
	assert(strstr(fbuf, tok_ro) == NULL);

	/* Verify read-only token */
	found_user[0] = '\0';
	assert(auth_pat_verify(root, tok_ro, NULL, AUTH_SCOPE_GIT_READ,
	                       pat_ro.created_at + 10, found_user, sizeof(found_user)) == 0);
	assert(strcmp(found_user, "alice") == 0);
	/* Reject insufficient scope (write) */
	assert(auth_pat_verify(root, tok_ro, NULL, AUTH_SCOPE_GIT_WRITE,
	                       pat_ro.created_at + 10, found_user, sizeof(found_user)) != 0);
	/* Reject wrong expected_user */
	assert(auth_pat_verify(root, tok_ro, "bob", AUTH_SCOPE_GIT_READ,
	                       pat_ro.created_at + 10, found_user, sizeof(found_user)) != 0);
	/* Reject expired token */
	assert(auth_pat_verify(root, tok_ro, "alice", AUTH_SCOPE_GIT_READ,
	                       pat_ro.expires_at, found_user, sizeof(found_user)) != 0);

	/* Verify RW token (non-expiring) */
	assert(auth_pat_verify(root, tok_rw, "alice",
	                       AUTH_SCOPE_GIT_READ | AUTH_SCOPE_GIT_WRITE,
	                       pat_rw.created_at + 99999999LL,
	                       found_user, sizeof(found_user)) == 0);
	assert(strcmp(found_user, "alice") == 0);

	/* List & revoke */
	auth_pat_t plist[8];
	assert(auth_pat_list(root, "alice", plist, 8) == 2);
	assert(auth_pat_revoke(root, "alice", pat_rw.id) == 0);
	assert(auth_pat_verify(root, tok_rw, NULL, AUTH_SCOPE_GIT_READ,
	                       pat_rw.created_at + 10, found_user, sizeof(found_user)) != 0);

	char scope_str[64];
	auth_cred_format_scopes(AUTH_SCOPE_GIT_READ | AUTH_SCOPE_GIT_WRITE,
	                        scope_str, sizeof(scope_str));
	assert(strcmp(scope_str, "git:read,git:write") == 0);

	/* Cleanup temp dir */
	char cmd[512];
	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", root);
	(void)system(cmd);

	printf("test_auth_cred: ALL PASSED\n");
	return 0;
}
