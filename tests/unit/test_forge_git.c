#define _POSIX_C_SOURCE 200809L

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
	/* 1. Strict ref/path/SHA/compare validators */
	assert(forge_valid_ref("main") == 1);
	assert(forge_valid_ref("v1.2.3-rc1") == 1);
	assert(forge_valid_ref("feat/sub-branch") == 1);
	assert(forge_valid_ref("-flag") == 0);
	assert(forge_valid_ref("a..b") == 0);
	assert(forge_valid_ref("main@{0}") == 0);
	assert(forge_valid_ref("a//b") == 0);
	assert(forge_valid_ref("a/b/") == 0);
	assert(forge_valid_ref("bad;id") == 0);

	assert(forge_valid_rel_path("README.md") == 1);
	assert(forge_valid_rel_path("src/main.c") == 1);
	assert(forge_valid_rel_path("/etc/passwd") == 0);
	assert(forge_valid_rel_path("../secret") == 0);
	assert(forge_valid_rel_path("a/../b") == 0);
	assert(forge_valid_rel_path("a/b/") == 0);
	assert(forge_valid_rel_path("a\\b") == 0);

	assert(forge_valid_sha("deadbeef") == 1);
	assert(forge_valid_sha("0123456789abcdef0123456789abcdef01234567") == 1);
	assert(forge_valid_sha("123456") == 0);
	assert(forge_valid_sha("deadbeeg") == 0);

	char base[FORGE_MAX_REF], head[FORGE_MAX_REF];
	int three = 0;
	assert(forge_parse_compare_spec("v1.0.0..main", base, sizeof(base),
	                                head, sizeof(head), &three) == 0);
	assert(strcmp(base, "v1.0.0") == 0 && strcmp(head, "main") == 0 && three == 0);
	assert(forge_parse_compare_spec("v1.0.0...feat/x", base, sizeof(base),
	                                head, sizeof(head), &three) == 0);
	assert(strcmp(base, "v1.0.0") == 0 && strcmp(head, "feat/x") == 0 && three == 1);
	assert(forge_parse_compare_spec("..main", base, sizeof(base), head, sizeof(head), &three) != 0);
	assert(forge_parse_compare_spec("-f..main", base, sizeof(base), head, sizeof(head), &three) != 0);

	/* 2. Build a real bare repo fixture */
	char tmpl[] = "/tmp/test_forge_git_XXXXXX";
	char *root = mkdtemp(tmpl);
	assert(root != NULL);

	char cmd[2048];
	snprintf(cmd, sizeof(cmd),
	         "mkdir -p '%s/git/tty-pt' '%s/work' && "
	         "git init --bare '%s/git/tty-pt/demo.git' >/dev/null 2>&1 && "
	         "git --git-dir='%s/git/tty-pt/demo.git' symbolic-ref HEAD refs/heads/main && "
	         "printf 'owner=alice\\nprivate=0\\ndefault_branch=main\\nsoftware_id=demo\\n' > '%s/git/tty-pt/demo.git/ttypt-meta' && "
	         "git init --bare '%s/git/tty-pt/priv.git' >/dev/null 2>&1 && "
	         "printf 'owner=alice\\nprivate=1\\ndefault_branch=main\\n' > '%s/git/tty-pt/priv.git/ttypt-meta' && "
	         "git -C '%s/work' init >/dev/null 2>&1 && "
	         "git -C '%s/work' checkout -b main >/dev/null 2>&1 && "
	         "git -C '%s/work' config user.name Alice && "
	         "git -C '%s/work' config user.email alice@tty.pt && "
	         "mkdir -p '%s/work/src' && "
	         "printf '# Demo\\nHello world\\n' > '%s/work/README.md' && "
	         "printf 'int main(void) { return 0; }\\n' > '%s/work/src/main.c' && "
	         "git -C '%s/work' add . && "
	         "GIT_AUTHOR_DATE='2026-12-01T10:00:00Z' GIT_COMMITTER_DATE='2026-12-01T10:00:00Z' "
	         "git -C '%s/work' commit -m 'Initial commit' -m 'Body details here.' >/dev/null && "
	         "GIT_COMMITTER_DATE='2026-12-01T10:00:00Z' "
	         "git -C '%s/work' tag -a v1.0.0 -m 'First release' && "
	         "printf 'int main(void) { return 42; }\\n' > '%s/work/src/main.c' && "
	         "GIT_AUTHOR_DATE='2026-12-02T12:00:00Z' GIT_COMMITTER_DATE='2026-12-02T12:00:00Z' "
	         "git -C '%s/work' commit -am 'Return 42' >/dev/null && "
	         "git -C '%s/work' remote add origin '%s/git/tty-pt/demo.git' && "
	         "git -C '%s/work' push -q origin main --tags",
	         root, root, root, root, root, root, root,
	         root, root, root, root, root, root, root,
	         root, root, root, root, root, root, root, root);
	run_sh(cmd);

	char git_root[512], rdir[512];
	snprintf(git_root, sizeof(git_root), "%s/git", root);
	assert(forge_repo_dir_path(git_root, "tty-pt", "demo", rdir, sizeof(rdir)) == 0);

	/* 3. List repos respects ACLs */
	forge_repo_summary_t repos[8];
	int n_anon = forge_git_list_repos(git_root, NULL, NULL, repos, 8);
	assert(n_anon == 1);
	assert(strcmp(repos[0].repo, "demo") == 0);
	assert(strcmp(repos[0].head_subject, "Return 42") == 0);

	int n_alice = forge_git_list_repos(git_root, "alice", "tty-pt", repos, 8);
	assert(n_alice == 2);

	/* 4. Tree listing (dirs first) */
	forge_tree_entry_t entries[16];
	int ne = forge_git_tree(rdir, "main", NULL, entries, 16);
	assert(ne == 2);
	assert(strcmp(entries[0].type, "tree") == 0 && strcmp(entries[0].name, "src") == 0);
	assert(strcmp(entries[1].type, "blob") == 0 && strcmp(entries[1].name, "README.md") == 0);

	ne = forge_git_tree(rdir, "main", "src", entries, 16);
	assert(ne == 1);
	assert(strcmp(entries[0].path, "src/main.c") == 0);
	assert(forge_git_tree(rdir, "main", "README.md", entries, 16) < 0); /* not a tree */

	/* 5. Blob fetch */
	uint8_t *blob = NULL;
	size_t blen = 0;
	int trunc = 0;
	assert(forge_git_blob(rdir, "main", "src/main.c", &blob, &blen, 4096, &trunc) == 0);
	assert(trunc == 0);
	assert(strstr((const char *)blob, "return 42;") != NULL);
	free(blob);
	assert(forge_git_blob(rdir, "main", "src", &blob, &blen, 4096, &trunc) < 0); /* dir is not blob */

	/* 6. Commit log + commit show + compare */
	forge_commit_t commits[8];
	int nc = forge_git_log(rdir, "main", NULL, 10, 0, commits, 8);
	assert(nc == 2);
	assert(strcmp(commits[0].subject, "Return 42") == 0);
	assert(strcmp(commits[1].subject, "Initial commit") == 0);

	forge_commit_t single;
	char *diff = NULL;
	size_t dlen = 0;
	assert(forge_git_commit_show(rdir, commits[0].sha, &single, &diff, &dlen, 65536) == 0);
	assert(strcmp(single.subject, "Return 42") == 0);
	assert(diff != NULL && strstr(diff, "-int main(void) { return 0; }") != NULL);
	assert(strstr(diff, "+int main(void) { return 42; }") != NULL);
	free(single.body);
	free(diff);

	size_t cmp_cnt = 0;
	assert(forge_git_compare(rdir, "v1.0.0", "main", 0, commits, 8, &cmp_cnt, &diff, &dlen, 65536) == 0);
	assert(cmp_cnt == 1);
	assert(diff != NULL && strstr(diff, "+int main(void) { return 42; }") != NULL);
	free(diff);

	/* 7. Refs (branch + tag) */
	forge_ref_t refs[16];
	int nr = forge_git_refs(rdir, refs, 16);
	assert(nr == 2);
	int saw_main = 0, saw_tag = 0;
	for (int i = 0; i < nr; i++) {
		if (!refs[i].is_tag && strcmp(refs[i].name, "main") == 0)
			saw_main = 1;
		if (refs[i].is_tag && strcmp(refs[i].name, "v1.0.0") == 0 &&
		    strcmp(refs[i].subject, "First release") == 0)
			saw_tag = 1;
	}
	assert(saw_main && saw_tag);

	/* 8. Deterministic .tar.gz archive (byte-for-byte identical across calls) */
	uint8_t *tgz1 = NULL, *tgz2 = NULL;
	size_t l1 = 0, l2 = 0;
	assert(forge_git_archive_targz(rdir, "v1.0.0", "demo-v1.0.0", &tgz1, &l1, 1024 * 1024) == 0);
	assert(forge_git_archive_targz(rdir, "v1.0.0", "demo-v1.0.0", &tgz2, &l2, 1024 * 1024) == 0);
	assert(l1 > 32 && l1 == l2);
	assert(tgz1[0] == 0x1f && tgz1[1] == 0x8b); /* gzip magic */
	assert(memcmp(tgz1, tgz2, l1) == 0);        /* deterministic! */
	free(tgz1);
	free(tgz2);

	/* 9. Annotated tag log (loose tag peeling via pure-C object reader) */
	forge_commit_t tag_c;
	assert(forge_git_log(rdir, "v1.0.0", NULL, 1, 0, &tag_c, 1) == 1);
	assert(strcmp(tag_c.subject, "Initial commit") == 0);
	assert(strcmp(tag_c.date, "2026-12-01") == 0);
	assert(strcmp(tag_c.author, "Alice") == 0);

	/* 10. Fast zero-fork ref listing (loose) */
	forge_ref_t frefs[16];
	int nfr = forge_git_refs_fast(rdir, frefs, 16);
	assert(nfr == 2);
	assert(frefs[0].is_tag == 0 && strcmp(frefs[0].name, "main") == 0);
	assert(frefs[1].is_tag == 1 && strcmp(frefs[1].name, "v1.0.0") == 0);

	/* 11. Fully packed repo (git gc: pack-v2 .idx/.pack + packed-refs) */
	snprintf(cmd, sizeof(cmd),
	         "git --git-dir='%s' gc --aggressive --prune=now >/dev/null 2>&1",
	         rdir);
	run_sh(cmd);

	/* Verify packed-refs + pack-v2 reader on freshly pushed commit + tag */
	snprintf(cmd, sizeof(cmd),
	         "printf 'int main(void) { return 99; }\\n' > '%s/work/src/main.c' && "
	         "printf 'new file\\n' > '%s/work/EXTRA.txt' && "
	         "git -C '%s/work' add . && "
	         "GIT_AUTHOR_DATE='2026-12-05T08:00:00Z' GIT_COMMITTER_DATE='2026-12-05T08:00:00Z' "
	         "git -C '%s/work' commit -m 'Return 99' >/dev/null && "
	         "GIT_COMMITTER_DATE='2026-12-05T08:00:00Z' "
	         "git -C '%s/work' tag -a v2.0.0 -m 'Second release' && "
	         "git -C '%s/work' push -q origin main --tags && "
	         "git --git-dir='%s' gc --prune=now >/dev/null 2>&1",
	         root, root, root, root, root, root, rdir);
	run_sh(cmd);

	/* 12. Immediate cache invalidation after push + pack */
	n_anon = forge_git_list_repos(git_root, NULL, NULL, repos, 8);
	assert(n_anon == 1);
	assert(strcmp(repos[0].head_subject, "Return 99") == 0);
	assert(strcmp(repos[0].head_date, "2026-12-05") == 0);

	ne = forge_git_tree(rdir, "main", NULL, entries, 16);
	assert(ne == 3); /* src, EXTRA.txt, README.md */

	assert(forge_git_blob(rdir, "main", "src/main.c", &blob, &blen, 4096, &trunc) == 0);
	assert(strstr((const char *)blob, "return 99;") != NULL);
	free(blob);

	/* Second blob read hits content-addressed cache; verify truncation parity */
	assert(forge_git_blob(rdir, "main", "src/main.c", &blob, &blen, 10, &trunc) == 0);
	assert(trunc == 1 && blen == 10);
	free(blob);

	nr = forge_git_refs(rdir, refs, 16);
	assert(nr == 3); /* main, v2.0.0, v1.0.0 */
	nfr = forge_git_refs_fast(rdir, frefs, 16);
	assert(nfr == 3);
	assert(frefs[0].is_tag == 0 && strcmp(frefs[0].name, "main") == 0);
	assert(frefs[1].is_tag == 1 && strcmp(frefs[1].name, "v2.0.0") == 0);

	/* Verify packed tag peeling via pure-C pack-v2 reader */
	assert(forge_git_log(rdir, "v2.0.0", NULL, 1, 0, &tag_c, 1) == 1);
	assert(strcmp(tag_c.subject, "Return 99") == 0);
	assert(strcmp(tag_c.date, "2026-12-05") == 0);

	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", root);
	run_sh(cmd);

	printf("test_forge_git: ALL PASSED\n");
	return 0;
}
