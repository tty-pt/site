/*
 * tools/bake-plant-icons.c — Pure-C Deterministic HUD Plant Icon Baker (Phase 4D).
 *
 * Renders 136x136 RGBA PNG icons directly from external/nd-plant's canonical
 * 3D botanical meshes (s_nd_plant_specs[0..ND_PLANT_MAX-1]) and branchlet atlas.
 * Guarantees 100% slug parity (31/31 species x {small, big} x {1..4}.png = 248 PNGs)
 * and exact visual fidelity between NeverDark Seven's 3D world and HUD cards.
 *
 * Build & run via: make plant-art
 */

#include <errno.h>
#include <math.h>
#include <png.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <nd/plant.h>
#include <nd/plant_mesh3d.h>

#define ICON_W  136
#define ICON_H  136
#define ICON_SS 2
#define FB_W    (ICON_W * ICON_SS)
#define FB_H    (ICON_H * ICON_SS)

#define MESH_MAX_VERTS   131072u
#define MESH_MAX_INDICES 524288u

typedef struct {
	float x, y, z;       /* screen x, screen y (0=top), camera depth (larger=closer) */
	float nx, ny, nz;    /* rotated world normal */
	float ao;
	float r, g, b;
	float mat;
	float card_u, card_v;
	bool  has_card;
} xform_vert_t;

static inline float clampf(float v, float lo, float hi)
{
	return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline float smoothstepf(float e0, float e1, float x)
{
	float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

static int mkdir_p(const char *path)
{
	char buf[512];
	size_t n = strlen(path);
	if (n == 0 || n >= sizeof(buf))
		return -1;
	memcpy(buf, path, n + 1);
	for (size_t i = 1; i < n; i++) {
		if (buf[i] == '/') {
			buf[i] = '\0';
			if (mkdir(buf, 0755) != 0 && errno != EEXIST)
				return -1;
			buf[i] = '/';
		}
	}
	if (mkdir(buf, 0755) != 0 && errno != EEXIST)
		return -1;
	return 0;
}

static int write_png_rgba(const char *path, const uint8_t *rgba, int w, int h)
{
	FILE *fp = fopen(path, "wb");
	if (!fp) {
		fprintf(stderr, "bake-plant-icons: fopen(%s): %s\n", path, strerror(errno));
		return -1;
	}
	png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
	if (!png) {
		fclose(fp);
		return -1;
	}
	png_infop info = png_create_info_struct(png);
	if (!info) {
		png_destroy_write_struct(&png, NULL);
		fclose(fp);
		return -1;
	}
	if (setjmp(png_jmpbuf(png))) {
		png_destroy_write_struct(&png, &info);
		fclose(fp);
		return -1;
	}

	png_init_io(png, fp);
	png_set_compression_level(png, 6);
	png_set_IHDR(png, info, (png_uint_32)w, (png_uint_32)h, 8,
	             PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE,
	             PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
	png_write_info(png, info);

	png_bytep rows[ICON_H];
	for (int y = 0; y < h; y++)
		rows[y] = (png_bytep)(rgba + (size_t)y * (size_t)w * 4u);
	png_write_image(png, rows);
	png_write_end(png, NULL);
	png_destroy_write_struct(&png, &info);
	fclose(fp);
	return 0;
}

/* Bilinear sample of the 1024x1024 botanical branchlet atlas */
static void sample_branchlet_atlas(const uint8_t *atlas, float u, float v,
                                   float mat, float out_rgba[4])
{
	bool is_con = (mat < 0.239f);
	bool is_ov  = (!is_con && mat < 0.279f);
	bool is_lob = (!is_con && !is_ov && mat < 0.319f);

	float tile_x = is_con ? 0.0f : (is_ov ? 0.5f : (is_lob ? 0.0f : 0.5f));
	float tile_y = is_con ? 0.0f : (is_ov ? 0.0f : 0.5f);
	float au = tile_x + 0.006f + clampf(u, 0.0f, 1.0f) * 0.488f;
	float av = tile_y + 0.006f + clampf(v, 0.0f, 1.0f) * 0.488f;

	float fx = au * (float)(ND_FOL_ATLAS_SIZE - 1);
	float fy = av * (float)(ND_FOL_ATLAS_SIZE - 1);
	int x0 = (int)floorf(fx);
	int y0 = (int)floorf(fy);
	if (x0 < 0) x0 = 0; else if (x0 >= ND_FOL_ATLAS_SIZE - 1) x0 = ND_FOL_ATLAS_SIZE - 2;
	if (y0 < 0) y0 = 0; else if (y0 >= ND_FOL_ATLAS_SIZE - 1) y0 = ND_FOL_ATLAS_SIZE - 2;
	float tx = fx - (float)x0;
	float ty = fy - (float)y0;

	const uint8_t *p00 = atlas + ((size_t)y0 * ND_FOL_ATLAS_SIZE + (size_t)x0) * 4u;
	const uint8_t *p10 = p00 + 4;
	const uint8_t *p01 = p00 + (size_t)ND_FOL_ATLAS_SIZE * 4u;
	const uint8_t *p11 = p01 + 4;

	float w00 = (1.0f - tx) * (1.0f - ty);
	float w10 = tx * (1.0f - ty);
	float w01 = (1.0f - tx) * ty;
	float w11 = tx * ty;

	for (int c = 0; c < 4; c++) {
		out_rgba[c] = ((float)p00[c] * w00 + (float)p10[c] * w10 +
		               (float)p01[c] * w01 + (float)p11[c] * w11) * (1.0f / 255.0f);
	}
}

static inline float edge_fn(float ax, float ay, float bx, float by, float cx, float cy)
{
	return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
}

static void render_plant_icon(const nd_mesh3d_vert_t *verts,
                              const uint32_t *indices,
                              const nd_mesh3d_slice_t *slice,
                              const uint8_t *fol_atlas,
                              unsigned sp_idx, int var_idx,
                              uint8_t *out_rgba)
{
	static float fb_col[FB_H * FB_W * 4];
	static float fb_z[FB_H * FB_W];
	static xform_vert_t xverts[MESH_MAX_VERTS];

	memset(fb_col, 0, sizeof(fb_col));
	for (int i = 0; i < FB_W * FB_H; i++)
		fb_z[i] = -1e30f;

	if (!slice || slice->vert_count == 0u || slice->idx_count == 0u) {
		memset(out_rgba, 0, (size_t)ICON_W * ICON_H * 4u);
		return;
	}

	/* Flattering 3/4 orthographic view angle; distinct yaw per variant */
	float yaw   = 0.35f + (float)var_idx * 1.57079632679f + (float)(sp_idx % 7u) * 0.21f;
	float pitch = 0.24f; /* ~13.7 deg slight downward look showing root flare + crown depth */
	float cy = cosf(yaw), sy = sinf(yaw);
	float cp = cosf(pitch), sp = sinf(pitch);

	uint32_t v0 = slice->first_vert;
	uint32_t vc = slice->vert_count;
	if (vc > MESH_MAX_VERTS) vc = MESH_MAX_VERTS;

	float min_x = 1e30f, max_x = -1e30f;
	float min_z = 1e30f, max_z = -1e30f;

	for (uint32_t i = 0; i < vc; i++) {
		const nd_mesh3d_vert_t *v = &verts[v0 + i];
		float tx = v->pos[0] * cy - v->pos[1] * sy;
		float ty = v->pos[0] * sy + v->pos[1] * cy;
		float tz = v->pos[2];

		/* Camera looks from -Y toward +Y with slight pitch from above (+Z) */
		float vx = tx;
		float vz = tz * cp + ty * sp;
		float vd = -ty * cp + tz * sp; /* larger = closer to viewer */

		float ntx = v->norm[0] * cy - v->norm[1] * sy;
		float nty = v->norm[0] * sy + v->norm[1] * cy;
		float ntz = v->norm[2];

		xform_vert_t *xv = &xverts[i];
		xv->x = vx;
		xv->y = vz;
		xv->z = vd;
		xv->nx = ntx;
		xv->ny = nty;
		xv->nz = ntz;
		xv->ao = clampf(v->norm[3], 0.12f, 1.0f);
		xv->r = v->col[0];
		xv->g = v->col[1];
		xv->b = v->col[2];
		xv->mat = v->col[3];

		bool has_u = (v->pos[3] > 1.0f);
		xv->has_card = (has_u && xv->mat >= 0.198f && xv->mat <= 0.425f);
		if (xv->has_card) {
			xv->card_u = clampf((floorf(v->pos[3]) - 1.0f) * (1.0f / 249.0f), 0.0f, 1.0f);
			float m = xv->mat;
			if      (m < 0.239f) xv->card_v = clampf((m - 0.200f) / 0.038f, 0.0f, 1.0f);
			else if (m < 0.279f) xv->card_v = clampf((m - 0.240f) / 0.038f, 0.0f, 1.0f);
			else if (m < 0.319f) xv->card_v = clampf((m - 0.280f) / 0.038f, 0.0f, 1.0f);
			else if (m < 0.354f) xv->card_v = clampf((m - 0.320f) / 0.030f, 0.0f, 1.0f);
			else if (m < 0.388f) xv->card_v = clampf((m - 0.356f) / 0.030f, 0.0f, 1.0f);
			else                 xv->card_v = clampf((m - 0.390f) / 0.030f, 0.0f, 1.0f);
		} else {
			xv->card_u = -1.0f;
			xv->card_v = 0.5f;
		}

		if (vx < min_x) min_x = vx;
		if (vx > max_x) max_x = vx;
		if (vz < min_z) min_z = vz;
		if (vz > max_z) max_z = vz;
	}

	float bw = fmaxf(max_x - min_x, 1e-3f);
	float bh = fmaxf(max_z - min_z, 1e-3f);
	float margin_x = (float)FB_W * 0.06f;
	float margin_top = (float)FB_H * 0.055f;
	float margin_bot = (float)FB_H * 0.055f;
	float avail_w = (float)FB_W - 2.0f * margin_x;
	float avail_h = (float)FB_H - margin_top - margin_bot;
	float scale = fminf(avail_w / bw, avail_h / bh);

	float mid_x = 0.5f * (min_x + max_x);
	float off_x = 0.5f * (float)FB_W - mid_x * scale;
	float base_y = (float)FB_H - margin_bot;

	for (uint32_t i = 0; i < vc; i++) {
		xverts[i].x = off_x + xverts[i].x * scale;
		xverts[i].y = base_y - (xverts[i].y - min_z) * scale;
	}

	/* Warm top-left studio sun direction in camera-aligned rotated world space */
	const float lx = -0.54f, ly = -0.44f, lz = 0.717f;

	uint32_t i0_base = slice->first_idx;
	uint32_t tri_cnt = slice->idx_count / 3u;
	for (uint32_t t = 0; t < tri_cnt; t++) {
		uint32_t ia = indices[i0_base + t * 3u + 0u];
		uint32_t ib = indices[i0_base + t * 3u + 1u];
		uint32_t ic = indices[i0_base + t * 3u + 2u];
		if (ia < v0 || ib < v0 || ic < v0) continue;
		ia -= v0; ib -= v0; ic -= v0;
		if (ia >= vc || ib >= vc || ic >= vc) continue;

		const xform_vert_t *a = &xverts[ia];
		const xform_vert_t *b = &xverts[ib];
		const xform_vert_t *c = &xverts[ic];

		float area = edge_fn(a->x, a->y, b->x, b->y, c->x, c->y);
		if (fabsf(area) < 1e-4f)
			continue;
		if (area < 0.0f) {
			const xform_vert_t *tmp = b; b = c; c = tmp;
			area = -area;
		}
		float inv_area = 1.0f / area;

		int x_min = (int)floorf(fminf(a->x, fminf(b->x, c->x)));
		int x_max = (int)ceilf(fmaxf(a->x, fmaxf(b->x, c->x)));
		int y_min = (int)floorf(fminf(a->y, fminf(b->y, c->y)));
		int y_max = (int)ceilf(fmaxf(a->y, fmaxf(b->y, c->y)));
		if (x_min < 0) x_min = 0;
		if (y_min < 0) y_min = 0;
		if (x_max >= FB_W) x_max = FB_W - 1;
		if (y_max >= FB_H) y_max = FB_H - 1;

		bool tri_card = (a->has_card && b->has_card && c->has_card);

		for (int py = y_min; py <= y_max; py++) {
			float fy = (float)py + 0.5f;
			for (int px = x_min; px <= x_max; px++) {
				float fx = (float)px + 0.5f;
				float w0 = edge_fn(b->x, b->y, c->x, c->y, fx, fy);
				if (w0 < -1e-4f) continue;
				float w1 = edge_fn(c->x, c->y, a->x, a->y, fx, fy);
				if (w1 < -1e-4f) continue;
				float w2 = edge_fn(a->x, a->y, b->x, b->y, fx, fy);
				if (w2 < -1e-4f) continue;

				w0 *= inv_area;
				w1 *= inv_area;
				w2 *= inv_area;

				float z = a->z * w0 + b->z * w1 + c->z * w2;
				int p_idx = py * FB_W + px;
				if (z <= fb_z[p_idx])
					continue;

				float cr = a->r * w0 + b->r * w1 + c->r * w2;
				float cg = a->g * w0 + b->g * w1 + c->g * w2;
				float cb = a->b * w0 + b->b * w1 + c->b * w2;
				float nx = a->nx * w0 + b->nx * w1 + c->nx * w2;
				float ny = a->ny * w0 + b->ny * w1 + c->ny * w2;
				float nz = a->nz * w0 + b->nz * w1 + c->nz * w2;
				float ao = a->ao * w0 + b->ao * w1 + c->ao * w2;
				float mat = a->mat;

				bool is_foliage = (mat >= 0.18f && mat <= 0.55f);

				if (tri_card) {
					float cu = a->card_u * w0 + b->card_u * w1 + c->card_u * w2;
					float cv = a->card_v * w0 + b->card_v * w1 + c->card_v * w2;
					if (mat < 0.354f) {
						float tex[4];
						sample_branchlet_atlas(fol_atlas, cu, cv, mat, tex);
						if (tex[3] < 0.34f)
							continue;
						float shade = tex[0];
						float bump  = (tex[1] - 0.5f) * 0.45f;
						float wood  = tex[2];
						/* Blend twig woody bark with leaf chlorophyll */
						cr = cr * (1.0f - wood) + 0.24f * wood;
						cg = cg * (1.0f - wood) + 0.16f * wood;
						cb = cb * (1.0f - wood) + 0.10f * wood;
						float mod = 0.62f + 0.58f * shade;
						cr *= mod; cg *= mod; cb *= mod;
						nx += bump * 0.35f;
						nz += bump * 0.25f;
					} else {
						/* Tapered grass / reed / palm blade card cutout */
						float half_w = 0.46f * powf(fmaxf(0.0f, sinf(3.14159265f * cu)), 0.55f) *
						               (1.0f - 0.28f * cu);
						if (fabsf(cv - 0.5f) > half_w)
							continue;
						float midrib = 1.0f - 0.18f * fabsf(cv - 0.5f) / fmaxf(half_w, 0.05f);
						cr *= midrib; cg *= midrib; cb *= midrib;
					}
				}

				float nlen = sqrtf(nx * nx + ny * ny + nz * nz + 1e-8f);
				nx /= nlen; ny /= nlen; nz /= nlen;

				/* Flip double-sided foliage normal toward viewer (-Y) */
				if (is_foliage && ny > 0.0f) {
					nx = -nx; ny = -ny; nz = -nz;
				}

				float raw_ndotl = nx * lx + ny * ly + nz * lz;
				float ndotl = clampf((raw_ndotl + 0.28f) * (1.0f / 1.28f), 0.0f, 1.0f);
				float trans = is_foliage ? (0.24f * clampf(-raw_ndotl, 0.0f, 1.0f)) : 0.0f;
				float hemi = clampf(nz * 0.5f + 0.5f, 0.0f, 1.0f);
				float ao_mul = 0.38f + 0.62f * ao;

				/* Sun key + cool sky fill + grounded bounce */
				float lr = (0.34f * (0.76f + 0.24f * hemi) + 0.88f * ndotl * 1.06f + trans * 1.10f) * ao_mul;
				float lg = (0.34f * (0.82f + 0.18f * hemi) + 0.88f * ndotl * 1.02f + trans * 1.06f) * ao_mul;
				float lb = (0.34f * (0.94f + 0.06f * hemi) + 0.88f * ndotl * 0.90f + trans * 0.72f) * ao_mul;

				/* Subtle vertical bark grain variation */
				if (mat < 0.05f) {
					float grain = 0.95f + 0.05f * sinf((float)px * 0.95f) * cosf((float)py * 0.08f);
					lr *= grain; lg *= grain; lb *= grain;
				}

				fb_z[p_idx] = z;
				fb_col[p_idx * 4 + 0] = clampf(cr * lr, 0.0f, 1.0f);
				fb_col[p_idx * 4 + 1] = clampf(cg * lg, 0.0f, 1.0f);
				fb_col[p_idx * 4 + 2] = clampf(cb * lb, 0.0f, 1.0f);
				fb_col[p_idx * 4 + 3] = 1.0f;
			}
		}
	}

	/* 2x2 box-filter supersample downsample with clean unpremultiplied alpha */
	for (int y = 0; y < ICON_H; y++) {
		for (int x = 0; x < ICON_W; x++) {
			float sr = 0.0f, sg = 0.0f, sb = 0.0f, sa = 0.0f;
			for (int dy = 0; dy < ICON_SS; dy++) {
				for (int dx = 0; dx < ICON_SS; dx++) {
					int idx = ((y * ICON_SS + dy) * FB_W + (x * ICON_SS + dx)) * 4;
					sr += fb_col[idx + 0];
					sg += fb_col[idx + 1];
					sb += fb_col[idx + 2];
					sa += fb_col[idx + 3];
				}
			}
			uint8_t *dst = out_rgba + ((size_t)y * ICON_W + (size_t)x) * 4u;
			if (sa <= 1e-4f) {
				dst[0] = dst[1] = dst[2] = dst[3] = 0u;
			} else {
				float inv_a = 1.0f / sa;
				float a = sa * (1.0f / (float)(ICON_SS * ICON_SS));
				/* Slight contrast curve on already-sRGB botanical colors */
				float r = clampf(sr * inv_a, 0.0f, 1.0f);
				float g = clampf(sg * inv_a, 0.0f, 1.0f);
				float b = clampf(sb * inv_a, 0.0f, 1.0f);
				dst[0] = (uint8_t)(r * 255.0f + 0.5f);
				dst[1] = (uint8_t)(g * 255.0f + 0.5f);
				dst[2] = (uint8_t)(b * 255.0f + 0.5f);
				dst[3] = (uint8_t)(a * 255.0f + 0.5f);
			}
		}
	}
}

int main(int argc, char **argv)
{
	const char *out_root = "htdocs/nd/art/plant";
	bool only_missing = false;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--only-missing") == 0) {
			only_missing = true;
		} else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
			out_root = argv[++i];
		} else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
			fprintf(stderr, "Usage: %s [--out DIR] [--only-missing]\n", argv[0]);
			return 0;
		}
	}

	uint8_t *fol_atlas = (uint8_t *)calloc((size_t)ND_FOL_ATLAS_SIZE * ND_FOL_ATLAS_SIZE * 4u, 1u);
	nd_mesh3d_vert_t *verts = (nd_mesh3d_vert_t *)malloc(MESH_MAX_VERTS * sizeof(nd_mesh3d_vert_t));
	uint32_t *indices = (uint32_t *)malloc(MESH_MAX_INDICES * sizeof(uint32_t));
	if (!fol_atlas || !verts || !indices) {
		fprintf(stderr, "bake-plant-icons: out of memory\n");
		return 1;
	}

	nd_foliage_atlas_bake_level0(fol_atlas);

	uint8_t icon_rgba[ICON_W * ICON_H * 4];
	uint32_t generated = 0u, skipped = 0u;

	for (unsigned sp = 0u; sp < ND_PLANT_MAX; sp++) {
		const nd_plant_spec_t *spec = &s_nd_plant_specs[sp];
		for (int is_big = 0; is_big <= 1; is_big++) {
			const char *stage = is_big ? "big" : "small";
			char dir_path[512];
			snprintf(dir_path, sizeof(dir_path), "%s/%s/%s", out_root, spec->slug, stage);
			if (mkdir_p(dir_path) != 0) {
				fprintf(stderr, "bake-plant-icons: mkdir_p(%s) failed\n", dir_path);
				return 1;
			}
			for (int var = 0; var < (int)ND_PLANT_ART_VAR_MAX; var++) {
				char png_path[560];
				snprintf(png_path, sizeof(png_path), "%s/%d.png", dir_path, var + 1);
				if (only_missing) {
					struct stat st;
					if (stat(png_path, &st) == 0 && st.st_size > 100) {
						skipped++;
						continue;
					}
				}

				nd_mesh3d_builder_t b;
				b.verts      = verts;
				b.vert_count = 0u;
				b.vert_cap   = MESH_MAX_VERTS;
				b.indices    = indices;
				b.idx_count  = 0u;
				b.idx_cap    = MESH_MAX_INDICES;

				nd_mesh3d_slice_t slice;
				memset(&slice, 0, sizeof(slice));
				nd_m3d_build_plant_from_genes(&b, spec, is_big, var, 0u, &slice);

				render_plant_icon(verts, indices, &slice, fol_atlas, sp, var, icon_rgba);
				if (write_png_rgba(png_path, icon_rgba, ICON_W, ICON_H) != 0)
					return 1;
				generated++;
			}
		}
	}

	free(indices);
	free(verts);
	free(fol_atlas);

	printf("bake-plant-icons: OK (%u species, generated=%u, skipped=%u, total=%u PNGs)\n",
	       (unsigned)ND_PLANT_MAX, generated, skipped, generated + skipped);
	return 0;
}
