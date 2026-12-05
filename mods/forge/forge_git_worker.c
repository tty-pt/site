#define _POSIX_C_SOURCE 200809L

/*
 * forge-git-worker — Privsep Smart HTTP Git backend worker for tty.pt.
 *
 * Listens on an AF_UNIX socket (-s <path>) or loopback TCP port (-p <port>)
 * behind axil's axil_proxy_prefix("/git/", "unix:...", 0). Enforces PAT auth
 * (mods/auth/auth_cred) and fail-closed repo ACLs (mods/forge/forge_acl),
 * then streams binary requests/responses through standard git-http-backend.
 *
 * Zero blocking of axil, NUL-safe binary streaming, zero shell invocation.
 */

#include "../auth/auth_cred.h"
#include "forge_acl.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define MAX_REQ_HEAD      16384
#define MAX_CGI_HEAD      16384
#define MAX_BODY_BYTES    (64u * 1024u * 1024u)

static volatile sig_atomic_t g_stop = 0;

static void
on_term(int sig)
{
	(void)sig;
	g_stop = 1;
}

static void
on_chld(int sig)
{
	int saved = errno;
	(void)sig;
	while (waitpid(-1, NULL, WNOHANG) > 0)
		;
	errno = saved;
}

static int
write_all(int fd, const void *buf, size_t len)
{
	const uint8_t *p = (const uint8_t *)buf;
	while (len > 0) {
		ssize_t w = write(fd, p, len);
		if (w < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		if (w == 0)
			return -1;
		p += (size_t)w;
		len -= (size_t)w;
	}
	return 0;
}

static void
send_simple_http(int fd, int status, const char *reason,
                 const char *extra_hdr, const char *body)
{
	size_t blen = body ? strlen(body) : 0;
	char hdr[1024];
	int n = snprintf(hdr, sizeof(hdr),
	                 "HTTP/1.1 %d %s\r\n"
	                 "Content-Type: text/plain; charset=utf-8\r\n"
	                 "Content-Length: %zu\r\n"
	                 "Cache-Control: no-store\r\n"
	                 "%s"
	                 "Connection: close\r\n\r\n",
	                 status, reason, blen, extra_hdr ? extra_hdr : "");
	if (n > 0 && (size_t)n < sizeof(hdr)) {
		(void)write_all(fd, hdr, (size_t)n);
		if (blen > 0)
			(void)write_all(fd, body, blen);
	}
}

static const char *
find_git_http_backend(const char *override_path)
{
	if (override_path && override_path[0] && access(override_path, X_OK) == 0)
		return override_path;
	static const char *candidates[] = {
		"/usr/lib/git-core/git-http-backend",
		"/usr/libexec/git-core/git-http-backend",
		"/usr/local/libexec/git/git-http-backend",
		"/usr/local/lib/git-core/git-http-backend",
	};
	for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
		if (access(candidates[i], X_OK) == 0)
			return candidates[i];
	}
	return NULL;
}

static int
parse_basic_auth(const char *auth_hdr, char *out_user, size_t user_sz,
                 char *out_pass, size_t pass_sz)
{
	if (!auth_hdr || strncasecmp(auth_hdr, "Basic ", 6) != 0)
		return -1;
	const char *b64 = auth_hdr + 6;
	while (*b64 == ' ' || *b64 == '\t')
		b64++;
	uint8_t dec[256];
	int dlen = auth_cred_b64_decode(b64, dec, sizeof(dec) - 1);
	if (dlen <= 0)
		return -1;
	dec[dlen] = '\0';

	char *colon = memchr(dec, ':', (size_t)dlen);
	if (!colon) {
		auth_cred_wipe(dec, sizeof(dec));
		return -1;
	}
	size_t ulen = (size_t)(colon - (char *)dec);
	size_t plen = (size_t)dlen - ulen - 1u;
	if (ulen >= user_sz || plen >= pass_sz) {
		auth_cred_wipe(dec, sizeof(dec));
		return -1;
	}
	memcpy(out_user, dec, ulen);
	out_user[ulen] = '\0';
	memcpy(out_pass, colon + 1, plen);
	out_pass[plen] = '\0';
	auth_cred_wipe(dec, sizeof(dec));
	return 0;
}

static void
handle_client(int cfd, const char *git_root, const char *auth_dir,
              const char *backend_bin)
{
	uint8_t reqbuf[MAX_REQ_HEAD + 1];
	size_t rlen = 0;
	size_t head_end = 0;

	/* 1. Read HTTP request head up to \r\n\r\n */
	while (rlen < MAX_REQ_HEAD) {
		ssize_t n = read(cfd, reqbuf + rlen, MAX_REQ_HEAD - rlen);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			return;
		}
		if (n == 0)
			break;
		rlen += (size_t)n;
		for (size_t i = (rlen > (size_t)n + 3) ? (rlen - (size_t)n - 3) : 0;
		     i + 4 <= rlen; i++)
		{
			if (reqbuf[i] == '\r' && reqbuf[i + 1] == '\n' &&
			    reqbuf[i + 2] == '\r' && reqbuf[i + 3] == '\n')
			{
				head_end = i + 4;
				break;
			}
		}
		if (head_end)
			break;
	}
	if (!head_end) {
		send_simple_http(cfd, 400, "Bad Request", NULL, "Malformed HTTP header\n");
		return;
	}

	/* Make a NUL-terminated copy of the request head for parsing */
	char head_str[MAX_REQ_HEAD + 1];
	memcpy(head_str, reqbuf, head_end);
	head_str[head_end] = '\0';

	char *line_end = strstr(head_str, "\r\n");
	if (!line_end) {
		send_simple_http(cfd, 400, "Bad Request", NULL, "Malformed request line\n");
		return;
	}
	*line_end = '\0';

	char method[16] = { 0 };
	char target[2048] = { 0 };
	char proto[16] = { 0 };
	if (sscanf(head_str, "%15s %2047s %15s", method, target, proto) != 3) {
		send_simple_http(cfd, 400, "Bad Request", NULL, "Invalid request line\n");
		return;
	}
	if (strcmp(method, "GET") != 0 && strcmp(method, "POST") != 0 &&
	    strcmp(method, "HEAD") != 0)
	{
		send_simple_http(cfd, 405, "Method Not Allowed", NULL, "Method not allowed\n");
		return;
	}

	/* Split target into uri and query */
	char *qmark = strchr(target, '?');
	const char *query = "";
	if (qmark) {
		*qmark = '\0';
		query = qmark + 1;
	}

	/* Parse relevant headers */
	char auth_hdr[512] = { 0 };
	char content_type[256] = { 0 };
	char git_proto[64] = { 0 };
	size_t content_length = 0;

	char *hp = line_end + 2;
	while (*hp && !(hp[0] == '\r' && hp[1] == '\n')) {
		char *next = strstr(hp, "\r\n");
		if (!next)
			break;
		*next = '\0';
		char *col = strchr(hp, ':');
		if (col) {
			*col++ = '\0';
			while (*col == ' ' || *col == '\t')
				col++;
			if (strcasecmp(hp, "Authorization") == 0)
				snprintf(auth_hdr, sizeof(auth_hdr), "%s", col);
			else if (strcasecmp(hp, "Content-Type") == 0)
				snprintf(content_type, sizeof(content_type), "%s", col);
			else if (strcasecmp(hp, "Content-Length") == 0)
				content_length = (size_t)strtoull(col, NULL, 10);
			else if (strcasecmp(hp, "Git-Protocol") == 0)
				snprintf(git_proto, sizeof(git_proto), "%s", col);
		}
		hp = next + 2;
	}

	if (content_length > MAX_BODY_BYTES) {
		send_simple_http(cfd, 413, "Payload Too Large", NULL, "Pack too large\n");
		return;
	}

	/* 2. Validate Smart HTTP Git path */
	char org[FORGE_MAX_ORG] = { 0 };
	char repo[FORGE_MAX_REPO] = { 0 };
	char subpath[FORGE_MAX_SUBPATH] = { 0 };
	int need_write = 0;

	if (forge_parse_git_http_path(target, query, org, sizeof(org),
	                              repo, sizeof(repo),
	                              subpath, sizeof(subpath),
	                              &need_write) != 0)
	{
		send_simple_http(cfd, 404, "Not Found", NULL, "Not a valid Git endpoint\n");
		return;
	}

	/* 3. Verify optional HTTP Basic PAT credentials */
	char authed_user[AUTH_CRED_MAX_USER] = { 0 };
	if (auth_hdr[0]) {
		char buser[64] = { 0 };
		char bpass[AUTH_CRED_PAT_RAW_MAX] = { 0 };
		if (parse_basic_auth(auth_hdr, buser, sizeof(buser),
		                     bpass, sizeof(bpass)) != 0)
		{
			send_simple_http(cfd, 401, "Unauthorized",
			                 "WWW-Authenticate: Basic realm=\"tty.pt Git\"\r\n",
			                 "Invalid authorization header\n");
			return;
		}
		const char *expected_user = NULL;
		if (buser[0] && strcmp(buser, "x-access-token") != 0 &&
		    strcmp(buser, "git") != 0)
			expected_user = buser;

		uint32_t req_scope = need_write ? AUTH_SCOPE_GIT_WRITE
		                                : AUTH_SCOPE_GIT_READ;
		int vrc = auth_pat_verify(auth_dir, bpass, expected_user,
		                          req_scope, 0,
		                          authed_user, sizeof(authed_user));
		int has_read_only = 0;
		if (vrc != 0 && need_write) {
			/* Distinguish valid read-only token (403) from bad/revoked token (401) */
			if (auth_pat_verify(auth_dir, bpass, expected_user,
			                    AUTH_SCOPE_GIT_READ, 0, NULL, 0) == 0)
				has_read_only = 1;
		}
		auth_cred_wipe(bpass, sizeof(bpass));
		if (vrc != 0) {
			if (has_read_only) {
				send_simple_http(cfd, 403, "Forbidden", NULL,
				                 "Token lacks git:write scope\n");
			} else {
				send_simple_http(cfd, 401, "Unauthorized",
				                 "WWW-Authenticate: Basic realm=\"tty.pt Git\"\r\n",
				                 "Authentication failed\n");
			}
			return;
		}
	}

	/* 4. Enforce fail-closed repo ACL */
	forge_acl_rc_t acl = forge_repo_check_access(
	        git_root, org, repo, authed_user[0] ? authed_user : NULL,
	        need_write, NULL);
	if (acl == FORGE_ACL_NOT_FOUND) {
		send_simple_http(cfd, 404, "Not Found", NULL, "Repository not found\n");
		return;
	}
	if (acl == FORGE_ACL_UNAUTH) {
		send_simple_http(cfd, 401, "Unauthorized",
		                 "WWW-Authenticate: Basic realm=\"tty.pt Git\"\r\n",
		                 "Authentication required\n");
		return;
	}
	if (acl == FORGE_ACL_FORBIDDEN) {
		send_simple_http(cfd, 403, "Forbidden", NULL, "Permission denied\n");
		return;
	}

	/* 5. Exec git-http-backend with pipes for binary stdin/stdout */
	int in_pipe[2], out_pipe[2];
	if (pipe(in_pipe) != 0) {
		send_simple_http(cfd, 500, "Internal Server Error", NULL, "pipe failed\n");
		return;
	}
	if (pipe(out_pipe) != 0) {
		close(in_pipe[0]); close(in_pipe[1]);
		send_simple_http(cfd, 500, "Internal Server Error", NULL, "pipe failed\n");
		return;
	}

	pid_t pid = fork();
	if (pid < 0) {
		close(in_pipe[0]); close(in_pipe[1]);
		close(out_pipe[0]); close(out_pipe[1]);
		send_simple_http(cfd, 500, "Internal Server Error", NULL, "fork failed\n");
		return;
	}

	if (pid == 0) {
		dup2(in_pipe[0], STDIN_FILENO);
		dup2(out_pipe[1], STDOUT_FILENO);
		close(in_pipe[0]); close(in_pipe[1]);
		close(out_pipe[0]); close(out_pipe[1]);
		close(cfd);

		char e_root[PATH_MAX + 32];
		char e_path_info[FORGE_MAX_ORG + FORGE_MAX_REPO + FORGE_MAX_SUBPATH + 32];
		char e_method[32];
		char e_query[2080];
		char e_ctype[288];
		char e_clen[64];
		char e_ruser[AUTH_CRED_MAX_USER + 20];
		char e_guser[AUTH_CRED_MAX_USER + 20];
		char e_gproto[96];
		char e_soft[PATH_MAX + 32];
		char e_leak[512];
		char e_nomir[48];
		const char *env_soft = getenv("TTYPT_SOFTWARE_DIR");
		const char *env_leak = getenv("TTYPT_LEAK_REGEX");
		const char *env_nomir = getenv("TTYPT_DISABLE_MIRROR");

		snprintf(e_root, sizeof(e_root), "GIT_PROJECT_ROOT=%s", git_root);
		snprintf(e_path_info, sizeof(e_path_info), "PATH_INFO=/%s/%s.git/%s",
		         org, repo, subpath);
		snprintf(e_method, sizeof(e_method), "REQUEST_METHOD=%s", method);
		snprintf(e_query, sizeof(e_query), "QUERY_STRING=%s", query);
		snprintf(e_ctype, sizeof(e_ctype), "CONTENT_TYPE=%s", content_type);
		snprintf(e_clen, sizeof(e_clen), "CONTENT_LENGTH=%zu", content_length);
		snprintf(e_ruser, sizeof(e_ruser), "REMOTE_USER=%s",
		         authed_user[0] ? authed_user : "");
		snprintf(e_guser, sizeof(e_guser), "TTYPT_GIT_USER=%s",
		         authed_user[0] ? authed_user : "");
		snprintf(e_gproto, sizeof(e_gproto), "HTTP_GIT_PROTOCOL=%s", git_proto);
		if (env_soft && *env_soft)
			snprintf(e_soft, sizeof(e_soft), "TTYPT_SOFTWARE_DIR=%s", env_soft);
		if (env_leak && *env_leak)
			snprintf(e_leak, sizeof(e_leak), "TTYPT_LEAK_REGEX=%s", env_leak);
		if (env_nomir && *env_nomir)
			snprintf(e_nomir, sizeof(e_nomir), "TTYPT_DISABLE_MIRROR=%s", env_nomir);

		char *envp[20];
		size_t ei = 0;
		envp[ei++] = "PATH=/usr/local/bin:/usr/bin:/bin";
		envp[ei++] = "GIT_HTTP_EXPORT_ALL=1";
		envp[ei++] = e_root;
		envp[ei++] = e_path_info;
		envp[ei++] = e_method;
		envp[ei++] = e_query;
		if (content_type[0])
			envp[ei++] = e_ctype;
		if (content_length > 0 || strcmp(method, "POST") == 0)
			envp[ei++] = e_clen;
		if (authed_user[0]) {
			envp[ei++] = e_ruser;
			envp[ei++] = e_guser;
		}
		if (git_proto[0])
			envp[ei++] = e_gproto;
		if (env_soft && *env_soft)
			envp[ei++] = e_soft;
		if (env_leak && *env_leak)
			envp[ei++] = e_leak;
		if (env_nomir && *env_nomir)
			envp[ei++] = e_nomir;
		envp[ei] = NULL;

		char *argv_exec[2];
		argv_exec[0] = (char *)backend_bin;
		argv_exec[1] = NULL;
		execve(backend_bin, argv_exec, envp);
		_exit(127);
	}

	close(in_pipe[0]);
	close(out_pipe[1]);

	/* 6. Stream request body into git-http-backend stdin */
	size_t already = rlen - head_end;
	size_t sent = 0;
	if (already > 0 && content_length > 0) {
		size_t take = (already > content_length) ? content_length : already;
		if (write_all(in_pipe[1], reqbuf + head_end, take) == 0)
			sent += take;
	}
	uint8_t iobuf[16384];
	while (sent < content_length) {
		size_t want = content_length - sent;
		if (want > sizeof(iobuf))
			want = sizeof(iobuf);
		ssize_t n = read(cfd, iobuf, want);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (n == 0)
			break;
		if (write_all(in_pipe[1], iobuf, (size_t)n) != 0)
			break;
		sent += (size_t)n;
	}
	close(in_pipe[1]);

	/* 7. Read CGI headers from git-http-backend stdout and emit HTTP/1.1 */
	uint8_t cgibuf[MAX_CGI_HEAD + 1];
	size_t clen = 0;
	size_t cgi_body_off = 0;
	size_t delim_len = 0;

	while (clen < MAX_CGI_HEAD) {
		ssize_t n = read(out_pipe[0], cgibuf + clen, MAX_CGI_HEAD - clen);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (n == 0)
			break;
		clen += (size_t)n;
		for (size_t i = 0; i + 2 <= clen; i++) {
			if (i + 4 <= clen &&
			    cgibuf[i] == '\r' && cgibuf[i + 1] == '\n' &&
			    cgibuf[i + 2] == '\r' && cgibuf[i + 3] == '\n')
			{
				cgi_body_off = i + 4;
				delim_len = 4;
				break;
			}
			if (cgibuf[i] == '\n' && cgibuf[i + 1] == '\n') {
				cgi_body_off = i + 2;
				delim_len = 2;
				break;
			}
		}
		if (cgi_body_off)
			break;
	}

	if (!cgi_body_off) {
		close(out_pipe[0]);
		waitpid(pid, NULL, 0);
		send_simple_http(cfd, 500, "Internal Server Error", NULL,
		                 "git-http-backend returned invalid CGI headers\n");
		return;
	}

	char status_line[128] = "200 OK";
	char out_hdrs[MAX_CGI_HEAD + 256];
	size_t oh = 0;

	char cgi_head_str[MAX_CGI_HEAD + 1];
	size_t hdr_bytes = cgi_body_off - delim_len;
	memcpy(cgi_head_str, cgibuf, hdr_bytes);
	cgi_head_str[hdr_bytes] = '\0';

	char *p = cgi_head_str;
	while (*p) {
		char *nl = strchr(p, '\n');
		if (nl)
			*nl = '\0';
		size_t ll = strlen(p);
		if (ll > 0 && p[ll - 1] == '\r')
			p[--ll] = '\0';
		if (ll > 0) {
			if (strncasecmp(p, "Status:", 7) == 0) {
				const char *sv = p + 7;
				while (*sv == ' ' || *sv == '\t')
					sv++;
				snprintf(status_line, sizeof(status_line), "%s", sv);
			} else if (strncasecmp(p, "Connection:", 11) != 0) {
				int wn = snprintf(out_hdrs + oh, sizeof(out_hdrs) - oh,
				                  "%s\r\n", p);
				if (wn > 0 && oh + (size_t)wn < sizeof(out_hdrs))
					oh += (size_t)wn;
			}
		}
		if (!nl)
			break;
		p = nl + 1;
	}

	char resp_top[MAX_CGI_HEAD + 512];
	int rtop = snprintf(resp_top, sizeof(resp_top),
	                    "HTTP/1.1 %s\r\n%.*sConnection: close\r\n\r\n",
	                    status_line, (int)oh, out_hdrs);
	if (rtop > 0 && (size_t)rtop < sizeof(resp_top))
		(void)write_all(cfd, resp_top, (size_t)rtop);

	if (clen > cgi_body_off)
		(void)write_all(cfd, cgibuf + cgi_body_off, clen - cgi_body_off);

	for (;;) {
		ssize_t n = read(out_pipe[0], iobuf, sizeof(iobuf));
		if (n < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (n == 0)
			break;
		if (write_all(cfd, iobuf, (size_t)n) != 0)
			break;
	}
	close(out_pipe[0]);
	waitpid(pid, NULL, 0);
}

int
main(int argc, char **argv)
{
	const char *sock_path = NULL;
	int tcp_port = 0;
	const char *git_root = "var/git";
	const char *auth_dir = "var/auth";
	const char *backend_override = NULL;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-s") == 0 && i + 1 < argc)
			sock_path = argv[++i];
		else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc)
			tcp_port = atoi(argv[++i]);
		else if (strcmp(argv[i], "-g") == 0 && i + 1 < argc)
			git_root = argv[++i];
		else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc)
			auth_dir = argv[++i];
		else if (strcmp(argv[i], "-b") == 0 && i + 1 < argc)
			backend_override = argv[++i];
		else {
			fprintf(stderr, "Usage: %s [-s unix_sock | -p port] "
			                "[-g git_root] [-a auth_dir] [-b git-http-backend]\n",
			        argv[0]);
			return 2;
		}
	}

	if (!sock_path && tcp_port <= 0)
		sock_path = "var/forge/git.sock";

	const char *backend_bin = find_git_http_backend(backend_override);
	if (!backend_bin) {
		fprintf(stderr, "forge-git-worker: git-http-backend not found\n");
		return 1;
	}

	signal(SIGPIPE, SIG_IGN);
	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_term;
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_chld;
	sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
	sigaction(SIGCHLD, &sa, NULL);

	int lfd = -1;
	if (sock_path) {
		struct sockaddr_un un;
		if (strlen(sock_path) >= sizeof(un.sun_path)) {
			fprintf(stderr, "forge-git-worker: socket path too long\n");
			return 1;
		}
		unlink(sock_path);
		lfd = socket(AF_UNIX, SOCK_STREAM, 0);
		if (lfd < 0) {
			perror("socket");
			return 1;
		}
		memset(&un, 0, sizeof(un));
		un.sun_family = AF_UNIX;
		snprintf(un.sun_path, sizeof(un.sun_path), "%s", sock_path);
		if (bind(lfd, (struct sockaddr *)&un, sizeof(un)) != 0) {
			perror("bind");
			close(lfd);
			return 1;
		}
		chmod(sock_path, 0660);
	} else {
		lfd = socket(AF_INET, SOCK_STREAM, 0);
		if (lfd < 0) {
			perror("socket");
			return 1;
		}
		int one = 1;
		setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
		struct sockaddr_in sin;
		memset(&sin, 0, sizeof(sin));
		sin.sin_family = AF_INET;
		sin.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		sin.sin_port = htons((uint16_t)tcp_port);
		if (bind(lfd, (struct sockaddr *)&sin, sizeof(sin)) != 0) {
			perror("bind");
			close(lfd);
			return 1;
		}
	}

	if (listen(lfd, 64) != 0) {
		perror("listen");
		close(lfd);
		return 1;
	}

	while (!g_stop) {
		int cfd = accept(lfd, NULL, NULL);
		if (cfd < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		pid_t cpid = fork();
		if (cpid == 0) {
			close(lfd);
			handle_client(cfd, git_root, auth_dir, backend_bin);
			close(cfd);
			_exit(0);
		}
		close(cfd);
	}

	close(lfd);
	if (sock_path)
		unlink(sock_path);
	return 0;
}
