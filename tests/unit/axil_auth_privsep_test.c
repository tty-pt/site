/* Privsep unit tests for axil-auth.
 *
 * Exercises the jailed credential worker over socketpair(AF_UNIX, SOCK_STREAM):
 *   - AUTH_PRIV_VERIFY + HMAC-SHA256 TTY ticket mint/verify + fail-closed checks
 *   - auth_get_tty_ticket() binding via pending ticket -> AXIL_TTY_TICKET
 *   - AUTH_PRIV_REGISTER (passwd 0644 + /bin/false shell, shadow 0600, skip_confirm)
 *   - AUTH_PRIV_CONFIRM (wrong code denied, valid code activates account)
 *   - AUTH_PRIV_GROUP_SYNC (normal group persisted, system lines preserved,
 *     privileged groups wheel/sudo/root refused)
 *   - Zero password hashes stored in parent (_www) users_map
 */

#include <ttypt/auth-config.h>
#include <ttypt/axil.h>

int auth_password_matches(const char *username, const char *password);
int auth_get_uid(const char *username);
int auth_get_tty_ticket(int fd, char *out, size_t len);
int auth_create_group(const char *grp_name);
int auth_group_add_member(const char *grp_name, const char *username);

#include <crypt.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(label, condition)                                                \
	do {                                                                   \
		if (condition)                                                 \
			printf("PASS %s\n", label);                            \
		else {                                                         \
			printf("FAIL %s (line %d)\n", label, __LINE__);        \
			failures++;                                            \
		}                                                              \
	} while (0)

static int failures = 0;

static void
write_file(const char *path, const char *content, mode_t mode)
{
	FILE *f = fopen(path, "w");
	if (!f) {
		perror(path);
		exit(1);
	}
	fputs(content, f);
	fclose(f);
	chmod(path, mode);
}

static void
read_file_buf(const char *path, char *buf, size_t len)
{
	buf[0] = '\0';
	FILE *f = fopen(path, "r");
	if (!f)
		return;
	size_t n = fread(buf, 1, len - 1, f);
	buf[n] = '\0';
	fclose(f);
}

int
main(void)
{
	char test_dir[] = "/tmp/test_axil_auth_privsep_XXXXXX";
	if (!mkdtemp(test_dir)) {
		perror("mkdtemp");
		return 1;
	}

	char etc_dir[PATH_MAX], users_dir[PATH_MAX], home_dir[PATH_MAX];
	char shadow_file[PATH_MAX], passwd_file[PATH_MAX], group_file[PATH_MAX];

	snprintf(etc_dir, sizeof(etc_dir), "%s/etc", test_dir);
	snprintf(users_dir, sizeof(users_dir), "%s/users", test_dir);
	snprintf(home_dir, sizeof(home_dir), "%s/home", test_dir);
	mkdir(etc_dir, 0755);
	mkdir(users_dir, 0755);
	mkdir(home_dir, 0755);

	snprintf(shadow_file, sizeof(shadow_file), "%s/shadow", etc_dir);
	snprintf(passwd_file, sizeof(passwd_file), "%s/passwd", etc_dir);
	snprintf(group_file, sizeof(group_file), "%s/group", etc_dir);

	const char *ALICE_PW = "alice-privsep-pw";
	char *hash = crypt(ALICE_PW, "$2b$04$abcdefghijklmnopqrstuv");
	if (!hash || strncmp(hash, "$2b$", 4) != 0) {
		fprintf(stderr, "FATAL: crypt() failed\n");
		return 1;
	}

	char shadow_buf[1024];
	snprintf(shadow_buf, sizeof(shadow_buf),
	         "alice:%s:19000:0:99999:7:::\n"
	         "locked:*:19000:0:99999:7:::\n",
	         hash);
	write_file(shadow_file, shadow_buf, 0600);

	write_file(passwd_file,
	           "alice:x:1001:67::/home/alice:/bin/false\n"
	           "locked:x:1002:67::/home/locked:/bin/false\n",
	           0644);

	write_file(group_file,
	           "root:x:0:\n"
	           "wheel:x:0:\n"
	           "www:x:67:\n",
	           0644);

	/* Fast bcrypt cost for registration tests. */
	setenv("AUTH_BCRYPT_COST", "4", 1);

	auth_config.etc_dir = etc_dir;
	auth_config.users_dir = users_dir;
	auth_config.home_dir = home_dir;
	auth_config.www_gid = 67;
	auth_config.session_ttl = 3600;
	auth_init();

	unsigned char key[32];
	unsigned char wrong_key[32];
	for (int i = 0; i < 32; i++) {
		key[i] = (unsigned char)(0xA5 ^ (i * 7));
		wrong_key[i] = (unsigned char)(0x5A ^ (i * 7));
	}

	CHECK("privsep worker starts", auth_privsep_start_with_key(key) == 0);
	CHECK("parent knows public uid for alice", auth_get_uid("alice") == 1001);

	/* 1. Verify + TTY ticket minting */
	CHECK("worker rejects wrong password",
	      auth_password_matches("alice", "wrong-password") == 0);
	CHECK("worker rejects locked account",
	      auth_password_matches("locked", ALICE_PW) == 0);
	CHECK("worker accepts valid password",
	      auth_password_matches("alice", ALICE_PW) == 1);

	int sp[2];
	CHECK("socketpair for env fd", socketpair(AF_UNIX, SOCK_STREAM, 0, sp) == 0);
	axil_env_put(sp[0], "REMOTE_USER", "alice");

	char ticket[256] = {0};
	CHECK("auth_get_tty_ticket binds pending ticket",
	      auth_get_tty_ticket(sp[0], ticket, sizeof(ticket)) == 1 && ticket[0] != '\0');

	char ticket2[256] = {0};
	CHECK("auth_get_tty_ticket persists on fd env for subsequent calls",
	      auth_get_tty_ticket(sp[0], ticket2, sizeof(ticket2)) == 1 &&
	      strcmp(ticket, ticket2) == 0);

	int vuid = -1;
	CHECK("valid ticket verifies with matching key and user",
	      auth_ticket_verify(key, "alice", ticket, &vuid) == 1 && vuid == 1001);
	CHECK("ticket rejected with wrong key",
	      auth_ticket_verify(wrong_key, "alice", ticket, NULL) == 0);
	CHECK("ticket rejected for wrong username",
	      auth_ticket_verify(key, "bob", ticket, NULL) == 0);

	char forged[256];
	snprintf(forged, sizeof(forged), "%s", ticket);
	size_t flen = strlen(forged);
	forged[flen - 1] = (forged[flen - 1] == 'a') ? 'b' : 'a';
	CHECK("forged MAC ticket rejected",
	      auth_ticket_verify(key, "alice", forged, NULL) == 0);

	char tampered_uid[256];
	const char *colon = strchr(ticket, ':');
	snprintf(tampered_uid, sizeof(tampered_uid), "0%s", colon ? colon : "");
	CHECK("tampered UID ticket rejected",
	      auth_ticket_verify(key, "alice", tampered_uid, NULL) == 0);

	CHECK("expired ticket rejected",
	      auth_ticket_verify(key, "alice",
	          "1001:1000000:1000100:0000000000000000000000000000000000000000000000000000000000000000",
	          NULL) == 0);

	close(sp[0]);
	close(sp[1]);

	/* 2. Register (confirm required) + confirm flow */
	int bob_uid = -1;
	char bob_ticket[256] = {0};
	CHECK("privsep register bob (pending confirmation)",
	      auth_privsep_register("bob", "bob-secret-pw", "bob@example.com", 0,
	                            &bob_uid, bob_ticket, sizeof(bob_ticket)) == 0 &&
	      bob_uid >= 10000 && bob_ticket[0] == '\0');
	CHECK("unconfirmed bob cannot log in yet",
	      auth_password_matches("bob", "bob-secret-pw") == 0);

	char passwd_content[4096];
	read_file_buf(passwd_file, passwd_content, sizeof(passwd_content));
	CHECK("registered bob has /bin/false shell in passwd",
	      strstr(passwd_content, "bob:x:") != NULL &&
	      strstr(passwd_content, ":/bin/false\n") != NULL &&
	      strstr(passwd_content, ":/bin/sh") == NULL);

	struct stat pst, sst;
	CHECK("passwd file mode is 0644 (readable by _www)",
	      stat(passwd_file, &pst) == 0 && (pst.st_mode & 0777) == 0644);
	CHECK("shadow file mode is 0600",
	      stat(shadow_file, &sst) == 0 && (sst.st_mode & 0777) == 0600);

	char rcode_path[PATH_MAX], rcode[128] = {0};
	snprintf(rcode_path, sizeof(rcode_path), "%s/bob/rcode", users_dir);
	read_file_buf(rcode_path, rcode, sizeof(rcode));
	CHECK("confirmation rcode created", rcode[0] != '\0');
	CHECK("wrong confirmation code rejected",
	      auth_privsep_confirm("bob", "definitely-wrong-code") != 0);
	CHECK("valid confirmation code activates bob",
	      auth_privsep_confirm("bob", rcode) == 0);
	CHECK("confirmed bob can now authenticate",
	      auth_password_matches("bob", "bob-secret-pw") == 1);

	/* 3. Register with skip_confirm mints valid ticket immediately */
	int carol_uid = -1;
	char carol_ticket[256] = {0};
	CHECK("privsep register carol (skip_confirm) returns signed ticket",
	      auth_privsep_register("carol", "carol-secret-pw", "", 1,
	                            &carol_uid, carol_ticket, sizeof(carol_ticket)) == 0 &&
	      carol_uid > bob_uid && carol_ticket[0] != '\0');
	int carol_vuid = -1;
	CHECK("carol ticket verifies",
	      auth_ticket_verify(key, "carol", carol_ticket, &carol_vuid) == 1 &&
	      carol_vuid == carol_uid);

	/* 4. Group sync + privileged group rejection */
	int bass_gid = auth_create_group("choir_bass");
	CHECK("create managed group succeeds via worker", bass_gid >= 2000);
	CHECK("add alice to managed group succeeds via worker",
	      auth_group_add_member("choir_bass", "alice") == 0);

	CHECK("refuse creating privileged group 'sudo'",
	      auth_create_group("sudo") < 0);
	CHECK("refuse adding alice to privileged group 'wheel'",
	      auth_group_add_member("wheel", "alice") < 0);
	CHECK("refuse adding alice to privileged group 'root'",
	      auth_group_add_member("root", "alice") < 0);

	char group_content[4096];
	read_file_buf(group_file, group_content, sizeof(group_content));
	CHECK("etc/group contains choir_bass with alice",
	      strstr(group_content, "choir_bass:x:") != NULL &&
	      strstr(group_content, "alice") != NULL);
	CHECK("etc/group preserves root:x:0: verbatim",
	      strstr(group_content, "root:x:0:\n") != NULL);
	CHECK("etc/group preserves wheel:x:0: untouched",
	      strstr(group_content, "wheel:x:0:\n") != NULL);

	/* 5. Stop worker and prove parent (_www) never held password hashes */
	auth_privsep_stop();
	CHECK("after worker stop, parent users_map has no password hashes",
	      auth_password_matches("alice", ALICE_PW) == 0);

	/* Cleanup */
	char cmd[PATH_MAX + 32];
	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", test_dir);
	(void)system(cmd);

	printf("\naxil_auth_privsep_test: %s\n",
	       failures == 0 ? "ALL PASS" : "SOME FAILURES");
	return failures ? 1 : 0;
}
