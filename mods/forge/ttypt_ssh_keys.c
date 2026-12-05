#define _POSIX_C_SOURCE 200809L

/*
 * ttypt-ssh-keys — OpenBSD/Linux sshd AuthorizedKeysCommand helper.
 *
 * Usage (sshd_config):
 *   Match User git
 *       AuthorizedKeysCommand /usr/local/libexec/ttypt-ssh-keys %u %t %k
 *       AuthorizedKeysCommandUser _git
 *
 * Looks up (key_type, pubkey_b64) in TTYPT_AUTH_DIR (default /var/www/var/auth)
 * and emits a locked-down authorized_keys line forcing ttypt-git-shell <user>.
 */

#include "../auth/auth_cred.h"

#include <stdio.h>
#include <stdlib.h>

int
main(int argc, char **argv)
{
	if (argc < 4)
		return 1;

	const char *key_type = argv[2];
	const char *pubkey_b64 = argv[3];

	const char *auth_dir = getenv("TTYPT_AUTH_DIR");
	if (!auth_dir || !auth_dir[0])
		auth_dir = "/var/www/var/auth";

	const char *git_shell = getenv("TTYPT_GIT_SHELL");
	if (!git_shell || !git_shell[0])
		git_shell = "/usr/local/libexec/ttypt-git-shell";

	char user[AUTH_CRED_MAX_USER] = { 0 };
	if (auth_ssh_key_lookup_by_blob(auth_dir, key_type, pubkey_b64,
	                                user, sizeof(user)) != 0)
		return 0; /* No match: empty output per sshd AuthorizedKeysCommand */

	printf("command=\"%s %s\",no-port-forwarding,no-X11-forwarding,"
	       "no-agent-forwarding,no-pty %s %s\n",
	       git_shell, user, key_type, pubkey_b64);
	return 0;
}
