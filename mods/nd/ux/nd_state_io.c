#include "nd_ui_internal.h"
#include <ttypt/axil-ws.h>
#include <ttypt/iso_json.h>

void nd_state_serialize(const nd_client_state_t *st, char *buf, size_t cap)
{
	if (!st || !buf || cap == 0)
		return;

	char map_hex[ND_MAP_HEX_CAP];
	map_hex[0] = '\0';
	static const char hex_chars[] = "0123456789abcdef";
	if (st->map_data.width > 0) {
		const uint8_t *raw = (const uint8_t *)&st->map_data;
		for (size_t i = 0; i < sizeof(nd_map_data_t); i++) {
			map_hex[i * 2]     = hex_chars[(raw[i] >> 4) & 0x0F];
			map_hex[i * 2 + 1] = hex_chars[raw[i] & 0x0F];
		}
		map_hex[sizeof(nd_map_data_t) * 2] = '\0';
	}

	iso_json_w_t w;
	iso_json_w_init(&w, buf, cap);
	w.html_safe = 1;
	iso_json_obj_begin(&w);
	iso_json_kv_int(&w, "me", (int64_t)st->me);
	iso_json_kv_int(&w, "auth_failed", st->auth_failed);
	iso_json_kv_str(&w, "user", st->user);
	iso_json_kv_str(&w, "map_buf", st->map_buf);
	iso_json_kv_str(&w, "map_hex", map_hex);
	iso_json_kv_str(&w, "active_modal", st->active_modal);
	iso_json_kv_int(&w, "selected_item_ref", (int64_t)st->selected_item_ref);
	iso_json_kv_int(&w, "target_ref", (int64_t)st->target_ref);
	iso_json_kv_str(&w, "preferred_driver", st->preferred_driver);
	iso_json_kv_str(&w, "preferred_map_driver",
		st->preferred_map_driver[0] ? st->preferred_map_driver : "ascii-bud");
	iso_json_kv_int(&w, "layout_mode", (int64_t)st->layout_mode);
	iso_json_kv_int(&w, "pres_flags", (int64_t)st->pres_flags);
	iso_json_kv_int(&w, "tod", (int64_t)st->tod);

	iso_json_key(&w, "room");
	iso_json_obj_begin(&w);
	iso_json_kv_int(&w, "ref", (int64_t)st->room.ref);
	iso_json_kv_str(&w, "name", st->room.name);
	iso_json_kv_str(&w, "desc", st->room.desc);
	iso_json_kv_int(&w, "exits", (int64_t)st->room.exits);
	iso_json_obj_end(&w);

	iso_json_kv_int(&w, "room_ref", (int64_t)st->room.ref);
	iso_json_kv_str(&w, "room_name", st->room.name);
	iso_json_kv_str(&w, "room_desc", st->room.desc);
	iso_json_kv_int(&w, "room_exits", (int64_t)st->room.exits);
	iso_json_kv_str(&w, "room_art", st->room.art);

	iso_json_key(&w, "gauges");
	iso_json_arr_begin(&w);
	for (size_t i = 0; i < ND_MAX_GAUGES && !w.err; i++) {
		if (!st->gauges[i].name[0])
			continue;
		iso_json_obj_begin(&w);
		iso_json_kv_str(&w, "n", st->gauges[i].name);
		iso_json_kv_int(&w, "val", (int64_t)st->gauges[i].bar.val);
		iso_json_kv_int(&w, "max", (int64_t)st->gauges[i].bar.max);
		iso_json_obj_end(&w);
	}
	iso_json_arr_end(&w);

	iso_json_key(&w, "entities");
	iso_json_arr_begin(&w);
	for (size_t i = 0; i < st->entity_count && !w.err; i++) {
		const nd_entity_desc_t *e = &st->entities[i];
		char ch_s[2] = { e->ch ? e->ch : '?', '\0' };
		iso_json_obj_begin(&w);
		iso_json_kv_int(&w, "ref", (int64_t)e->ref);
		iso_json_kv_str(&w, "name", e->name);
		iso_json_kv_str(&w, "ch", ch_s);
		iso_json_kv_int(&w, "fg", (int64_t)e->fg);
		iso_json_kv_int(&w, "loc", (int64_t)e->location);
		iso_json_kv_int(&w, "type", (int64_t)e->type);
		iso_json_kv_int(&w, "flags", (int64_t)e->flags);
		iso_json_kv_int(&w, "actions", (int64_t)e->actions);
		iso_json_kv_str(&w, "art", e->art);
		iso_json_obj_end(&w);
	}
	iso_json_arr_end(&w);

	iso_json_key(&w, "actions");
	iso_json_arr_begin(&w);
	for (size_t i = 0; i < st->action_count && !w.err; i++) {
		const nd_action_desc_t *a = &st->actions[i];
		iso_json_obj_begin(&w);
		iso_json_kv_int(&w, "id", (int64_t)a->id);
		iso_json_kv_str(&w, "label", a->label);
		iso_json_kv_str(&w, "icon", a->icon);
		iso_json_obj_end(&w);
	}
	iso_json_arr_end(&w);

	/* Allow tenant modules to contribute state slices */
	char slice_buf[1024] = {0};
	nd_ui_glue_state_serialize(st, slice_buf, sizeof(slice_buf));
	size_t slen = strlen(slice_buf);
	if (slen > 0) {
		iso_json_key(&w, "slices");
		iso_json_obj_begin(&w);
		iso_json_raw(&w, slice_buf, slen);
		iso_json_obj_end(&w);
	}

	iso_json_obj_end(&w);
}

static void parse_entity_elem(const char *elem, size_t elen, void *user)
{
	nd_client_state_t *st = (nd_client_state_t *)user;
	if (st->entity_count >= ND_MAX_ENTITIES)
		return;
	nd_entity_desc_t *e = &st->entities[st->entity_count];
	memset(e, 0, sizeof(*e));
	e->ref = (uint32_t)bud_json_int_len(elem, elen, "ref", 0);
	bud_json_str_len(elem, elen, "name", e->name, sizeof(e->name));
	char ch_s[8] = {0};
	bud_json_str_len(elem, elen, "ch", ch_s, sizeof(ch_s));
	e->ch = ch_s[0];
	e->fg = (uint16_t)bud_json_int_len(elem, elen, "fg", 0);
	e->location = (uint32_t)bud_json_int_len(elem, elen, "loc", 0);
	e->type = (uint32_t)bud_json_int_len(elem, elen, "type", 0);
	e->flags = (uint16_t)bud_json_int_len(elem, elen, "flags", 0);
	e->actions = (uint32_t)bud_json_int_len(elem, elen, "actions", 0);
	bud_json_str_len(elem, elen, "art", e->art, sizeof(e->art));
	st->entity_count++;
}

void parse_json_entities(const char *json, nd_client_state_t *st)
{
	if (!json || !st)
		return;
	st->entity_count = 0;
	bud_json_array_for_each_key_len(json, strlen(json), "entities",
		parse_entity_elem, st);
}

static void parse_action_elem(const char *elem, size_t elen, void *user)
{
	nd_client_state_t *st = (nd_client_state_t *)user;
	if (st->action_count >= ND_MAX_ACTIONS)
		return;
	nd_action_desc_t *a = &st->actions[st->action_count];
	memset(a, 0, sizeof(*a));
	a->id = (uint32_t)bud_json_int_len(elem, elen, "id", 0);
	bud_json_str_len(elem, elen, "label", a->label, sizeof(a->label));
	bud_json_str_len(elem, elen, "icon", a->icon, sizeof(a->icon));
	st->action_count++;
}

void parse_json_actions(const char *json, nd_client_state_t *st)
{
	if (!json || !st)
		return;
	st->action_count = 0;
	bud_json_array_for_each_key_len(json, strlen(json), "actions",
		parse_action_elem, st);
}

static void parse_gauge_elem(const char *elem, size_t elen, void *user)
{
	nd_client_state_t *st = (nd_client_state_t *)user;
	char name[ND_GAUGE_NAME_MAX] = {0};
	bud_json_str_len(elem, elen, "n", name, sizeof(name));
	if (!name[0])
		return;
	nd_client_gauge_set(st, name,
		(uint16_t)bud_json_int_len(elem, elen, "val", 0),
		(uint16_t)bud_json_int_len(elem, elen, "max", 0));
}

void nd_negotiate_regional_driver(const nd_client_state_t *st)
{
	(void)st;
}

int g_user_driver_override = 0;

int nd_stl_init(const char *json, int len)
{
	nd_ui_init_defaults();
	memset(&client_state, 0, sizeof(client_state));
	g_user_driver_override = 0;
	client_state.pres_flags = ND_REGION_ALLOW_CHOICE;
	snprintf(client_state.preferred_map_driver, sizeof(client_state.preferred_map_driver), "ascii-bud");
	nd_ui_glue_state_default(&client_state);

	if (json && len > 0) {
		client_state.me = (uint32_t)bud_json_int(json, "me", 0);
		client_state.auth_failed = (int)bud_json_int(json, "auth_failed", 0);
		bud_json_str(json, "user", client_state.user, sizeof(client_state.user));
		bud_json_str(json, "map_buf", client_state.map_buf, sizeof(client_state.map_buf));

		char map_hex[ND_MAP_HEX_CAP] = {0};
		bud_json_str(json, "map_hex", map_hex, sizeof(map_hex));
		if (map_hex[0]) {
			uint8_t *raw = (uint8_t *)&client_state.map_data;
			size_t hex_len = strlen(map_hex);
			if (hex_len == sizeof(nd_map_data_t) * 2) {
				for (size_t i = 0; i < sizeof(nd_map_data_t); i++) {
					char h1 = map_hex[i * 2];
					char h2 = map_hex[i * 2 + 1];
					uint8_t b1 = (h1 >= 'a') ? (h1 - 'a' + 10) : (h1 >= 'A') ? (h1 - 'A' + 10) : (h1 - '0');
					uint8_t b2 = (h2 >= 'a') ? (h2 - 'a' + 10) : (h2 >= 'A') ? (h2 - 'A' + 10) : (h2 - '0');
					raw[i] = (uint8_t)((b1 << 4) | b2);
				}
			} else if (hex_len == (16 + ND_MAP_TILES_COUNT * 12) * 2) {
				uint8_t leg[16 + ND_MAP_TILES_COUNT * 12];
				for (size_t i = 0; i < sizeof(leg); i++) {
					char h1 = map_hex[i * 2];
					char h2 = map_hex[i * 2 + 1];
					uint8_t b1 = (h1 >= 'a') ? (h1 - 'a' + 10) : (h1 >= 'A') ? (h1 - 'A' + 10) : (h1 - '0');
					uint8_t b2 = (h2 >= 'a') ? (h2 - 'a' + 10) : (h2 >= 'A') ? (h2 - 'A' + 10) : (h2 - '0');
					leg[i] = (uint8_t)((b1 << 4) | b2);
				}
				memcpy(&client_state.map_data, leg, 16);
				for (size_t k = 0; k < ND_MAP_TILES_COUNT; k++)
					memcpy(&client_state.map_data.tiles[k], leg + 16 + k * 12, 12);
			}
		}

		client_state.tod = (uint32_t)bud_json_int(json, "tod", 0);
		int zoom_micro = (int)bud_json_int(json, "zoom_micro", 0);
		int zoom_milli = (int)bud_json_int(json, "zoom_milli", 0);
		if (zoom_micro > 0)
			nd_seven_set_zoom((float)zoom_micro * 1e-6f);
		else if (zoom_milli > 0)
			nd_seven_set_zoom((float)zoom_milli * 0.001f);
		{
			int yaw_mdeg = (int)bud_json_int(json, "cam_yaw_mdeg", 9999999);
			int pitch_mdeg = (int)bud_json_int(json, "cam_pitch_mdeg", 9999999);
			if (yaw_mdeg != 9999999 || pitch_mdeg != 9999999) {
				float y = (yaw_mdeg != 9999999) ? ((float)yaw_mdeg * 0.001f) : nd_seven_get_yaw_deg();
				float p = (pitch_mdeg != 9999999) ? ((float)pitch_mdeg * 0.001f) : nd_seven_get_pitch_deg();
				nd_seven_set_cam_angles(y, p);
			}
			int freeze_ms = (int)bud_json_int(json, "freeze_time_ms", -1);
			if (freeze_ms >= 0)
				nd_seven_set_anim_time_freeze(1, (float)freeze_ms * 0.001f);
			g_seven_telemetry_ui = (int)bud_json_int(json, "telemetry_on", 0);
		}
		client_state.selected_item_ref = (uint32_t)bud_json_int(json, "selected_item_ref", 0);
		client_state.target_ref = (uint32_t)bud_json_int(json, "target_ref", 0);
		bud_json_str(json, "active_modal", client_state.active_modal, sizeof(client_state.active_modal));
		nd_ui_set_active_modal(client_state.active_modal);
		bud_json_str(json, "preferred_driver", client_state.preferred_driver, sizeof(client_state.preferred_driver));
		bud_json_str(json, "preferred_map_driver", client_state.preferred_map_driver, sizeof(client_state.preferred_map_driver));
		client_state.layout_mode = (uint8_t)bud_json_int(json, "layout_mode", 0);
		client_state.pres_flags = (uint8_t)bud_json_int(json, "pres_flags", ND_REGION_ALLOW_CHOICE);
		if (client_state.preferred_driver[0])
			g_user_driver_override = 1;

		/* Rehydrate room info */
		client_state.room.ref = (uint32_t)bud_json_int(json, "room_ref", 0);
		client_state.room.exits = (uint32_t)bud_json_int(json, "room_exits", 0);
		bud_json_str(json, "room_name", client_state.room.name, sizeof(client_state.room.name));
		bud_json_str(json, "room_desc", client_state.room.desc, sizeof(client_state.room.desc));
		bud_json_str(json, "room_art", client_state.room.art, sizeof(client_state.room.art));

		/* Rehydrate generic gauges, then let each module restore its own state */
		bud_json_array_for_each_key_len(json, (size_t)len, "gauges", parse_gauge_elem, &client_state);
		on_nd_state_deserialize(json, &client_state);

		/* Rehydrate entities and actions lists */
		parse_json_entities(json, &client_state);
		parse_json_actions(json, &client_state);
	}

	/* Immediately synchronize scene graph before initial render frame */
	nd_scene_sync(&g_scene, &client_state);

	ws_connect("/nd/", 4);
	return 0;
}

ISO_EXPORT(void, wasm_term_on_input, const char *buf, size_t len)
{
	if (buf && len > 0)
		ws_send(buf, len);
}

ISO_EXPORT(void, wasm_ws_on_open, void)
{
}

ISO_EXPORT(void, wasm_ws_on_close, int code)
{
	(void)code;
}

enum {
	ND_DIRTY_SPATIAL = 1u << 0,
	ND_DIRTY_SCENE   = 1u << 1,
	ND_DIRTY_MINIMAP = 1u << 2,
	ND_DIRTY_UI      = 1u << 3,
};

static unsigned
nd_bcp_opcode_dirty_mask(uint8_t opcode, const nd_client_state_t *st)
{
	switch (opcode) {
	case ND_BCP_TOD:
	case ND_BCP_SPARSITY:
	case ND_BCP_MACRO_VIEW:
		return 0u;
	case ND_BCP_VIEW:
		return ND_DIRTY_SPATIAL | ND_DIRTY_SCENE | ND_DIRTY_MINIMAP |
		       (nd_map_canvas_enabled(st) ? 0u : ND_DIRTY_UI);
	case ND_BCP_VIEW_BUFFER:
		return ND_DIRTY_MINIMAP |
		       (nd_map_canvas_enabled(st) ? 0u : ND_DIRTY_UI);
	case ND_BCP_ROOM:
	case ND_BCP_ITEM:
	case ND_BCP_ENTITY:
	case ND_BCP_OUT:
		return ND_DIRTY_SPATIAL | ND_DIRTY_SCENE | ND_DIRTY_MINIMAP | ND_DIRTY_UI;
	case ND_BCP_AUTH_SUCCESS:
	case ND_BCP_REGION:
		return ND_DIRTY_SCENE | ND_DIRTY_MINIMAP | ND_DIRTY_UI;
	default:
		/* Action bar, auth failure, gauges (HP/MP/target), stats, spells, equip */
		return ND_DIRTY_UI;
	}
}

ISO_EXPORT(void, wasm_ws_on_channel, uint8_t channel, const uint8_t *buf, size_t len)
{
	if (!buf || len == 0)
		return;

	if (channel == 1 || (buf[0] == ND_BCP_MAGIC_0 && buf[1] == ND_BCP_MAGIC_1)) {
		uint8_t opcode = (len >= 3) ? buf[2] : 0xFF;
		char prev_driver[sizeof(client_state.preferred_driver)];
		uint8_t prev_layout = client_state.layout_mode;
		memcpy(prev_driver, client_state.preferred_driver, sizeof(prev_driver));

		int ret = nd_bcp_decode(buf, len, &client_state);
		if (ret > 0) {
			if (opcode == ND_BCP_REGION && g_user_driver_override && prev_driver[0] &&
			    (client_state.pres_flags & ND_REGION_LOCKED) == 0 &&
			    (client_state.pres_flags & ND_REGION_ALLOW_CHOICE) != 0) {
				memcpy(client_state.preferred_driver, prev_driver,
				       sizeof(client_state.preferred_driver));
				client_state.layout_mode = prev_layout;
			}
			unsigned dirty = nd_bcp_opcode_dirty_mask(opcode, &client_state);
			if (dirty & ND_DIRTY_SPATIAL)
				nd_spatial_resolver_invalidate();
			if (dirty & ND_DIRTY_SCENE)
				nd_scene_sync(&g_scene, &client_state);
			if (dirty & ND_DIRTY_MINIMAP)
				g_map_dirty = 1;
			if (dirty & ND_DIRTY_UI)
				bud_app_set_state();
		}
		return;
	}
}

ISO_EXPORT(void, wasm_ws_on_message, const uint8_t *buf, size_t len)
{
	if (!buf || len == 0)
		return;

	if (buf[0] == ND_BCP_MAGIC_0 && buf[1] == ND_BCP_MAGIC_1) {
		wasm_ws_on_channel(1, buf, len);
	} else {
		wasm_ws_on_channel(0, buf, len);
	}
}
