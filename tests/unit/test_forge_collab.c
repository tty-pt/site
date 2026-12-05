#define _POSIX_C_SOURCE 200809L

#include "forge_collab.h"
#include "forge_git.h"
#include "forge_acl.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void
run_sh(const char *cmd)
{
	int rc = system(cmd);
	assert(rc == 0);
}

int
main(void)
{
	char tmpl[] = "/tmp/test_forge_collab_XXXXXX";
	char *root = mkdtemp(tmpl);
	assert(root != NULL);

	char git_root[512], state_root[512], rdir[512], cmd[2048];
	snprintf(git_root, sizeof(git_root), "%s/git", root);
	snprintf(state_root, sizeof(state_root), "%s/state", root);
	snprintf(rdir, sizeof(rdir), "%s/tty-pt/demo.git", git_root);

	/* Bootstrap bare repo with main branch */
	snprintf(cmd, sizeof(cmd),
	         "mkdir -p '%s/tty-pt' '%s/work' && "
	         "git init --bare '%s' >/dev/null 2>&1 && "
	         "git --git-dir='%s' symbolic-ref HEAD refs/heads/main && "
	         "printf 'owner=alice\\nprivate=0\\ndefault_branch=main\\n' > '%s/ttypt-meta' && "
	         "git -C '%s/work' init >/dev/null 2>&1 && "
	         "git -C '%s/work' checkout -b main >/dev/null 2>&1 && "
	         "git -C '%s/work' config user.name Alice && "
	         "git -C '%s/work' config user.email alice@tty.pt && "
	         "printf 'line1\\nline2\\n' > '%s/work/app.c' && "
	         "git -C '%s/work' add app.c && "
	         "git -C '%s/work' commit -m 'init' >/dev/null && "
	         "git -C '%s/work' remote add origin '%s' && "
	         "git -C '%s/work' push -q origin main",
	         git_root, root, rdir, rdir, rdir,
	         root, root, root, root, root, root, root, root, rdir, root);
	run_sh(cmd);

	/* ── 1. Issues CRUD + search + comments + close/reopen ───────── */
	uint32_t id1 = 0, id2 = 0, cid = 0;
	assert(forge_issue_create(state_root, "tty-pt", "demo", "bob",
	                          "Memory leak in parser", "Details about leak in lexer.",
	                          "bug,high", "alice", &id1) == 0);
	assert(id1 == 1);
	assert(forge_issue_create(state_root, "tty-pt", "demo", "alice",
	                          "Add dark mode", "CSS theme polish.",
	                          "enhancement", "", &id2) == 0);
	assert(id2 == 2);

	assert(forge_issue_comment_add(state_root, "tty-pt", "demo", id1,
	                               "alice", "Reproduced on OpenBSD.", &cid) == 0);
	assert(cid == 1);

	forge_issue_t got;
	assert(forge_issue_get(state_root, "tty-pt", "demo", id1, &got) == 0);
	assert(strcmp(got.title, "Memory leak in parser") == 0);
	assert(strcmp(got.assignee, "alice") == 0);
	assert(got.body && strstr(got.body, "lexer") != NULL);
	free(got.body);

	forge_comment_t cmts[8];
	int nc = forge_issue_comments_list(state_root, "tty-pt", "demo", id1, cmts, 8);
	assert(nc == 1 && strcmp(cmts[0].author, "alice") == 0);
	forge_comments_free(cmts, (size_t)nc);

	/* Search by label and body text */
	forge_issue_t list[8];
	assert(forge_issue_list(state_root, "tty-pt", "demo", FORGE_STATE_OPEN, "bug", NULL, list, 8) == 1);
	assert(list[0].id == id1);
	assert(forge_issue_list(state_root, "tty-pt", "demo", -1, NULL, "polish", list, 8) == 1);
	assert(list[0].id == id2);

	/* Close issue #1 and verify state filter */
	assert(forge_issue_set_state(state_root, "tty-pt", "demo", id1, FORGE_STATE_CLOSED) == 0);
	assert(forge_issue_list(state_root, "tty-pt", "demo", FORGE_STATE_OPEN, NULL, NULL, list, 8) == 1);
	assert(forge_issue_list(state_root, "tty-pt", "demo", FORGE_STATE_CLOSED, NULL, NULL, list, 8) == 1);

	/* ── 2. Bounded --shared fork + quota check ──────────────────── */
	assert(forge_repo_fork(git_root, "tty-pt", "demo", "bob", 1, NULL) == 0);
	assert(forge_repo_fork(git_root, "tty-pt", "demo", "bob", 1, NULL) == -2); /* duplicate */
	/* Verify alternates file exists (zero-bloat shared objects) */
	char alt_path[512];
	snprintf(alt_path, sizeof(alt_path), "%s/bob/demo.git/objects/info/alternates", git_root);
	struct stat st;
	assert(stat(alt_path, &st) == 0);

	/* Push a clean feature branch and a conflicting branch to bob's fork */
	snprintf(cmd, sizeof(cmd),
	         "git clone -q '%s/bob/demo.git' '%s/bobwork' && "
	         "git -C '%s/bobwork' config user.name Bob && "
	         "git -C '%s/bobwork' config user.email bob@tty.pt && "
	         "git -C '%s/bobwork' checkout -qb feat-clean && "
	         "printf 'int ok = 1;\\n' > '%s/bobwork/extra.c' && "
	         "git -C '%s/bobwork' add extra.c && "
	         "git -C '%s/bobwork' commit -m 'add extra.c' >/dev/null && "
	         "git -C '%s/bobwork' push -q origin feat-clean && "
	         "git -C '%s/bobwork' checkout -qb feat-conflict main && "
	         "printf 'bob-change\\nline2\\n' > '%s/bobwork/app.c' && "
	         "git -C '%s/bobwork' commit -am 'bob edit app.c' >/dev/null && "
	         "git -C '%s/bobwork' push -q origin feat-conflict",
	         git_root, root, root, root, root, root, root, root,
	         root, root, root, root, root);
	run_sh(cmd);

	/* ── 3. Cross-fork PR + review comments + bare-repo Merge ────── */
	uint32_t pr_clean = 0;
	assert(forge_pr_create_ref(state_root, git_root, "tty-pt", "demo",
	                           "bob", "Add extra.c helper", "Clean addition.",
	                           "main", "bob", "demo", "feat-clean", &pr_clean) == 0);
	assert(pr_clean == 3); /* shared sequence with issues #1, #2 */

	int mergeable = 0;
	char conf[256];
	assert(forge_pr_check_mergeable(rdir, "main", pr_clean, &mergeable, conf, sizeof(conf)) == 0);
	assert(mergeable == 1);

	assert(forge_pr_comment_add(state_root, "tty-pt", "demo", pr_clean,
	                            "alice", "extra.c", 1, FORGE_VERDICT_APPROVE,
	                            "LGTM!", &cid) == 0);
	nc = forge_pr_comments_list(state_root, "tty-pt", "demo", pr_clean, cmts, 8);
	assert(nc == 1 && cmts[0].verdict == FORGE_VERDICT_APPROVE && cmts[0].line_num == 1);
	forge_comments_free(cmts, (size_t)nc);

	forge_pr_t pr_got;
	assert(forge_pr_get(state_root, "tty-pt", "demo", pr_clean, &pr_got) == 0);
	forge_commit_t pcommits[8];
	size_t pnc = 0;
	char *pdiff = NULL;
	size_t pdlen = 0;
	assert(forge_pr_diff_and_commits(state_root, rdir, "tty-pt", "demo", &pr_got,
	                                 pcommits, 8, &pnc, &pdiff, &pdlen) == 0);
	assert(pnc == 1 && pdiff && strstr(pdiff, "+int ok = 1;") != NULL);
	free(pr_got.body);
	free(pdiff);

	/* Merge in-memory on bare repo (squash=0) */
	char msha[FORGE_MAX_SHA] = { 0 };
	assert(forge_pr_merge(state_root, rdir, "tty-pt", "demo", pr_clean,
	                      "alice", 0, NULL, msha, sizeof(msha)) == 0);
	assert(forge_valid_sha(msha) == 1);
	/* Verify extra.c is now on main in bare repo! */
	uint8_t *blob = NULL;
	size_t blen = 0;
	assert(forge_git_blob(rdir, "main", "extra.c", &blob, &blen, 4096, NULL) == 0);
	assert(strstr((const char *)blob, "int ok = 1;") != NULL);
	free(blob);

	/* ── 4. Conflicting PR detected cleanly & merge refused (-2) ─── */
	snprintf(cmd, sizeof(cmd),
	         "git -C '%s/work' pull -q origin main && "
	         "printf 'alice-conflict\\nline2\\n' > '%s/work/app.c' && "
	         "git -C '%s/work' commit -am 'alice edit app.c' >/dev/null && "
	         "git -C '%s/work' push -q origin main",
	         root, root, root, root);
	run_sh(cmd);

	uint32_t pr_conf = 0;
	assert(forge_pr_create_ref(state_root, git_root, "tty-pt", "demo",
	                           "bob", "Conflicting edit", "",
	                           "main", "bob", "demo", "feat-conflict", &pr_conf) == 0);
	assert(forge_pr_check_mergeable(rdir, "main", pr_conf, &mergeable, conf, sizeof(conf)) == 0);
	assert(mergeable == 0);
	assert(strstr(conf, "app.c") != NULL);
	assert(forge_pr_merge(state_root, rdir, "tty-pt", "demo", pr_conf,
	                      "alice", 1, NULL, msha, sizeof(msha)) == -2);

	/* ── 5. Direct git format-patch PR (no fork required) ────────── */
	const char *patch =
	        "From 1111111111111111111111111111111111111111 Mon Sep 17 00:00:00 2001\n"
	        "Subject: [PATCH] typo fix\n\n"
	        "diff --git a/README.md b/README.md\n"
	        "--- a/README.md\n"
	        "+++ b/README.md\n"
	        "@@ -1 +1 @@\n"
	        "-old\n"
	        "+new\n";
	uint32_t pr_patch = 0;
	assert(forge_pr_create_patch(state_root, "tty-pt", "demo", "charlie",
	                             "Drive-by patch", "No fork needed.",
	                             "main", patch, strlen(patch), &pr_patch) == 0);
	assert(forge_pr_get(state_root, "tty-pt", "demo", pr_patch, &pr_got) == 0);
	assert(pr_got.is_patch == 1);
	assert(forge_pr_diff_and_commits(state_root, rdir, "tty-pt", "demo", &pr_got,
	                                 pcommits, 8, &pnc, &pdiff, &pdlen) == 0);
	assert(pdiff && strstr(pdiff, "+new") != NULL);
	free(pr_got.body);
	free(pdiff);

	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", root);
	run_sh(cmd);

	printf("test_forge_collab: ALL PASSED\n");
	return 0;
}
