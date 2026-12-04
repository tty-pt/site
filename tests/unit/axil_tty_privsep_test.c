#define _XOPEN_SOURCE 700
#define _DEFAULT_SOURCE 1

#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include <ttypt/axil-tty-privsep.h>
#include "../../external/axil-auth/src/auth-privsep-crypto.h"
#include "../../external/axil-tty/src/tty-privsep-crypto.h"

static int pass_count = 0;
static int fail_count = 0;

static void
check(int cond, const char *label)
{
	if (cond) {
		pass_count++;
		printf("PASS %s\n", label);
	} else {
		fail_count++;
		fprintf(stderr, "FAIL %s\n", label);
	}
}

static int
read_all_with_timeout(int fd, char *buf, size_t cap, int timeout_ms)
{
	size_t total = 0;
	int elapsed = 0;
	while (total + 1 < cap && elapsed < timeout_ms) {
		struct pollfd pfd;
		pfd.fd = fd;
		pfd.events = POLLIN | POLLHUP;
		pfd.revents = 0;
		int pr = poll(&pfd, 1, 100);
		if (pr < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (pr == 0) {
			elapsed += 100;
			continue;
		}
		ssize_t n = read(fd, buf + total, cap - 1 - total);
		if (n > 0) {
			total += (size_t)n;
			continue;
		}
		if (n == 0 || (n < 0 && (errno == EIO || errno == EBADF)))
			break;
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			elapsed += 100;
			continue;
		}
		break;
	}
	buf[total] = '\0';
	return (int)total;
}

int
main(void)
{
	signal(SIGPIPE, SIG_IGN);

	/* 1. Cross-module HMAC ticket compatibility (axil-auth mint -> axil-tty verify) */
	unsigned char key[32];
	unsigned char wrong_key[32];
	for (size_t i = 0; i < sizeof(key); i++) {
		key[i] = (unsigned char)(0xA5u ^ (unsigned char)(i * 13u + 7u));
		wrong_key[i] = (unsigned char)(key[i] ^ 0xFFu);
	}

	char ticket[256] = {0};
	long long now = (long long)time(NULL);
	check(auth_ticket_mint(key, "alice", 1001, 300, ticket, sizeof(ticket)) == 0,
	      "auth_ticket_mint succeeds");
	int v_uid = -1, a_uid = -1;
	check(auth_ticket_verify_internal(key, "alice", ticket, &a_uid) == 1 && a_uid == 1001,
	      "auth_ticket_verify_internal accepts own minted ticket");
	check(auth_ct_streq("alice", "alice") == 1 && auth_ct_streq("alice", "bob") == 0,
	      "auth_ct_streq compares strings in constant time");
	check(tty_ticket_verify_internal(key, "alice", ticket, &v_uid) == 1 && v_uid == 1001,
	      "tty_ticket_verify_internal accepts canonical ticket minted by axil-auth");
	check(tty_ticket_verify_internal(wrong_key, "alice", ticket, &v_uid) == 0,
	      "tty_ticket_verify_internal rejects ticket with wrong key");
	check(tty_ticket_verify_internal(key, "bob", ticket, &v_uid) == 0,
	      "tty_ticket_verify_internal rejects username mismatch");

	/* Build a cryptographically signed but expired ticket */
	char expired_ticket[256] = {0};
	{
		unsigned char msg[96], mac[32];
		char hex[65];
		int64_t iss = (int64_t)(now - 120);
		int64_t exp = (int64_t)(now - 10);
		check(auth_ticket_build_msg(msg, "alice", 1001, iss, exp) == 0,
		      "build expired ticket message");
		auth_hmac_sha256(key, msg, sizeof(msg), mac);
		for (int i = 0; i < 32; i++) {
			hex[i * 2]     = "0123456789abcdef"[(mac[i] >> 4) & 0x0f];
			hex[i * 2 + 1] = "0123456789abcdef"[mac[i] & 0x0f];
		}
		hex[64] = '\0';
		snprintf(expired_ticket, sizeof(expired_ticket), "1001:%lld:%lld:%s",
		         (long long)iss, (long long)exp, hex);
	}
	check(tty_ticket_verify_internal(key, "alice", expired_ticket, &v_uid) == 0,
	      "tty_ticket_verify_internal rejects expired ticket");

	/* 2. Policy rail tests on synthetic struct passwd entries */
	char reason[128];
	struct passwd pw;
	memset(&pw, 0, sizeof(pw));
	pw.pw_name = "axil_unpriv_synthetic_user";
	pw.pw_uid = 1001;
	pw.pw_gid = 1001;
	pw.pw_shell = "/bin/sh";
	pw.pw_dir = "/tmp";

	check(tty_privsep_policy_check_pw(&pw, 1001, 33, reason, sizeof(reason)) == 0,
	      "policy allows unprivileged uid=1001 gid=1001 /bin/sh");

	pw.pw_uid = 0;
	check(tty_privsep_policy_check_pw(&pw, 0, 33, reason, sizeof(reason)) != 0,
	      "policy denies uid=0");

	pw.pw_uid = 1001;
	pw.pw_gid = 0;
	check(tty_privsep_policy_check_pw(&pw, 1001, 33, reason, sizeof(reason)) != 0,
	      "policy denies gid=0");

	pw.pw_uid = 500;
	pw.pw_gid = 500;
	check(tty_privsep_policy_check_pw(&pw, 500, 33, reason, sizeof(reason)) != 0,
	      "policy denies uid < 1000");

	pw.pw_uid = 1001;
	pw.pw_gid = 1001;
	check(tty_privsep_policy_check_pw(&pw, 1001, 1001, reason, sizeof(reason)) != 0,
	      "policy denies uid == www_uid");

	check(tty_privsep_policy_check_pw(&pw, 1002, 33, reason, sizeof(reason)) != 0,
	      "policy denies ticket_uid != pw_uid");

	pw.pw_shell = "/bin/false";
	check(tty_privsep_policy_check_pw(&pw, 1001, 33, reason, sizeof(reason)) != 0,
	      "policy denies /bin/false shell");

	pw.pw_shell = "/sbin/nologin";
	check(tty_privsep_policy_check_pw(&pw, 1001, 33, reason, sizeof(reason)) != 0,
	      "policy denies /sbin/nologin shell");

	pw.pw_shell = "";
	check(tty_privsep_policy_check_pw(&pw, 1001, 33, reason, sizeof(reason)) != 0,
	      "policy denies empty shell");

	pw.pw_shell = "sh";
	check(tty_privsep_policy_check_pw(&pw, 1001, 33, reason, sizeof(reason)) != 0,
	      "policy denies relative shell path");

	/* Privileged group check using an actual member of sudo/wheel/adm/root if present */
	const char *priv_grps[] = { "sudo", "wheel", "adm", "docker", "root", NULL };
	const char *priv_user = NULL;
	for (int gi = 0; priv_grps[gi] && !priv_user; gi++) {
		struct group *gr = getgrnam(priv_grps[gi]);
		if (gr && gr->gr_mem && gr->gr_mem[0])
			priv_user = gr->gr_mem[0];
	}
	if (priv_user) {
		struct passwd *ppw = getpwnam(priv_user);
		if (ppw && ppw->pw_uid >= 1000 && ppw->pw_gid != 0) {
			struct passwd pcopy = *ppw;
			pcopy.pw_shell = "/bin/sh";
			check(tty_privsep_policy_check_pw(&pcopy, (int)pcopy.pw_uid, 65534,
			                                  reason, sizeof(reason)) != 0,
			      "policy denies real privileged-group member (sudo/wheel/adm/docker)");
		}
	}

	/* 3. man argument validator tests */
	check(tty_privsep_validate_man_arg("nd", 0) == 0,
	      "man validator allows simple topic");
	check(tty_privsep_validate_man_arg("foo-bar_1.2", 0) == 0,
	      "man validator allows topic with - _ .");
	check(tty_privsep_validate_man_arg("-P", 0) != 0,
	      "man validator denies leading dash flag in topic");
	check(tty_privsep_validate_man_arg("foo/bar", 0) != 0,
	      "man validator denies slash in topic");
	check(tty_privsep_validate_man_arg("foo;id", 0) != 0,
	      "man validator denies shell metachar in topic");
	check(tty_privsep_validate_man_arg("man/nd.10", 1) == 0,
	      "man validator allows relative .10 path");
	check(tty_privsep_validate_man_arg("/tmp/dir/hello.10", 1) == 0,
	      "man validator allows absolute .10 path");
	check(tty_privsep_validate_man_arg("../etc/passwd.10", 1) != 0,
	      "man validator denies .. traversal in path");
	check(tty_privsep_validate_man_arg("/etc/passwd", 1) != 0,
	      "man validator denies non-.10 path");
	check(tty_privsep_validate_man_arg("/tmp/a;id.10", 1) != 0,
	      "man validator denies metachar in path");

	/* 4. Live jailed PTY privsep worker tests */
	uid_t my_uid = geteuid();
	gid_t my_gid = getegid();
	check(tty_privsep_start_with_key(key, my_uid, my_gid) == 0,
	      "tty_privsep_start_with_key starts live worker");

	int pty_fd = -1;
	pid_t child_pid = -1;
	memset(reason, 0, sizeof(reason));
	check(tty_privsep_request_shell("alice", "alice:1001:9999999999:0000", 24, 80,
	                                &pty_fd, &child_pid, reason, sizeof(reason)) != 0 &&
	      pty_fd < 0,
	      "worker rejects forged shell ticket");

	check(tty_privsep_request_shell("alice", expired_ticket, 24, 80,
	                                &pty_fd, &child_pid, reason, sizeof(reason)) != 0 &&
	      pty_fd < 0,
	      "worker rejects expired shell ticket");

	/* Valid cryptographic ticket for current user must STILL be denied by policy
	 * because www_uid == my_uid (and user may also be in privileged group). */
	struct passwd *me = getpwuid(my_uid);
	if (me && me->pw_name) {
		char me_ticket[256] = {0};
		check(auth_ticket_mint(key, me->pw_name, (int)my_uid, 300,
		                       me_ticket, sizeof(me_ticket)) == 0,
		      "mint valid ticket for current user");
		check(tty_privsep_request_shell(me->pw_name, me_ticket, 24, 80,
		                                &pty_fd, &child_pid, reason, sizeof(reason)) != 0 &&
		      pty_fd < 0,
		      "worker enforces www_uid/priv-group rail even with valid HMAC ticket");
	}

	/* Bad man requests denied by worker */
	check(tty_privsep_request_man(1, "../etc/passwd.10", 24, 80,
	                              &pty_fd, &child_pid, reason, sizeof(reason)) != 0 &&
	      pty_fd < 0,
	      "worker rejects traversal man path");
	check(tty_privsep_request_man(1, "/etc/passwd", 24, 80,
	                              &pty_fd, &child_pid, reason, sizeof(reason)) != 0 &&
	      pty_fd < 0,
	      "worker rejects non-.10 man path");
	check(tty_privsep_request_man(0, "-Pcat", 24, 80,
	                              &pty_fd, &child_pid, reason, sizeof(reason)) != 0 &&
	      pty_fd < 0,
	      "worker rejects flag-injection man topic");

	/* Real SCM_RIGHTS PTY passing with TTY_PRIV_MAN on a temp .10 roff file */
	char tmpdir[] = "/tmp/axil_tty_privsep_XXXXXX";
	char *d = mkdtemp(tmpdir);
	check(d != NULL, "mkdtemp for temp manpage");
	if (d) {
		char manpath[256];
		snprintf(manpath, sizeof(manpath), "%s/hello.10", d);
		FILE *f = fopen(manpath, "w");
		check(f != NULL, "create temp .10 manpage");
		if (f) {
			fputs(".TH HELLO 10\n"
			      ".SH NAME\n"
			      "hello \\- PRIVSEP_MAN_OK_MARKER\n", f);
			fclose(f);

			pty_fd = -1;
			child_pid = -1;
			memset(reason, 0, sizeof(reason));
			int mrc = tty_privsep_request_man(1, manpath, 24, 80,
			                                  &pty_fd, &child_pid,
			                                  reason, sizeof(reason));
			check(mrc == 0 && pty_fd >= 0 && child_pid > 1,
			      "worker spawns /usr/bin/man and passes master_fd via SCM_RIGHTS");
			if (mrc == 0 && pty_fd >= 0) {
				fcntl(pty_fd, F_SETFL, O_NONBLOCK);
				char out[8192];
				int n = read_all_with_timeout(pty_fd, out, sizeof(out), 3000);
				check(n > 0 && strstr(out, "PRIVSEP_MAN_OK_MARKER") != NULL,
				      "master_fd received via SCM_RIGHTS streams rendered manpage output");
				check(tty_privsep_request_kill(child_pid) == 0,
				      "TTY_PRIV_KILL succeeds for spawned man child");
				close(pty_fd);
			}
			unlink(manpath);
		}
		rmdir(d);
	}

	/* Clean worker stop */
	tty_privsep_stop();
	check(tty_privsep_request_kill(99999) != 0,
	      "requests fail cleanly after tty_privsep_stop");

	printf("\nSummary: %d passed, %d failed\n", pass_count, fail_count);
	return fail_count ? 1 : 0;
}
