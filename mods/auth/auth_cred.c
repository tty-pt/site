#define _POSIX_C_SOURCE 200809L
#if defined(__OpenBSD__) || defined(__FreeBSD__)
#define _BSD_SOURCE 1
#elif defined(__NetBSD__)
#define _NETBSD_SOURCE 1
#elif defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#endif

#include "auth_cred.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* ------------------------------------------------------------------ */
/* Crypto & Constant-Time Primitives                                   */
/* ------------------------------------------------------------------ */

void
auth_cred_wipe(void *ptr, size_t len)
{
	volatile uint8_t *p = (volatile uint8_t *)ptr;
	while (len--)
		*p++ = 0;
}

int
auth_cred_ct_eq(const void *a, const void *b, size_t len)
{
	const uint8_t *pa = (const uint8_t *)a;
	const uint8_t *pb = (const uint8_t *)b;
	uint8_t diff = 0;
	for (size_t i = 0; i < len; i++)
		diff |= (uint8_t)(pa[i] ^ pb[i]);
	return diff == 0;
}

static int
cred_random_bytes(uint8_t *buf, size_t len)
{
#if defined(__OpenBSD__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__APPLE__)
	arc4random_buf(buf, len);
	return 0;
#else
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	size_t off = 0;
	while (off < len) {
		ssize_t n = read(fd, buf + off, len - off);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			close(fd);
			return -1;
		}
		if (n == 0) {
			close(fd);
			return -1;
		}
		off += (size_t)n;
	}
	close(fd);
	return 0;
#endif
}

static inline uint32_t
rotr32(uint32_t x, unsigned n)
{
	return (x >> n) | (x << (32u - n));
}

static void
sha256_compress(uint32_t st[8], const uint8_t blk[64])
{
	static const uint32_t k[64] = {
		0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
		0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
		0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
		0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
		0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
		0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
		0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
		0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
		0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
		0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
		0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
		0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
		0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
		0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
		0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
		0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
	};
	uint32_t w[64];

	for (size_t i = 0; i < 16u; i++) {
		w[i] = ((uint32_t)blk[i * 4u + 0u] << 24) |
		       ((uint32_t)blk[i * 4u + 1u] << 16) |
		       ((uint32_t)blk[i * 4u + 2u] <<  8) |
		       ((uint32_t)blk[i * 4u + 3u]);
	}
	for (size_t i = 16u; i < 64u; i++) {
		uint32_t s0 = rotr32(w[i - 15u], 7u) ^ rotr32(w[i - 15u], 18u) ^ (w[i - 15u] >> 3);
		uint32_t s1 = rotr32(w[i -  2u], 17u) ^ rotr32(w[i -  2u], 19u) ^ (w[i -  2u] >> 10);
		w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
	}

	uint32_t a = st[0], b = st[1], c = st[2], d = st[3];
	uint32_t e = st[4], f = st[5], g = st[6], h = st[7];
	for (size_t i = 0; i < 64u; i++) {
		uint32_t S1  = rotr32(e, 6u) ^ rotr32(e, 11u) ^ rotr32(e, 25u);
		uint32_t ch  = (e & f) ^ ((~e) & g);
		uint32_t t1  = h + S1 + ch + k[i] + w[i];
		uint32_t S0  = rotr32(a, 2u) ^ rotr32(a, 13u) ^ rotr32(a, 22u);
		uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
		uint32_t t2  = S0 + maj;

		h = g; g = f; f = e; e = d + t1;
		d = c; c = b; b = a; a = t1 + t2;
	}
	st[0] += a; st[1] += b; st[2] += c; st[3] += d;
	st[4] += e; st[5] += f; st[6] += g; st[7] += h;
	auth_cred_wipe(w, sizeof(w));
}

void
auth_cred_sha256(const uint8_t *data, size_t len, uint8_t out[32])
{
	uint32_t st[8] = {
		0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
		0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
	};
	size_t off = 0;
	uint8_t tail[64];

	while (len - off >= 64u) {
		sha256_compress(st, data + off);
		off += 64u;
	}
	memset(tail, 0, sizeof(tail));
	size_t rem = len - off;
	if (rem > 0u)
		memcpy(tail, data + off, rem);
	tail[rem] = 0x80u;
	if (rem >= 56u) {
		sha256_compress(st, tail);
		memset(tail, 0, sizeof(tail));
	}
	uint64_t bitlen = (uint64_t)len * 8ULL;
	for (size_t i = 0; i < 8u; i++)
		tail[63u - i] = (uint8_t)((bitlen >> (i * 8u)) & 0xffu);
	sha256_compress(st, tail);

	for (size_t i = 0; i < 8u; i++) {
		out[i * 4u + 0u] = (uint8_t)(st[i] >> 24);
		out[i * 4u + 1u] = (uint8_t)(st[i] >> 16);
		out[i * 4u + 2u] = (uint8_t)(st[i] >>  8);
		out[i * 4u + 3u] = (uint8_t)(st[i]);
	}
	auth_cred_wipe(tail, sizeof(tail));
	auth_cred_wipe(st, sizeof(st));
}

static int
b64_val(unsigned char c)
{
	if (c >= 'A' && c <= 'Z') return (int)(c - 'A');
	if (c >= 'a' && c <= 'z') return (int)(c - 'a') + 26;
	if (c >= '0' && c <= '9') return (int)(c - '0') + 52;
	if (c == '+') return 62;
	if (c == '/') return 63;
	return -1;
}

int
auth_cred_b64_decode(const char *in, uint8_t *out, size_t out_cap)
{
	if (!in || !*in || !out)
		return -1;
	size_t len = strlen(in);
	if (len % 4u != 0u)
		return -1;

	size_t o = 0;
	for (size_t i = 0; i < len; i += 4u) {
		unsigned char c0 = (unsigned char)in[i];
		unsigned char c1 = (unsigned char)in[i + 1u];
		unsigned char c2 = (unsigned char)in[i + 2u];
		unsigned char c3 = (unsigned char)in[i + 3u];
		int v0 = b64_val(c0);
		int v1 = b64_val(c1);
		if (v0 < 0 || v1 < 0)
			return -1;

		int pad = 0;
		int v2 = 0, v3 = 0;
		if (c2 == '=') {
			if (c3 != '=' || i + 4u != len)
				return -1;
			pad = 2;
		} else {
			v2 = b64_val(c2);
			if (v2 < 0)
				return -1;
			if (c3 == '=') {
				if (i + 4u != len)
					return -1;
				pad = 1;
			} else {
				v3 = b64_val(c3);
				if (v3 < 0)
					return -1;
			}
		}

		uint32_t triple = ((uint32_t)v0 << 18) | ((uint32_t)v1 << 12) |
		                  ((uint32_t)v2 << 6)  | (uint32_t)v3;
		if (o >= out_cap)
			return -1;
		out[o++] = (uint8_t)((triple >> 16) & 0xffu);
		if (pad < 2) {
			if (o >= out_cap)
				return -1;
			out[o++] = (uint8_t)((triple >> 8) & 0xffu);
		}
		if (pad == 0) {
			if (o >= out_cap)
				return -1;
			out[o++] = (uint8_t)(triple & 0xffu);
		}
	}
	return (int)o;
}

static void
b64_encode_32_unpadded(const uint8_t in[32], char out[44])
{
	static const char tbl[65] =
	    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	size_t i = 0, o = 0;
	while (i + 3u <= 32u) {
		uint32_t v = ((uint32_t)in[i] << 16) |
		             ((uint32_t)in[i + 1u] << 8) |
		             (uint32_t)in[i + 2u];
		out[o++] = tbl[(v >> 18) & 0x3fu];
		out[o++] = tbl[(v >> 12) & 0x3fu];
		out[o++] = tbl[(v >>  6) & 0x3fu];
		out[o++] = tbl[ v        & 0x3fu];
		i += 3u;
	}
	{
		uint32_t v = ((uint32_t)in[30] << 16) | ((uint32_t)in[31] << 8);
		out[o++] = tbl[(v >> 18) & 0x3fu];
		out[o++] = tbl[(v >> 12) & 0x3fu];
		out[o++] = tbl[(v >>  6) & 0x3fu];
	}
	out[o] = '\0';
}

static void
bytes_to_hex(const uint8_t *in, size_t len, char *out)
{
	static const char hex[] = "0123456789abcdef";
	for (size_t i = 0; i < len; i++) {
		out[i * 2u]      = hex[(in[i] >> 4) & 0x0fu];
		out[i * 2u + 1u] = hex[in[i] & 0x0fu];
	}
	out[len * 2u] = '\0';
}

static int
hex_to_bytes(const char *hex, uint8_t *out, size_t nbytes)
{
	if (!hex || strlen(hex) != nbytes * 2u)
		return -1;
	for (size_t i = 0; i < nbytes; i++) {
		unsigned char hi = (unsigned char)hex[i * 2u];
		unsigned char lo = (unsigned char)hex[i * 2u + 1u];
		int vh = (hi >= '0' && hi <= '9') ? (hi - '0') :
		         (hi >= 'a' && hi <= 'f') ? (hi - 'a' + 10) :
		         (hi >= 'A' && hi <= 'F') ? (hi - 'A' + 10) : -1;
		int vl = (lo >= '0' && lo <= '9') ? (lo - '0') :
		         (lo >= 'a' && lo <= 'f') ? (lo - 'a' + 10) :
		         (lo >= 'A' && lo <= 'F') ? (lo - 'A' + 10) : -1;
		if (vh < 0 || vl < 0)
			return -1;
		out[i] = (uint8_t)((vh << 4) | vl);
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* Validation & Filesystem Helpers                                     */
/* ------------------------------------------------------------------ */

int
auth_cred_valid_user(const char *user)
{
	if (!user || !user[0] || user[0] == '.' || user[0] == '-')
		return 0;
	size_t n = 0;
	for (const char *p = user; *p; p++, n++) {
		unsigned char c = (unsigned char)*p;
		if (n >= AUTH_CRED_MAX_USER - 1u)
			return 0;
		if (c == '.' && p[1] == '.')
			return 0;
		if (!(isalnum(c) || c == '_' || c == '-' || c == '.'))
			return 0;
	}
	return n > 0;
}

int
auth_cred_valid_id(const char *id)
{
	if (!id || !id[0])
		return 0;
	size_t n = 0;
	for (const char *p = id; *p; p++, n++) {
		unsigned char c = (unsigned char)*p;
		if (n >= AUTH_CRED_MAX_ID - 1u)
			return 0;
		if (!(isalnum(c) || c == '_' || c == '-'))
			return 0;
	}
	return n >= 4;
}

static void
sanitize_label(const char *in, char *out, size_t out_sz)
{
	if (!out || out_sz == 0)
		return;
	size_t o = 0;
	if (in) {
		while (*in && isspace((unsigned char)*in))
			in++;
		for (; *in && o + 1u < out_sz; in++) {
			unsigned char c = (unsigned char)*in;
			if (c == '\r' || c == '\n' || c == '\t')
				continue;
			if (c < 0x20u || c == 0x7fu)
				continue;
			out[o++] = (char)c;
		}
		while (o > 0 && isspace((unsigned char)out[o - 1u]))
			o--;
	}
	out[o] = '\0';
}

static int
cred_group_read(void)
{
	const char *env = getenv("TTYPT_AUTH_GROUP_READ");
	return (env && strcmp(env, "1") == 0);
}

static int
mkdir_0700(const char *path)
{
	mode_t mode = cred_group_read() ? 0750 : 0700;
	if (mkdir(path, mode) == 0) {
		(void)chmod(path, mode);
		return 0;
	}
	if (errno == EEXIST) {
		struct stat st;
		if (stat(path, &st) == 0 && S_ISDIR(st.st_mode))
			return 0;
	}
	return -1;
}

static int
ensure_user_dir(const char *auth_root, const char *subdir,
                const char *user, char *out_dir, size_t out_sz)
{
	char sub[PATH_MAX];
	if (!auth_root || !auth_root[0] || !auth_cred_valid_user(user))
		return -1;
	if (mkdir_0700(auth_root) != 0)
		return -1;
	int n = snprintf(sub, sizeof(sub), "%s/%s", auth_root, subdir);
	if (n <= 0 || (size_t)n >= sizeof(sub))
		return -1;
	if (mkdir_0700(sub) != 0)
		return -1;
	n = snprintf(out_dir, out_sz, "%s/%s", sub, user);
	if (n <= 0 || (size_t)n >= out_sz)
		return -1;
	if (mkdir_0700(out_dir) != 0)
		return -1;
	return 0;
}

static int
atomic_write_0600(const char *path, const char *content, size_t len)
{
	char tmp[PATH_MAX];
	mode_t mode = cred_group_read() ? 0640 : 0600;
	int n = snprintf(tmp, sizeof(tmp), "%s.tmp.%ld", path, (long)getpid());
	if (n <= 0 || (size_t)n >= sizeof(tmp))
		return -1;

	int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, mode);
	if (fd < 0)
		return -1;
	(void)fchmod(fd, mode);

	size_t off = 0;
	while (off < len) {
		ssize_t w = write(fd, content + off, len - off);
		if (w < 0) {
			if (errno == EINTR)
				continue;
			close(fd);
			unlink(tmp);
			return -1;
		}
		off += (size_t)w;
	}
	if (fsync(fd) != 0) {
		close(fd);
		unlink(tmp);
		return -1;
	}
	close(fd);
	if (rename(tmp, path) != 0) {
		unlink(tmp);
		return -1;
	}
	return 0;
}

void
auth_cred_format_scopes(uint32_t scopes, char *out, size_t out_sz)
{
	if (!out || out_sz == 0)
		return;
	out[0] = '\0';
	size_t pos = 0;
	struct { uint32_t bit; const char *name; } map[] = {
		{ AUTH_SCOPE_GIT_READ,  "git:read" },
		{ AUTH_SCOPE_GIT_WRITE, "git:write" },
		{ AUTH_SCOPE_ADMIN,     "admin" },
	};
	for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
		if (!(scopes & map[i].bit))
			continue;
		int n = snprintf(out + pos, out_sz - pos, "%s%s",
		                 pos ? "," : "", map[i].name);
		if (n <= 0 || pos + (size_t)n >= out_sz)
			break;
		pos += (size_t)n;
	}
	if (pos == 0)
		snprintf(out, out_sz, "none");
}

/* ------------------------------------------------------------------ */
/* SSH Public Keys                                                     */
/* ------------------------------------------------------------------ */

static int
is_allowed_ssh_key_type(const char *t)
{
	return strcmp(t, "ssh-ed25519") == 0 ||
	       strcmp(t, "sk-ssh-ed25519@openssh.com") == 0 ||
	       strcmp(t, "ecdsa-sha2-nistp256") == 0 ||
	       strcmp(t, "ecdsa-sha2-nistp384") == 0 ||
	       strcmp(t, "ecdsa-sha2-nistp521") == 0 ||
	       strcmp(t, "sk-ecdsa-sha2-nistp256@openssh.com") == 0 ||
	       strcmp(t, "ssh-rsa") == 0;
}

static int
parse_ssh_key_line(const char *raw, char *out_type, size_t type_sz,
                   char *out_blob, size_t blob_sz,
                   char *out_comment, size_t comment_sz,
                   char *out_fpr, size_t fpr_sz)
{
	if (!raw)
		return -1;
	/* Reject multiline or control characters (prevents authorized_keys injection) */
	for (const char *p = raw; *p; p++) {
		unsigned char c = (unsigned char)*p;
		if (c == '\r' || c == '\n') {
			/* Allow trailing whitespace/newlines only */
			const char *q = p;
			while (*q == '\r' || *q == '\n' || *q == ' ' || *q == '\t')
				q++;
			if (*q != '\0')
				return -1;
			break;
		}
		if (c < 0x20u && c != '\t')
			return -1;
	}

	const char *p = raw;
	while (*p == ' ' || *p == '\t')
		p++;

	/* Field 1: key type */
	const char *t_start = p;
	while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n')
		p++;
	size_t t_len = (size_t)(p - t_start);
	if (t_len == 0 || t_len >= type_sz)
		return -1;
	memcpy(out_type, t_start, t_len);
	out_type[t_len] = '\0';
	if (!is_allowed_ssh_key_type(out_type))
		return -1;

	while (*p == ' ' || *p == '\t')
		p++;

	/* Field 2: base64 blob */
	const char *b_start = p;
	while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n')
		p++;
	size_t b_len = (size_t)(p - b_start);
	if (b_len < 16 || b_len >= blob_sz)
		return -1;
	memcpy(out_blob, b_start, b_len);
	out_blob[b_len] = '\0';

	/* Decode base64 and verify wire-format type prefix matches out_type */
	uint8_t decoded[AUTH_CRED_MAX_KEY_BLOB];
	int dec_len = auth_cred_b64_decode(out_blob, decoded, sizeof(decoded));
	if (dec_len < 8)
		return -1;
	uint32_t wire_tlen = ((uint32_t)decoded[0] << 24) |
	                     ((uint32_t)decoded[1] << 16) |
	                     ((uint32_t)decoded[2] <<  8) |
	                     ((uint32_t)decoded[3]);
	if (wire_tlen != (uint32_t)t_len || (size_t)dec_len < 4u + (size_t)wire_tlen)
		return -1;
	if (memcmp(decoded + 4, out_type, t_len) != 0)
		return -1;

	/* OpenSSH SHA256:<unpadded-b64> fingerprint of decoded key blob */
	uint8_t digest[32];
	char b64_fpr[44];
	auth_cred_sha256(decoded, (size_t)dec_len, digest);
	b64_encode_32_unpadded(digest, b64_fpr);
	snprintf(out_fpr, fpr_sz, "SHA256:%s", b64_fpr);

	/* Optional field 3: comment */
	while (*p == ' ' || *p == '\t')
		p++;
	sanitize_label(p, out_comment, comment_sz);
	return 0;
}

static int
read_ssh_key_file(const char *path, auth_ssh_key_t *out)
{
	FILE *fp = fopen(path, "r");
	if (!fp)
		return -1;
	memset(out, 0, sizeof(*out));
	char line[1024];
	while (fgets(line, sizeof(line), fp)) {
		size_t n = strlen(line);
		while (n > 0 && (line[n - 1u] == '\n' || line[n - 1u] == '\r'))
			line[--n] = '\0';
		char *eq = strchr(line, '=');
		if (!eq)
			continue;
		*eq++ = '\0';
		if (strcmp(line, "id") == 0)
			snprintf(out->id, sizeof(out->id), "%s", eq);
		else if (strcmp(line, "username") == 0)
			snprintf(out->username, sizeof(out->username), "%s", eq);
		else if (strcmp(line, "label") == 0)
			snprintf(out->label, sizeof(out->label), "%s", eq);
		else if (strcmp(line, "key_type") == 0)
			snprintf(out->key_type, sizeof(out->key_type), "%s", eq);
		else if (strcmp(line, "pubkey_b64") == 0)
			snprintf(out->pubkey_b64, sizeof(out->pubkey_b64), "%s", eq);
		else if (strcmp(line, "fingerprint") == 0)
			snprintf(out->fingerprint, sizeof(out->fingerprint), "%s", eq);
		else if (strcmp(line, "created_at") == 0)
			out->created_at = strtoll(eq, NULL, 10);
	}
	fclose(fp);
	if (!auth_cred_valid_id(out->id) || !auth_cred_valid_user(out->username) ||
	    !is_allowed_ssh_key_type(out->key_type) || !out->pubkey_b64[0])
		return -1;
	return 0;
}

int
auth_ssh_key_add(const char *auth_root, const char *user,
                 const char *label, const char *raw_key_line,
                 auth_ssh_key_t *out_key)
{
	char udir[PATH_MAX];
	if (ensure_user_dir(auth_root, "keys", user, udir, sizeof(udir)) != 0)
		return -1;

	auth_ssh_key_t rec;
	memset(&rec, 0, sizeof(rec));
	char comment[AUTH_CRED_MAX_LABEL] = { 0 };
	if (parse_ssh_key_line(raw_key_line,
	                       rec.key_type, sizeof(rec.key_type),
	                       rec.pubkey_b64, sizeof(rec.pubkey_b64),
	                       comment, sizeof(comment),
	                       rec.fingerprint, sizeof(rec.fingerprint)) != 0)
		return -1;

	/* Reject duplicate public key across ALL users so sshd lookup is unambiguous */
	char existing_user[AUTH_CRED_MAX_USER];
	if (auth_ssh_key_lookup_by_blob(auth_root, rec.key_type, rec.pubkey_b64,
	                                existing_user, sizeof(existing_user)) == 0)
		return -2; /* duplicate key */

	uint8_t rnd[8];
	if (cred_random_bytes(rnd, sizeof(rnd)) != 0)
		return -1;
	char rnd_hex[17];
	bytes_to_hex(rnd, sizeof(rnd), rnd_hex);
	snprintf(rec.id, sizeof(rec.id), "key_%s", rnd_hex);
	snprintf(rec.username, sizeof(rec.username), "%s", user);

	sanitize_label(label, rec.label, sizeof(rec.label));
	if (!rec.label[0])
		snprintf(rec.label, sizeof(rec.label), "%s",
		         comment[0] ? comment : rec.key_type);
	rec.created_at = (int64_t)time(NULL);

	char body[2048];
	int blen = snprintf(body, sizeof(body),
	                    "id=%s\nusername=%s\nlabel=%s\nkey_type=%s\n"
	                    "pubkey_b64=%s\nfingerprint=%s\ncreated_at=%" PRId64 "\n",
	                    rec.id, rec.username, rec.label, rec.key_type,
	                    rec.pubkey_b64, rec.fingerprint, rec.created_at);
	if (blen <= 0 || (size_t)blen >= sizeof(body))
		return -1;

	char fpath[PATH_MAX];
	int pn = snprintf(fpath, sizeof(fpath), "%s/%s.key", udir, rec.id);
	if (pn <= 0 || (size_t)pn >= sizeof(fpath))
		return -1;
	if (atomic_write_0600(fpath, body, (size_t)blen) != 0)
		return -1;

	if (out_key)
		*out_key = rec;
	return 0;
}

static int
ssh_key_cmp_desc(const void *a, const void *b)
{
	const auth_ssh_key_t *ka = (const auth_ssh_key_t *)a;
	const auth_ssh_key_t *kb = (const auth_ssh_key_t *)b;
	if (kb->created_at != ka->created_at)
		return (kb->created_at > ka->created_at) ? 1 : -1;
	return strcmp(ka->id, kb->id);
}

int
auth_ssh_key_list(const char *auth_root, const char *user,
                  auth_ssh_key_t *out, size_t max_out)
{
	if (!auth_root || !auth_cred_valid_user(user) || !out || max_out == 0)
		return -1;
	char udir[PATH_MAX];
	int n = snprintf(udir, sizeof(udir), "%s/keys/%s", auth_root, user);
	if (n <= 0 || (size_t)n >= sizeof(udir))
		return -1;

	DIR *d = opendir(udir);
	if (!d)
		return (errno == ENOENT) ? 0 : -1;

	size_t count = 0;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL && count < max_out) {
		size_t namelen = strlen(ent->d_name);
		if (namelen < 5 || strcmp(ent->d_name + namelen - 4, ".key") != 0)
			continue;
		char fpath[PATH_MAX];
		int pn = snprintf(fpath, sizeof(fpath), "%s/%s", udir, ent->d_name);
		if (pn <= 0 || (size_t)pn >= sizeof(fpath))
			continue;
		if (read_ssh_key_file(fpath, &out[count]) == 0 &&
		    strcmp(out[count].username, user) == 0)
			count++;
	}
	closedir(d);
	if (count > 1)
		qsort(out, count, sizeof(out[0]), ssh_key_cmp_desc);
	return (int)count;
}

int
auth_ssh_key_del(const char *auth_root, const char *user, const char *id)
{
	if (!auth_root || !auth_cred_valid_user(user) || !auth_cred_valid_id(id))
		return -1;
	char fpath[PATH_MAX];
	int n = snprintf(fpath, sizeof(fpath), "%s/keys/%s/%s.key", auth_root, user, id);
	if (n <= 0 || (size_t)n >= sizeof(fpath))
		return -1;
	return unlink(fpath) == 0 ? 0 : -1;
}

int
auth_ssh_key_lookup_by_blob(const char *auth_root, const char *key_type,
                            const char *pubkey_b64,
                            char *out_user, size_t out_user_sz)
{
	if (!auth_root || !key_type || !pubkey_b64 || !is_allowed_ssh_key_type(key_type))
		return -1;
	char kdir[PATH_MAX];
	int n = snprintf(kdir, sizeof(kdir), "%s/keys", auth_root);
	if (n <= 0 || (size_t)n >= sizeof(kdir))
		return -1;

	DIR *root_d = opendir(kdir);
	if (!root_d)
		return -1;

	int found = -1;
	struct dirent *uent;
	while (found != 0 && (uent = readdir(root_d)) != NULL) {
		if (!auth_cred_valid_user(uent->d_name))
			continue;
		char udir[PATH_MAX];
		int un = snprintf(udir, sizeof(udir), "%s/%s", kdir, uent->d_name);
		if (un <= 0 || (size_t)un >= sizeof(udir))
			continue;
		DIR *ud = opendir(udir);
		if (!ud)
			continue;
		struct dirent *kent;
		while ((kent = readdir(ud)) != NULL) {
			size_t nl = strlen(kent->d_name);
			if (nl < 5 || strcmp(kent->d_name + nl - 4, ".key") != 0)
				continue;
			char fpath[PATH_MAX];
			int fn = snprintf(fpath, sizeof(fpath), "%s/%s", udir, kent->d_name);
			if (fn <= 0 || (size_t)fn >= sizeof(fpath))
				continue;
			auth_ssh_key_t rec;
			if (read_ssh_key_file(fpath, &rec) == 0 &&
			    strcmp(rec.username, uent->d_name) == 0 &&
			    strcmp(rec.key_type, key_type) == 0 &&
			    strcmp(rec.pubkey_b64, pubkey_b64) == 0)
			{
				if (out_user && out_user_sz > 0)
					snprintf(out_user, out_user_sz, "%s", rec.username);
				found = 0;
				break;
			}
		}
		closedir(ud);
	}
	closedir(root_d);
	return found;
}

/* ------------------------------------------------------------------ */
/* Personal Access Tokens (PATs)                                       */
/* ------------------------------------------------------------------ */

static int
write_pat_file(const char *fpath, const auth_pat_t *rec)
{
	char sha_hex[65];
	bytes_to_hex(rec->token_sha256, 32, sha_hex);

	char body[512];
	int blen = snprintf(body, sizeof(body),
	                    "id=%s\nusername=%s\nlabel=%s\ntoken_sha256=%s\n"
	                    "scopes=%u\ncreated_at=%" PRId64 "\n"
	                    "expires_at=%" PRId64 "\nrevoked=%u\n",
	                    rec->id, rec->username, rec->label, sha_hex,
	                    rec->scopes, rec->created_at, rec->expires_at,
	                    (unsigned)rec->revoked);
	auth_cred_wipe(sha_hex, sizeof(sha_hex));
	if (blen <= 0 || (size_t)blen >= sizeof(body))
		return -1;
	int rc = atomic_write_0600(fpath, body, (size_t)blen);
	auth_cred_wipe(body, sizeof(body));
	return rc;
}

static int
read_pat_file(const char *fpath, auth_pat_t *out)
{
	FILE *fp = fopen(fpath, "r");
	if (!fp)
		return -1;
	memset(out, 0, sizeof(*out));
	int has_hash = 0;
	char line[512];
	while (fgets(line, sizeof(line), fp)) {
		size_t n = strlen(line);
		while (n > 0 && (line[n - 1u] == '\n' || line[n - 1u] == '\r'))
			line[--n] = '\0';
		char *eq = strchr(line, '=');
		if (!eq)
			continue;
		*eq++ = '\0';
		if (strcmp(line, "id") == 0)
			snprintf(out->id, sizeof(out->id), "%s", eq);
		else if (strcmp(line, "username") == 0)
			snprintf(out->username, sizeof(out->username), "%s", eq);
		else if (strcmp(line, "label") == 0)
			snprintf(out->label, sizeof(out->label), "%s", eq);
		else if (strcmp(line, "token_sha256") == 0)
			has_hash = (hex_to_bytes(eq, out->token_sha256, 32) == 0);
		else if (strcmp(line, "scopes") == 0)
			out->scopes = (uint32_t)strtoul(eq, NULL, 10);
		else if (strcmp(line, "created_at") == 0)
			out->created_at = strtoll(eq, NULL, 10);
		else if (strcmp(line, "expires_at") == 0)
			out->expires_at = strtoll(eq, NULL, 10);
		else if (strcmp(line, "revoked") == 0)
			out->revoked = (uint8_t)(strtoul(eq, NULL, 10) != 0);
	}
	fclose(fp);
	if (!has_hash || !auth_cred_valid_id(out->id) || !auth_cred_valid_user(out->username))
		return -1;
	return 0;
}

int
auth_pat_create(const char *auth_root, const char *user,
                const char *label, uint32_t scopes, int64_t ttl_sec,
                char *out_plaintext, size_t out_plaintext_sz,
                auth_pat_t *out_meta)
{
	if (!out_plaintext || out_plaintext_sz < 60)
		return -1;
	scopes &= AUTH_SCOPE_ALL;
	if (scopes == 0)
		return -1;

	char udir[PATH_MAX];
	if (ensure_user_dir(auth_root, "tokens", user, udir, sizeof(udir)) != 0)
		return -1;

	uint8_t id_rnd[8];
	uint8_t tok_rnd[24]; /* 192 bits of entropy -> 48 hex chars */
	if (cred_random_bytes(id_rnd, sizeof(id_rnd)) != 0 ||
	    cred_random_bytes(tok_rnd, sizeof(tok_rnd)) != 0)
	{
		auth_cred_wipe(tok_rnd, sizeof(tok_rnd));
		return -1;
	}

	char id_hex[17];
	char tok_hex[49];
	bytes_to_hex(id_rnd, sizeof(id_rnd), id_hex);
	bytes_to_hex(tok_rnd, sizeof(tok_rnd), tok_hex);
	auth_cred_wipe(tok_rnd, sizeof(tok_rnd));

	int tn = snprintf(out_plaintext, out_plaintext_sz, "%s%s",
	                  AUTH_CRED_PAT_PREFIX, tok_hex);
	auth_cred_wipe(tok_hex, sizeof(tok_hex));
	if (tn <= 0 || (size_t)tn >= out_plaintext_sz)
		return -1;

	auth_pat_t rec;
	memset(&rec, 0, sizeof(rec));
	snprintf(rec.id, sizeof(rec.id), "pat_%s", id_hex);
	snprintf(rec.username, sizeof(rec.username), "%s", user);
	sanitize_label(label, rec.label, sizeof(rec.label));
	if (!rec.label[0])
		snprintf(rec.label, sizeof(rec.label), "Git token");
	auth_cred_sha256((const uint8_t *)out_plaintext, (size_t)tn, rec.token_sha256);
	rec.scopes = scopes;
	rec.created_at = (int64_t)time(NULL);
	rec.expires_at = (ttl_sec > 0) ? (rec.created_at + ttl_sec) : 0;
	rec.revoked = 0;

	char fpath[PATH_MAX];
	int pn = snprintf(fpath, sizeof(fpath), "%s/%s.pat", udir, rec.id);
	if (pn <= 0 || (size_t)pn >= sizeof(fpath)) {
		auth_cred_wipe(out_plaintext, out_plaintext_sz);
		return -1;
	}
	if (write_pat_file(fpath, &rec) != 0) {
		auth_cred_wipe(out_plaintext, out_plaintext_sz);
		return -1;
	}

	if (out_meta)
		*out_meta = rec;
	return 0;
}

static int
pat_cmp_desc(const void *a, const void *b)
{
	const auth_pat_t *pa = (const auth_pat_t *)a;
	const auth_pat_t *pb = (const auth_pat_t *)b;
	if (pb->created_at != pa->created_at)
		return (pb->created_at > pa->created_at) ? 1 : -1;
	return strcmp(pa->id, pb->id);
}

int
auth_pat_list(const char *auth_root, const char *user,
              auth_pat_t *out, size_t max_out)
{
	if (!auth_root || !auth_cred_valid_user(user) || !out || max_out == 0)
		return -1;
	char udir[PATH_MAX];
	int n = snprintf(udir, sizeof(udir), "%s/tokens/%s", auth_root, user);
	if (n <= 0 || (size_t)n >= sizeof(udir))
		return -1;

	DIR *d = opendir(udir);
	if (!d)
		return (errno == ENOENT) ? 0 : -1;

	size_t count = 0;
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL && count < max_out) {
		size_t nl = strlen(ent->d_name);
		if (nl < 5 || strcmp(ent->d_name + nl - 4, ".pat") != 0)
			continue;
		char fpath[PATH_MAX];
		int pn = snprintf(fpath, sizeof(fpath), "%s/%s", udir, ent->d_name);
		if (pn <= 0 || (size_t)pn >= sizeof(fpath))
			continue;
		if (read_pat_file(fpath, &out[count]) == 0 &&
		    strcmp(out[count].username, user) == 0)
			count++;
	}
	closedir(d);
	if (count > 1)
		qsort(out, count, sizeof(out[0]), pat_cmp_desc);
	return (int)count;
}

int
auth_pat_revoke(const char *auth_root, const char *user, const char *id)
{
	if (!auth_root || !auth_cred_valid_user(user) || !auth_cred_valid_id(id))
		return -1;
	char fpath[PATH_MAX];
	int n = snprintf(fpath, sizeof(fpath), "%s/tokens/%s/%s.pat", auth_root, user, id);
	if (n <= 0 || (size_t)n >= sizeof(fpath))
		return -1;
	auth_pat_t rec;
	if (read_pat_file(fpath, &rec) != 0 || strcmp(rec.username, user) != 0)
		return -1;
	rec.revoked = 1;
	return write_pat_file(fpath, &rec);
}

static int
verify_pat_in_user_dir(const char *tdir, const char *user,
                       const uint8_t want_sha[32], uint32_t required_scopes,
                       int64_t now_sec, char *out_user, size_t out_user_sz)
{
	char udir[PATH_MAX];
	int un = snprintf(udir, sizeof(udir), "%s/%s", tdir, user);
	if (un <= 0 || (size_t)un >= sizeof(udir))
		return -1;
	DIR *ud = opendir(udir);
	if (!ud)
		return -1;

	int matched = -1;
	struct dirent *ent;
	while ((ent = readdir(ud)) != NULL) {
		size_t nl = strlen(ent->d_name);
		if (nl < 5 || strcmp(ent->d_name + nl - 4, ".pat") != 0)
			continue;
		char fpath[PATH_MAX];
		int fn = snprintf(fpath, sizeof(fpath), "%s/%s", udir, ent->d_name);
		if (fn <= 0 || (size_t)fn >= sizeof(fpath))
			continue;
		auth_pat_t rec;
		if (read_pat_file(fpath, &rec) != 0)
			continue;
		if (strcmp(rec.username, user) != 0)
			continue;
		if (!auth_cred_ct_eq(rec.token_sha256, want_sha, 32))
			continue;
		if (rec.revoked) {
			auth_cred_wipe(&rec, sizeof(rec));
			break;
		}
		if (rec.expires_at > 0 && now_sec >= rec.expires_at) {
			auth_cred_wipe(&rec, sizeof(rec));
			break;
		}
		if ((rec.scopes & required_scopes) != required_scopes) {
			auth_cred_wipe(&rec, sizeof(rec));
			break;
		}
		if (out_user && out_user_sz > 0)
			snprintf(out_user, out_user_sz, "%s", rec.username);
		auth_cred_wipe(&rec, sizeof(rec));
		matched = 0;
		break;
	}
	closedir(ud);
	return matched;
}

int
auth_pat_verify(const char *auth_root, const char *raw_token,
                const char *expected_user, uint32_t required_scopes,
                int64_t now_sec, char *out_user, size_t out_user_sz)
{
	if (!auth_root || !raw_token)
		return -1;
	size_t plen = strlen(AUTH_CRED_PAT_PREFIX);
	size_t tlen = strlen(raw_token);
	if (tlen < plen + 16u || tlen >= AUTH_CRED_PAT_RAW_MAX)
		return -1;
	if (strncmp(raw_token, AUTH_CRED_PAT_PREFIX, plen) != 0)
		return -1;

	if (now_sec == 0)
		now_sec = (int64_t)time(NULL);

	uint8_t want_sha[32];
	auth_cred_sha256((const uint8_t *)raw_token, tlen, want_sha);

	char tdir[PATH_MAX];
	int n = snprintf(tdir, sizeof(tdir), "%s/tokens", auth_root);
	if (n <= 0 || (size_t)n >= sizeof(tdir)) {
		auth_cred_wipe(want_sha, sizeof(want_sha));
		return -1;
	}

	int rc = -1;
	if (expected_user && expected_user[0]) {
		if (auth_cred_valid_user(expected_user))
			rc = verify_pat_in_user_dir(tdir, expected_user, want_sha,
			                            required_scopes, now_sec,
			                            out_user, out_user_sz);
	} else {
		DIR *root_d = opendir(tdir);
		if (root_d) {
			struct dirent *uent;
			while (rc != 0 && (uent = readdir(root_d)) != NULL) {
				if (!auth_cred_valid_user(uent->d_name))
					continue;
				rc = verify_pat_in_user_dir(tdir, uent->d_name, want_sha,
				                            required_scopes, now_sec,
				                            out_user, out_user_sz);
			}
			closedir(root_d);
		}
	}

	auth_cred_wipe(want_sha, sizeof(want_sha));
	return rc;
}
