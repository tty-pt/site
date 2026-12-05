#define _POSIX_C_SOURCE 200809L

/*
 * ttypt-git-shell — Forced-command SSH Git gate for tty.pt.
 *
 * Invoked by sshd via AuthorizedKeysCommand:
 *   ttypt-git-shell <username>
 *
 * Validates SSH_ORIGINAL_COMMAND strictly against git-upload-pack /
 * git-receive-pack, enforces fail-closed repo ACLs via forge_acl, and execs
 * the git plumbing binary directly without ever invoking a shell.
 */

#include "../auth/auth_cred.h"
#include "forge_acl.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

int
main(int argc, char **argv)
{
	if (argc != 2 || !auth_cred_valid_user(argv[1])) {
		fprintf(stderr, "ttypt-git-shell: invalid user\n");
		return 1;
	}
	const char *user = argv[1];

	const char *orig_cmd = getenv("SSH_ORIGINAL_COMMAND");
	if (!orig_cmd || !orig_cmd[0]) {
		fprintf(stderr, "Hi %s! Interactive shell access is disabled on tty.pt.\n",
		        user);
		return 1;
	}

	const char *git_root = getenv("TTYPT_GIT_ROOT");
	if (!git_root || !git_root[0])
		git_root = (access("/var/www/var/git", F_OK) == 0)
		           ? "/var/www/var/git" : "/var/git";

	char service[32] = { 0 };
	char org[FORGE_MAX_ORG] = { 0 };
	char repo[FORGE_MAX_REPO] = { 0 };
	int need_write = 0;

	if (forge_parse_ssh_command(orig_cmd, service, sizeof(service),
	                            org, sizeof(org), repo, sizeof(repo),
	                            &need_write) != 0)
	{
		fprintf(stderr, "ttypt-git-shell: command not permitted\n");
		return 1;
	}

	forge_acl_rc_t rc = forge_repo_check_access(
	        git_root, org, repo, user, need_write, NULL);
	if (rc != FORGE_ACL_OK) {
		fprintf(stderr, "ttypt-git-shell: %s\n",
		        rc == FORGE_ACL_NOT_FOUND ? "repository not found"
		                                  : "permission denied");
		return 1;
	}

	char repo_path[PATH_MAX];
	int n = snprintf(repo_path, sizeof(repo_path), "%s/%s/%s.git",
	                 git_root, org, repo);
	if (n <= 0 || (size_t)n >= sizeof(repo_path)) {
		fprintf(stderr, "ttypt-git-shell: repository path too long\n");
		return 1;
	}

	setenv("TTYPT_GIT_USER", user, 1);
	unsetenv("SSH_ORIGINAL_COMMAND");

	char *exec_argv[3];
	exec_argv[0] = service;
	exec_argv[1] = repo_path;
	exec_argv[2] = NULL;

	execvp(service, exec_argv);
	perror("ttypt-git-shell: execvp");
	return 127;
}
