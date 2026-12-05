/*
 * mods/forge/forge.c — Self-hosted Git forge Axil module (Phase 1).
 *
 * Registers Smart HTTP Git reverse proxy for /git/ to the privilege-separated
 * forge-git-worker (default: AF_UNIX socket at var/forge/git.sock, override
 * via FORGE_GIT_SOCK or FORGE_GIT_HOST/FORGE_GIT_PORT).
 *
 * Local handlers registered under /git take precedence over axil_proxy_prefix
 * because axil dispatches local routes before prefix proxies — Phase 2/3 web
 * browsing routes plug in directly here without disturbing Git Smart HTTP.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ttypt/axil.h>
#include <ttypt/xy-mod.h>

static int
forge_index_handler(int fd, char *body)
{
	(void)body;
	axil_header_set(fd, "Content-Type", "text/html; charset=utf-8");
	axil_respond(
	        fd, 200,
	        "<!doctype html><html><head><meta charset=\"utf-8\">"
	        "<title>tty.pt Git</title></head><body>"
	        "<h1>tty.pt Git</h1>"
	        "<p>Clone public repositories over Smart HTTP at "
	        "<code>/git/&lt;org&gt;/&lt;repo&gt;.git</code> or over SSH at "
	        "<code>git@tty.pt:&lt;org&gt;/&lt;repo&gt;.git</code>.</p>"
	        "<p>Manage credentials: "
	        "<a href=\"/auth/keys\">SSH Keys</a> &middot; "
	        "<a href=\"/auth/tokens\">Access Tokens</a></p>"
	        "</body></html>\n");
	return 0;
}

void
xy_install(void)
{
	static char proxy_target[256];
	unsigned short proxy_port = 0;

	const char *tcp_host = getenv("FORGE_GIT_HOST");
	const char *tcp_port = getenv("FORGE_GIT_PORT");
	const char *sock_env = getenv("FORGE_GIT_SOCK");

	if (tcp_host && tcp_host[0] && tcp_port && atoi(tcp_port) > 0) {
		snprintf(proxy_target, sizeof(proxy_target), "%s", tcp_host);
		proxy_port = (unsigned short)atoi(tcp_port);
	} else {
		const char *sp = (sock_env && sock_env[0]) ? sock_env
		                                           : "var/forge/git.sock";
		if (strncmp(sp, "unix:", 5) == 0)
			snprintf(proxy_target, sizeof(proxy_target), "%s", sp);
		else
			snprintf(proxy_target, sizeof(proxy_target), "unix:%s", sp);
		proxy_port = 0;
	}

	axil_register_handler("GET:/git", forge_index_handler);
	axil_proxy_prefix("/git/", proxy_target, proxy_port);
}
