#ifndef MOD_AUTH_READ_HOOK_H
#define MOD_AUTH_READ_HOOK_H

/*
 * Optional XY read-entitlement hook dispatched by mods/auth when an item is
 * private and the authenticated user is not already granted access via owner,
 * per-user allowlist (<item_path>/users), or group (<item_path>/group / GID).
 *
 * Caller-only header: included exclusively by mods/auth/auth.c.
 * External entitlement provider modules implement:
 *   XY_IMPL(int, on_item_can_read, const char *, item_path, const char *, username)
 * and must NOT include this header.
 *
 * Return 1 to allow read access, 0 (or negative) to deny.
 */

#include <ttypt/xy-mod.h>

XY_DECL(int, on_item_can_read,
	const char *, item_path,
	const char *, username);

#endif /* MOD_AUTH_READ_HOOK_H */
