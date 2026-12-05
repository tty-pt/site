#define _POSIX_C_SOURCE 200809L

#include "../../mods/forge/forge_acl.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void
write_text(const char *path, const char *content)
{
	FILE *fp = fopen(path, "w");
	assert(fp != NULL);
	fputs(content, fp);
	fclose(fp);
}

int
main(void)
{
	/* 1. Smart HTTP path parsing */
	char org[64], repo[128], sub[256], svc[32];
	int need_write = -1;

	assert(forge_parse_git_http_path("/git/tty-pt/libstele.git/info/refs",
	                                 "service=git-upload-pack",
	                                 org, sizeof(org), repo, sizeof(repo),
	                                 sub, sizeof(sub), &need_write) == 0);
	assert(strcmp(org, "tty-pt") == 0);
	assert(strcmp(repo, "libstele") == 0);
	assert(strcmp(sub, "info/refs") == 0);
	assert(need_write == 0);

	assert(forge_parse_git_http_path("/git/tty-pt/libstele.git/info/refs",
	                                 "service=git-receive-pack",
	                                 org, sizeof(org), repo, sizeof(repo),
	                                 sub, sizeof(sub), &need_write) == 0);
	assert(need_write == 1);

	assert(forge_parse_git_http_path("/git/tty-pt/libstele.git/git-receive-pack", "",
	                                 org, sizeof(org), repo, sizeof(repo),
	                                 sub, sizeof(sub), &need_write) == 0);
	assert(need_write == 1);

	/* Reject traversal, missing .git, non-git subpaths */
	assert(forge_parse_git_http_path("/git/../etc/passwd.git/info/refs", "",
	                                 org, sizeof(org), repo, sizeof(repo),
	                                 sub, sizeof(sub), &need_write) != 0);
	assert(forge_parse_git_http_path("/git/tty-pt/libstele/info/refs", "",
	                                 org, sizeof(org), repo, sizeof(repo),
	                                 sub, sizeof(sub), &need_write) != 0);
	assert(forge_parse_git_http_path("/git/tty-pt/libstele.git/ttypt-meta", "",
	                                 org, sizeof(org), repo, sizeof(repo),
	                                 sub, sizeof(sub), &need_write) != 0);
	assert(forge_parse_git_http_path("/git/tty-pt/libstele.git/objects/../config", "",
	                                 org, sizeof(org), repo, sizeof(repo),
	                                 sub, sizeof(sub), &need_write) != 0);

	/* 2. SSH_ORIGINAL_COMMAND parsing & injection rejection */
	assert(forge_parse_ssh_command("git-upload-pack 'tty-pt/libstele.git'",
	                               svc, sizeof(svc), org, sizeof(org),
	                               repo, sizeof(repo), &need_write) == 0);
	assert(strcmp(svc, "git-upload-pack") == 0);
	assert(strcmp(org, "tty-pt") == 0);
	assert(strcmp(repo, "libstele") == 0);
	assert(need_write == 0);

	assert(forge_parse_ssh_command("git-receive-pack '/git/tty-pt/site.git'",
	                               svc, sizeof(svc), org, sizeof(org),
	                               repo, sizeof(repo), &need_write) == 0);
	assert(strcmp(svc, "git-receive-pack") == 0);
	assert(strcmp(org, "tty-pt") == 0);
	assert(strcmp(repo, "site") == 0);
	assert(need_write == 1);

	/* Injection & unknown command rejections */
	assert(forge_parse_ssh_command("git-upload-pack 'tty-pt/a.git'; id",
	                               svc, sizeof(svc), org, sizeof(org),
	                               repo, sizeof(repo), &need_write) != 0);
	assert(forge_parse_ssh_command("git-upload-pack 'tty-pt/a.git' --extra",
	                               svc, sizeof(svc), org, sizeof(org),
	                               repo, sizeof(repo), &need_write) != 0);
	assert(forge_parse_ssh_command("git-upload-pack '../etc/passwd'",
	                               svc, sizeof(svc), org, sizeof(org),
	                               repo, sizeof(repo), &need_write) != 0);
	assert(forge_parse_ssh_command("/bin/sh -c id",
	                               svc, sizeof(svc), org, sizeof(org),
	                               repo, sizeof(repo), &need_write) != 0);

	/* 3. Fail-closed ACL enforcement on public, private, and 0700 repos */
	char tmpl[] = "/tmp/test_forge_acl_XXXXXX";
	char *root = mkdtemp(tmpl);
	assert(root != NULL);

	char d[512];
	snprintf(d, sizeof(d), "%s/tty-pt", root);
	assert(mkdir(d, 0755) == 0);

	/* Public repo */
	snprintf(d, sizeof(d), "%s/tty-pt/pub.git", root);
	assert(mkdir(d, 0755) == 0);
	snprintf(d, sizeof(d), "%s/tty-pt/pub.git/ttypt-meta", root);
	write_text(d, "owner=quirinpa\nprivate=0\ncollaborators=alice\n");

	assert(forge_repo_check_access(root, "tty-pt", "pub", NULL, 0, NULL) == FORGE_ACL_OK);
	assert(forge_repo_check_access(root, "tty-pt", "pub", NULL, 1, NULL) == FORGE_ACL_UNAUTH);
	assert(forge_repo_check_access(root, "tty-pt", "pub", "bob", 1, NULL) == FORGE_ACL_FORBIDDEN);
	assert(forge_repo_check_access(root, "tty-pt", "pub", "alice", 1, NULL) == FORGE_ACL_OK);
	assert(forge_repo_check_access(root, "tty-pt", "pub", "quirinpa", 1, NULL) == FORGE_ACL_OK);

	/* Private repo (via private=1) */
	snprintf(d, sizeof(d), "%s/tty-pt/priv.git", root);
	assert(mkdir(d, 0700) == 0);
	snprintf(d, sizeof(d), "%s/tty-pt/priv.git/ttypt-meta", root);
	write_text(d, "owner=quirinpa\nprivate=1\nreaders=bob\ncollaborators=alice\n");

	assert(forge_repo_check_access(root, "tty-pt", "priv", NULL, 0, NULL) == FORGE_ACL_UNAUTH);
	assert(forge_repo_check_access(root, "tty-pt", "priv", "eve", 0, NULL) == FORGE_ACL_FORBIDDEN);
	assert(forge_repo_check_access(root, "tty-pt", "priv", "bob", 0, NULL) == FORGE_ACL_OK);
	assert(forge_repo_check_access(root, "tty-pt", "priv", "bob", 1, NULL) == FORGE_ACL_FORBIDDEN);
	assert(forge_repo_check_access(root, "tty-pt", "priv", "alice", 1, NULL) == FORGE_ACL_OK);

	/* 0700 repo WITHOUT ttypt-meta must still fail closed as private */
	snprintf(d, sizeof(d), "%s/tty-pt/secret_nometa.git", root);
	assert(mkdir(d, 0700) == 0);
	assert(forge_repo_check_access(root, "tty-pt", "secret_nometa", NULL, 0, NULL) == FORGE_ACL_UNAUTH);
	assert(forge_repo_check_access(root, "tty-pt", "secret_nometa", "quirinpa", 0, NULL) == FORGE_ACL_FORBIDDEN);

	/* Missing repo -> NOT_FOUND */
	assert(forge_repo_check_access(root, "tty-pt", "nope", "quirinpa", 0, NULL) == FORGE_ACL_NOT_FOUND);

	char cmd[512];
	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", root);
	(void)system(cmd);

	printf("test_forge_acl: ALL PASSED\n");
	return 0;
}
