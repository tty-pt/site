/*
 * nd_seven_compute.h — Pure-C CPU compute kernels shared between
 * nd.so / nd.wasm (Render Worker) and nd_worker.wasm (Compute Worker pool).
 *
 * ZERO WebGL / s_gl / Bud / Xylem dependencies.
 */

#ifndef ND_SEVEN_COMPUTE_H
#define ND_SEVEN_COMPUTE_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ttypt/areole.h>
#include <nd/field.h>
#include <nd/seven-world.h>
#include <nd/plant.h>
#include <nd/plant_mesh3d.h>
#include "nd_seven_mesh3d.h"

#ifndef ND_SUBSTRATE_A_OCEAN
#define ND_SUBSTRATE_A_OCEAN   255u
#endif
#ifndef ND_SUBSTRATE_A_PERCHED
#define ND_SUBSTRATE_A_PERCHED 0u
#endif

#ifndef ND_TERR_HORIZ_RES
#define ND_TERR_HORIZ_RES   128
#endif
#ifndef ND_TERR_HORIZ_RINGS
#define ND_TERR_HORIZ_RINGS 2
#endif

#ifndef ND_SEVEN_HORIZON_RING_DEFINED
#define ND_SEVEN_HORIZON_RING_DEFINED 1
typedef struct {
	float cx;
	float cy;
	float half_wu;
	float base_z_wu;
	float wu_per_meter;
	float sea_level;
	uint16_t world_id;
	uint8_t valid;
	uint8_t height_valid;
	uint32_t planet_epoch;
	float sun_local[3];
	float height_wu[ND_TERR_HORIZ_RES * ND_TERR_HORIZ_RES];
	float sky_vis[ND_TERR_HORIZ_RES * ND_TERR_HORIZ_RES];
	float z_occ_wu[ND_TERR_HORIZ_RES * ND_TERR_HORIZ_RES];
	float caster_dist[ND_TERR_HORIZ_RES * ND_TERR_HORIZ_RES];
} nd_seven_horizon_ring_t;
#endif

static inline uint32_t nd_comp_rotl32(uint32_t x, int r)
{
	return (x << r) | (x >> (32 - r));
}

static inline uint32_t nd_comp_chaff_hash3(int32_t px, int32_t py, int32_t pz, uint32_t seed)
{
	uint32_t v1 = ((uint32_t)py & 0xFFFFu) | (((uint32_t)px & 0xFFFFu) << 16u);
	uint32_t v2 = ((uint32_t)pz & 0xFFFFu);
	uint32_t h = seed + 0x165667B1u + 6u;
	h += v1 * 0xC2B2AE3Du;
	h = nd_comp_rotl32(h, 17) * 0x27D4EB2Fu;
	h += v2 * 0x85EBCA77u;
	h = nd_comp_rotl32(h, 13) * 0xC2B2AE3Du;
	h ^= h >> 15u;
	h *= 0x85EBCA77u;
	h ^= h >> 16u;
	return h;
}

static inline void nd_comp_chaff_grad_dir(int32_t cx, int32_t cy, uint32_t seed,
                                          float *out_gx, float *out_gy)
{
	uint32_t h = nd_comp_chaff_hash3(cx, cy, 0, seed);
	float gx = (float)((int32_t)(h & 0xFFFFu) - 32768) * (1.0f / 32768.0f);
	float gy = (float)((int32_t)(h >> 16u) - 32768) * (1.0f / 32768.0f);
	float inv_len = 1.0f / sqrtf(gx * gx + gy * gy + 1e-6f);
	*out_gx = gx * inv_len;
	*out_gy = gy * inv_len;
}

static inline uint8_t nd_comp_quant_u8(float v)
{
	if (v <= 0.0f) return 0u;
	if (v >= 1.0f) return 255u;
	int q = (int)(v * 255.0f + 0.5f);
	return (uint8_t)(q < 0 ? 0 : (q > 255 ? 255 : q));
}

/* =========================================================================
 * 1. Noise LUTs (2D, 3D, Cloud Shape 3D) + Box Downsamplers
 * ========================================================================= */

static inline void nd_comp_downsample_rgba8_box(const uint8_t *src, int w, int h, uint8_t *dst)
{
	int dw = w >> 1;
	int dh = h >> 1;
	if (dw < 1) dw = 1;
	if (dh < 1) dh = 1;
	uint8_t *out = dst;
	for (int y = 0; y < dh; y++) {
		int sy0 = y * 2;
		int sy1 = (sy0 + 1 < h) ? (sy0 + 1) : sy0;
		const uint8_t *r0 = src + (size_t)sy0 * (size_t)w * 4u;
		const uint8_t *r1 = src + (size_t)sy1 * (size_t)w * 4u;
		for (int x = 0; x < dw; x++) {
			int sx0 = x * 2;
			int sx1 = (sx0 + 1 < w) ? (sx0 + 1) : sx0;
			const uint8_t *p00 = r0 + (size_t)sx0 * 4u;
			const uint8_t *p10 = r0 + (size_t)sx1 * 4u;
			const uint8_t *p01 = r1 + (size_t)sx0 * 4u;
			const uint8_t *p11 = r1 + (size_t)sx1 * 4u;
			out[0] = (uint8_t)((p00[0] + p10[0] + p01[0] + p11[0] + 2u) >> 2);
			out[1] = (uint8_t)((p00[1] + p10[1] + p01[1] + p11[1] + 2u) >> 2);
			out[2] = (uint8_t)((p00[2] + p10[2] + p01[2] + p11[2] + 2u) >> 2);
			out[3] = (uint8_t)((p00[3] + p10[3] + p01[3] + p11[3] + 2u) >> 2);
			out += 4;
		}
	}
}

static inline void nd_comp_bake_noise2d_lut(uint8_t *out_rgba, uint32_t dim, uint32_t period)
{
	if (!out_rgba || dim == 0u || period == 0u)
		return;
	size_t n_lat = (size_t)period * (size_t)period;
	float *g1x = (float *)malloc(n_lat * 4u * sizeof(float));
	float *tab = (float *)malloc((size_t)dim * 3u * sizeof(float));
	uint32_t *idx_tab = (uint32_t *)malloc((size_t)dim * 2u * sizeof(uint32_t));
	if (!g1x || !tab || !idx_tab) {
		free(g1x);
		free(tab);
		free(idx_tab);
		memset(out_rgba, 128, (size_t)dim * (size_t)dim * 4u);
		return;
	}
	float *g1y = g1x + n_lat;
	float *g2x = g1y + n_lat;
	float *g2y = g2x + n_lat;

	for (uint32_t iy = 0; iy < period; iy++) {
		for (uint32_t ix = 0; ix < period; ix++) {
			size_t k = (size_t)iy * (size_t)period + (size_t)ix;
			nd_comp_chaff_grad_dir((int32_t)ix, (int32_t)iy, 0x517CC1B7u, &g1x[k], &g1y[k]);
			nd_comp_chaff_grad_dir((int32_t)ix, (int32_t)iy, 0x9E3779B9u, &g2x[k], &g2y[k]);
		}
	}

	float scale = (float)period / (float)dim;
	for (uint32_t k = 0; k < dim; k++) {
		float p = ((float)k + 0.5f) * scale;
		float ip = floorf(p);
		float f = p - ip;
		uint32_t i0 = (uint32_t)((int32_t)ip) % period;
		uint32_t i1 = (i0 + 1u) % period;
		idx_tab[k * 2u]      = i0;
		idx_tab[k * 2u + 1u] = i1;
		tab[k * 3u]      = f;
		tab[k * 3u + 1u] = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
		tab[k * 3u + 2u] = 30.0f * f * f * (f * (f - 2.0f) + 1.0f);
	}

	const float gn = 0.70710678f;
	uint8_t *dst = out_rgba;
	for (uint32_t y = 0; y < dim; y++) {
		uint32_t iy0 = idx_tab[y * 2u];
		uint32_t iy1 = idx_tab[y * 2u + 1u];
		float fy = tab[y * 3u];
		float uy = tab[y * 3u + 1u];
		float duy = tab[y * 3u + 2u];
		size_t row0 = (size_t)iy0 * (size_t)period;
		size_t row1 = (size_t)iy1 * (size_t)period;
		for (uint32_t x = 0; x < dim; x++) {
			uint32_t ix0 = idx_tab[x * 2u];
			uint32_t ix1 = idx_tab[x * 2u + 1u];
			float fx = tab[x * 3u];
			float ux = tab[x * 3u + 1u];
			float dux = tab[x * 3u + 2u];
			size_t c00 = row0 + ix0;
			size_t c10 = row0 + ix1;
			size_t c01 = row1 + ix0;
			size_t c11 = row1 + ix1;

			float v00 = g1x[c00] * fx          + g1y[c00] * fy;
			float v10 = g1x[c10] * (fx - 1.0f) + g1y[c10] * fy;
			float v01 = g1x[c01] * fx          + g1y[c01] * (fy - 1.0f);
			float v11 = g1x[c11] * (fx - 1.0f) + g1y[c11] * (fy - 1.0f);
			float k0 = v10 - v00;
			float k1 = v01 - v00;
			float k2 = v11 - v01 - k0;
			float v1 = 0.5f + gn * (v00 + k0 * ux + k1 * uy + k2 * ux * uy);
			float gix = g1x[c00] + (g1x[c10] - g1x[c00]) * ux + (g1x[c01] - g1x[c00]) * uy
			          + (g1x[c11] - g1x[c01] - g1x[c10] + g1x[c00]) * (ux * uy);
			float giy = g1y[c00] + (g1y[c10] - g1y[c00]) * ux + (g1y[c01] - g1y[c00]) * uy
			          + (g1y[c11] - g1y[c01] - g1y[c10] + g1y[c00]) * (ux * uy);
			float dx1 = gn * (gix + dux * (k0 + k2 * uy));
			float dy1 = gn * (giy + duy * (k1 + k2 * ux));

			float w00 = g2x[c00] * fx          + g2y[c00] * fy;
			float w10 = g2x[c10] * (fx - 1.0f) + g2y[c10] * fy;
			float w01 = g2x[c01] * fx          + g2y[c01] * (fy - 1.0f);
			float w11 = g2x[c11] * (fx - 1.0f) + g2y[c11] * (fy - 1.0f);
			float j0 = w10 - w00;
			float j1 = w01 - w00;
			float j2 = w11 - w01 - j0;
			float v2 = 0.5f + gn * (w00 + j0 * ux + j1 * uy + j2 * ux * uy);

			dst[0] = nd_comp_quant_u8(v1);
			dst[1] = nd_comp_quant_u8(dx1 * 0.25f + 0.5f);
			dst[2] = nd_comp_quant_u8(dy1 * 0.25f + 0.5f);
			dst[3] = nd_comp_quant_u8(v2);
			dst += 4;
		}
	}

	free(g1x);
	free(tab);
	free(idx_tab);
}

static inline void nd_comp_bake_noise3d_lut(uint8_t *out_rgba, uint32_t dim, uint32_t period)
{
	if (!out_rgba || dim == 0u || period == 0u)
		return;
	size_t p2 = (size_t)period * (size_t)period;
	size_t n_lat = p2 * (size_t)period;
	float *gx_lat = (float *)malloc(n_lat * 3u * sizeof(float));
	float *tab = (float *)malloc((size_t)dim * 3u * sizeof(float));
	uint32_t *idx_tab = (uint32_t *)malloc((size_t)dim * 2u * sizeof(uint32_t));
	if (!gx_lat || !tab || !idx_tab) {
		free(gx_lat);
		free(tab);
		free(idx_tab);
		memset(out_rgba, 128, (size_t)dim * (size_t)dim * (size_t)dim * 4u);
		return;
	}
	float *gy_lat = gx_lat + n_lat;
	float *gz_lat = gy_lat + n_lat;

	for (uint32_t iz = 0; iz < period; iz++) {
		for (uint32_t iy = 0; iy < period; iy++) {
			for (uint32_t ix = 0; ix < period; ix++) {
				uint32_t h1 = nd_comp_chaff_hash3((int32_t)ix, (int32_t)iy, (int32_t)iz, 0x7A3D91E5u);
				uint32_t h2 = nd_comp_chaff_hash3((int32_t)ix, (int32_t)iy, (int32_t)iz, 0x7A3D91E5u ^ 0x9E3779B9u);
				float x = (float)((int32_t)(h1 & 0xFFFFu) - 32768) * (1.0f / 32768.0f);
				float y = (float)((int32_t)(h1 >> 16u)   - 32768) * (1.0f / 32768.0f);
				float z = (float)((int32_t)(h2 & 0xFFFFu) - 32768) * (1.0f / 32768.0f);
				float inv_l = 1.0f / sqrtf(x * x + y * y + z * z + 1e-6f);
				size_t k = (size_t)iz * p2 + (size_t)iy * (size_t)period + (size_t)ix;
				gx_lat[k] = x * inv_l;
				gy_lat[k] = y * inv_l;
				gz_lat[k] = z * inv_l;
			}
		}
	}

	float scale = (float)period / (float)dim;
	for (uint32_t k = 0; k < dim; k++) {
		float p = ((float)k + 0.5f) * scale;
		float ip = floorf(p);
		float f = p - ip;
		uint32_t i0 = (uint32_t)((int32_t)ip) % period;
		uint32_t i1 = (i0 + 1u) % period;
		idx_tab[k * 2u]      = i0;
		idx_tab[k * 2u + 1u] = i1;
		tab[k * 3u]      = f;
		tab[k * 3u + 1u] = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
		tab[k * 3u + 2u] = 30.0f * f * f * (f * (f - 2.0f) + 1.0f);
	}

	const float gn = 0.72f;
	uint8_t *dst = out_rgba;
	for (uint32_t z = 0; z < dim; z++) {
		size_t sl0 = (size_t)idx_tab[z * 2u]      * p2;
		size_t sl1 = (size_t)idx_tab[z * 2u + 1u] * p2;
		float fz = tab[z * 3u];
		float uz = tab[z * 3u + 1u];
		float duz = tab[z * 3u + 2u];
		float fz1 = fz - 1.0f;
		for (uint32_t y = 0; y < dim; y++) {
			size_t r0 = (size_t)idx_tab[y * 2u]      * (size_t)period;
			size_t r1 = (size_t)idx_tab[y * 2u + 1u] * (size_t)period;
			float fy = tab[y * 3u];
			float uy = tab[y * 3u + 1u];
			float duy = tab[y * 3u + 2u];
			float fy1 = fy - 1.0f;
			size_t s00 = sl0 + r0;
			size_t s01 = sl0 + r1;
			size_t s10 = sl1 + r0;
			size_t s11 = sl1 + r1;
			for (uint32_t x = 0; x < dim; x++) {
				uint32_t ix0 = idx_tab[x * 2u];
				uint32_t ix1 = idx_tab[x * 2u + 1u];
				float fx = tab[x * 3u];
				float ux = tab[x * 3u + 1u];
				float dux = tab[x * 3u + 2u];
				float fx1 = fx - 1.0f;

				size_t c000 = s00 + ix0, c100 = s00 + ix1;
				size_t c010 = s01 + ix0, c110 = s01 + ix1;
				size_t c001 = s10 + ix0, c101 = s10 + ix1;
				size_t c011 = s11 + ix0, c111 = s11 + ix1;

				float v000 = gx_lat[c000] * fx  + gy_lat[c000] * fy  + gz_lat[c000] * fz;
				float v100 = gx_lat[c100] * fx1 + gy_lat[c100] * fy  + gz_lat[c100] * fz;
				float v010 = gx_lat[c010] * fx  + gy_lat[c010] * fy1 + gz_lat[c010] * fz;
				float v110 = gx_lat[c110] * fx1 + gy_lat[c110] * fy1 + gz_lat[c110] * fz;
				float v001 = gx_lat[c001] * fx  + gy_lat[c001] * fy  + gz_lat[c001] * fz1;
				float v101 = gx_lat[c101] * fx1 + gy_lat[c101] * fy  + gz_lat[c101] * fz1;
				float v011 = gx_lat[c011] * fx  + gy_lat[c011] * fy1 + gz_lat[c011] * fz1;
				float v111 = gx_lat[c111] * fx1 + gy_lat[c111] * fy1 + gz_lat[c111] * fz1;

				float vx00 = v000 + (v100 - v000) * ux;
				float vx10 = v010 + (v110 - v010) * ux;
				float vx01 = v001 + (v101 - v001) * ux;
				float vx11 = v011 + (v111 - v011) * ux;
				float vxy0 = vx00 + (vx10 - vx00) * uy;
				float vxy1 = vx01 + (vx11 - vx01) * uy;
				float val  = 0.5f + gn * (vxy0 + (vxy1 - vxy0) * uz);

				float gx00 = gx_lat[c000] + (gx_lat[c100] - gx_lat[c000]) * ux;
				float gx10 = gx_lat[c010] + (gx_lat[c110] - gx_lat[c010]) * ux;
				float gx01 = gx_lat[c001] + (gx_lat[c101] - gx_lat[c001]) * ux;
				float gx11 = gx_lat[c011] + (gx_lat[c111] - gx_lat[c011]) * ux;
				float gix  = (gx00 + (gx10 - gx00) * uy) + ((gx01 + (gx11 - gx01) * uy) - (gx00 + (gx10 - gx00) * uy)) * uz;

				float gy00 = gy_lat[c000] + (gy_lat[c100] - gy_lat[c000]) * ux;
				float gy10 = gy_lat[c010] + (gy_lat[c110] - gy_lat[c010]) * ux;
				float gy01 = gy_lat[c001] + (gy_lat[c101] - gy_lat[c001]) * ux;
				float gy11 = gy_lat[c011] + (gy_lat[c111] - gy_lat[c011]) * ux;
				float giy  = (gy00 + (gy10 - gy00) * uy) + ((gy01 + (gy11 - gy01) * uy) - (gy00 + (gy10 - gy00) * uy)) * uz;

				float gz00 = gz_lat[c000] + (gz_lat[c100] - gz_lat[c000]) * ux;
				float gz10 = gz_lat[c010] + (gz_lat[c110] - gz_lat[c010]) * ux;
				float gz01 = gz_lat[c001] + (gz_lat[c101] - gz_lat[c001]) * ux;
				float gz11 = gz_lat[c011] + (gz_lat[c111] - gz_lat[c011]) * ux;
				float giz  = (gz00 + (gz10 - gz00) * uy) + ((gz01 + (gz11 - gz01) * uy) - (gz00 + (gz10 - gz00) * uy)) * uz;

				float dx_0 = (v100 - v000) + ((v110 - v010) - (v100 - v000)) * uy;
				float dx_1 = (v101 - v001) + ((v111 - v011) - (v101 - v001)) * uy;
				float dvx  = gn * (gix + dux * (dx_0 + (dx_1 - dx_0) * uz));
				float dvy  = gn * (giy + duy * ((vx10 - vx00) + ((vx11 - vx01) - (vx10 - vx00)) * uz));
				float dvz  = gn * (giz + duz * (vxy1 - vxy0));

				dst[0] = nd_comp_quant_u8(val);
				dst[1] = nd_comp_quant_u8(dvx * 0.25f + 0.5f);
				dst[2] = nd_comp_quant_u8(dvy * 0.25f + 0.5f);
				dst[3] = nd_comp_quant_u8(dvz * 0.25f + 0.5f);
				dst += 4;
			}
		}
	}

	free(gx_lat);
	free(tab);
	free(idx_tab);
}

static inline void nd_comp_build_worley3d_points(float *pts_xyz, uint32_t cells, uint32_t seed)
{
	const float inv16 = 1.0f / 65535.0f;
	for (uint32_t iz = 0; iz < cells; iz++) {
		for (uint32_t iy = 0; iy < cells; iy++) {
			for (uint32_t ix = 0; ix < cells; ix++) {
				uint32_t h1 = nd_comp_chaff_hash3((int32_t)ix, (int32_t)iy, (int32_t)iz, seed);
				uint32_t h2 = nd_comp_chaff_hash3((int32_t)ix, (int32_t)iy, (int32_t)iz, seed ^ 0x9E3779B9u);
				size_t k = ((size_t)iz * (size_t)cells + (size_t)iy) * (size_t)cells + (size_t)ix;
				pts_xyz[k * 3u + 0u] = 0.12f + 0.76f * ((float)(h1 & 0xFFFFu) * inv16);
				pts_xyz[k * 3u + 1u] = 0.12f + 0.76f * ((float)(h1 >> 16u)    * inv16);
				pts_xyz[k * 3u + 2u] = 0.12f + 0.76f * ((float)(h2 & 0xFFFFu) * inv16);
			}
		}
	}
}

static inline float nd_comp_eval_worley3d_inv(const float *pts_xyz, uint32_t cells,
                                              float px, float py, float pz)
{
	uint32_t mask = cells - 1u;
	int32_t cx = (int32_t)floorf(px);
	int32_t cy = (int32_t)floorf(py);
	int32_t cz = (int32_t)floorf(pz);
	float fx = px - (float)cx;
	float fy = py - (float)cy;
	float fz = pz - (float)cz;
	float min_d2 = 4.0f;
	for (int32_t oz = -1; oz <= 1; oz++) {
		uint32_t nz = (uint32_t)(cz + oz) & mask;
		size_t sl = (size_t)nz * (size_t)cells;
		float bz = (float)oz - fz;
		for (int32_t oy = -1; oy <= 1; oy++) {
			uint32_t ny = (uint32_t)(cy + oy) & mask;
			size_t row = (sl + (size_t)ny) * (size_t)cells;
			float by = (float)oy - fy;
			for (int32_t ox = -1; ox <= 1; ox++) {
				uint32_t nx = (uint32_t)(cx + ox) & mask;
				const float *p = &pts_xyz[(row + (size_t)nx) * 3u];
				float dx = (float)ox + p[0] - fx;
				float dy = by + p[1];
				float dz = bz + p[2];
				float d2 = dx * dx + dy * dy + dz * dz;
				if (d2 < min_d2) min_d2 = d2;
			}
		}
	}
	float s = 1.0f - min_d2 * 0.96f;
	return (s <= 0.0f) ? 0.0f : ((s >= 1.0f) ? 1.0f : (s * s));
}

static inline void nd_comp_build_perlin3d_grads(float *g_xyz, uint32_t period, uint32_t seed)
{
	for (uint32_t iz = 0; iz < period; iz++) {
		for (uint32_t iy = 0; iy < period; iy++) {
			for (uint32_t ix = 0; ix < period; ix++) {
				uint32_t h1 = nd_comp_chaff_hash3((int32_t)ix, (int32_t)iy, (int32_t)iz, seed);
				uint32_t h2 = nd_comp_chaff_hash3((int32_t)ix, (int32_t)iy, (int32_t)iz, seed ^ 0x85EBCA6Bu);
				float x = (float)((int32_t)(h1 & 0xFFFFu) - 32768) * (1.0f / 32768.0f);
				float y = (float)((int32_t)(h1 >> 16u)    - 32768) * (1.0f / 32768.0f);
				float z = (float)((int32_t)(h2 & 0xFFFFu) - 32768) * (1.0f / 32768.0f);
				float inv_l = 1.0f / sqrtf(x * x + y * y + z * z + 1e-6f);
				size_t k = ((size_t)iz * (size_t)period + (size_t)iy) * (size_t)period + (size_t)ix;
				g_xyz[k * 3u + 0u] = x * inv_l;
				g_xyz[k * 3u + 1u] = y * inv_l;
				g_xyz[k * 3u + 2u] = z * inv_l;
			}
		}
	}
}

static inline float nd_comp_eval_perlin3d_periodic(const float *g_xyz, uint32_t period,
                                                   float px, float py, float pz)
{
	uint32_t mask = period - 1u;
	int32_t ix = (int32_t)floorf(px);
	int32_t iy = (int32_t)floorf(py);
	int32_t iz = (int32_t)floorf(pz);
	float fx = px - (float)ix, fy = py - (float)iy, fz = pz - (float)iz;
	float fx1 = fx - 1.0f, fy1 = fy - 1.0f, fz1 = fz - 1.0f;
	float ux = fx * fx * fx * (fx * (fx * 6.0f - 15.0f) + 10.0f);
	float uy = fy * fy * fy * (fy * (fy * 6.0f - 15.0f) + 10.0f);
	float uz = fz * fz * fz * (fz * (fz * 6.0f - 15.0f) + 10.0f);
	uint32_t x0 = (uint32_t)ix & mask, x1 = (x0 + 1u) & mask;
	uint32_t y0 = (uint32_t)iy & mask, y1 = (y0 + 1u) & mask;
	uint32_t z0 = (uint32_t)iz & mask, z1 = (z0 + 1u) & mask;
	size_t p = (size_t)period;
	size_t s00 = ((size_t)z0 * p + (size_t)y0) * p;
	size_t s01 = ((size_t)z0 * p + (size_t)y1) * p;
	size_t s10 = ((size_t)z1 * p + (size_t)y0) * p;
	size_t s11 = ((size_t)z1 * p + (size_t)y1) * p;
	const float *g000 = &g_xyz[(s00 + x0) * 3u], *g100 = &g_xyz[(s00 + x1) * 3u];
	const float *g010 = &g_xyz[(s01 + x0) * 3u], *g110 = &g_xyz[(s01 + x1) * 3u];
	const float *g001 = &g_xyz[(s10 + x0) * 3u], *g101 = &g_xyz[(s10 + x1) * 3u];
	const float *g011 = &g_xyz[(s11 + x0) * 3u], *g111 = &g_xyz[(s11 + x1) * 3u];
	float v000 = g000[0] * fx  + g000[1] * fy  + g000[2] * fz;
	float v100 = g100[0] * fx1 + g100[1] * fy  + g100[2] * fz;
	float v010 = g010[0] * fx  + g010[1] * fy1 + g010[2] * fz;
	float v110 = g110[0] * fx1 + g110[1] * fy1 + g110[2] * fz;
	float v001 = g001[0] * fx  + g001[1] * fy  + g001[2] * fz1;
	float v101 = g101[0] * fx1 + g101[1] * fy  + g101[2] * fz1;
	float v011 = g011[0] * fx  + g011[1] * fy1 + g011[2] * fz1;
	float v111 = g111[0] * fx1 + g111[1] * fy1 + g111[2] * fz1;
	float vx00 = v000 + (v100 - v000) * ux;
	float vx10 = v010 + (v110 - v010) * ux;
	float vx01 = v001 + (v101 - v001) * ux;
	float vx11 = v011 + (v111 - v011) * ux;
	float vxy0 = vx00 + (vx10 - vx00) * uy;
	float vxy1 = vx01 + (vx11 - vx01) * uy;
	float v = 0.5f + 0.85f * (vxy0 + (vxy1 - vxy0) * uz);
	return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

static inline void nd_comp_bake_cloud_shape3d_lut(uint8_t *out_rgba, uint32_t dim)
{
	if (!out_rgba || dim == 0u)
		return;
	float wpts4[4 * 4 * 4 * 3];
	float wpts8[8 * 8 * 8 * 3];
	float *wpts16  = (float *)malloc(16u * 16u * 16u * 3u * sizeof(float));
	float *pgrad16 = (float *)malloc(16u * 16u * 16u * 3u * sizeof(float));
	float pgrad4[4 * 4 * 4 * 3];
	float pgrad8[8 * 8 * 8 * 3];
	if (!wpts16 || !pgrad16) {
		free(wpts16);
		free(pgrad16);
		memset(out_rgba, 128, (size_t)dim * (size_t)dim * (size_t)dim * 4u);
		return;
	}
	nd_comp_build_worley3d_points(wpts4,    4u, 0x574F5234u);
	nd_comp_build_worley3d_points(wpts8,    8u, 0x574F5238u);
	nd_comp_build_worley3d_points(wpts16,  16u, 0x574F5236u);
	nd_comp_build_perlin3d_grads(pgrad4,    4u, 0x50455234u);
	nd_comp_build_perlin3d_grads(pgrad8,    8u, 0x50455238u);
	nd_comp_build_perlin3d_grads(pgrad16,  16u, 0x50455236u);

	float inv_d = 1.0f / (float)dim;
	uint8_t *dst = out_rgba;
	for (uint32_t z = 0; z < dim; z++) {
		float uz = ((float)z + 0.5f) * inv_d;
		for (uint32_t y = 0; y < dim; y++) {
			float uy = ((float)y + 0.5f) * inv_d;
			for (uint32_t x = 0; x < dim; x++) {
				float ux = ((float)x + 0.5f) * inv_d;
				float w4  = nd_comp_eval_worley3d_inv(wpts4,   4u, ux *  4.0f, uy *  4.0f, uz *  4.0f);
				float w8  = nd_comp_eval_worley3d_inv(wpts8,   8u, ux *  8.0f, uy *  8.0f, uz *  8.0f);
				float w16 = nd_comp_eval_worley3d_inv(wpts16, 16u, ux * 16.0f, uy * 16.0f, uz * 16.0f);
				float p4  = nd_comp_eval_perlin3d_periodic(pgrad4,   4u, ux *  4.0f, uy *  4.0f, uz *  4.0f);
				float p8  = nd_comp_eval_perlin3d_periodic(pgrad8,   8u, ux *  8.0f, uy *  8.0f, uz *  8.0f);
				float p16 = nd_comp_eval_perlin3d_periodic(pgrad16, 16u, ux * 16.0f, uy * 16.0f, uz * 16.0f);
				float perlin   = 0.50f * p4 + 0.32f * p8 + 0.18f * p16;
				float w_fbm_pw = 0.24f * w4 + 0.44f * w8 + 0.32f * w16;
				float pw_mix   = 0.62f * perlin + 0.38f * w_fbm_pw;
				float pw       = (pw_mix - 0.27f) * (1.0f / 0.44f);
				dst[0] = nd_comp_quant_u8(pw);
				dst[1] = nd_comp_quant_u8(w4);
				dst[2] = nd_comp_quant_u8(w8);
				dst[3] = nd_comp_quant_u8(w16);
				dst += 4;
			}
		}
	}
	free(pgrad16);
	free(wpts16);
}

static inline void nd_comp_downsample_rgba8_3d(const uint8_t *src, uint32_t src_dim, uint8_t *dst)
{
	if (!src || !dst || src_dim < 2u)
		return;
	uint32_t d = src_dim >> 1u;
	size_t s_row = (size_t)src_dim * 4u;
	size_t s_sl  = (size_t)src_dim * s_row;
	for (uint32_t z = 0; z < d; z++) {
		const uint8_t *z0 = src + (size_t)(z * 2u) * s_sl;
		const uint8_t *z1 = z0 + s_sl;
		for (uint32_t y = 0; y < d; y++) {
			const uint8_t *y00 = z0 + (size_t)(y * 2u) * s_row;
			const uint8_t *y01 = y00 + s_row;
			const uint8_t *y10 = z1 + (size_t)(y * 2u) * s_row;
			const uint8_t *y11 = y10 + s_row;
			for (uint32_t x = 0; x < d; x++) {
				size_t xo = (size_t)(x * 2u) * 4u;
				for (uint32_t c = 0; c < 4u; c++) {
					uint32_t sum = (uint32_t)y00[xo + c] + (uint32_t)y00[xo + 4u + c]
					             + (uint32_t)y01[xo + c] + (uint32_t)y01[xo + 4u + c]
					             + (uint32_t)y10[xo + c] + (uint32_t)y10[xo + 4u + c]
					             + (uint32_t)y11[xo + c] + (uint32_t)y11[xo + 4u + c];
					*dst++ = (uint8_t)((sum + 4u) >> 3u);
				}
			}
		}
	}
}

/* =========================================================================
 * 2. 3D Botanical / Mineral / Prop Mesh Template Builder
 * ========================================================================= */

static inline void
nd_comp_stone_spec_canonical_params(unsigned idx, uint16_t *out_w, uint16_t *out_h, unsigned *out_gen_sp)
{
	uint16_t w = 28, h = 24;
	unsigned gen = 34;
	switch (idx) {
	case 0:  w = 20; h = 16; gen = 28; break;
	case 1:  w = 48; h = 38; gen = 45; break;
	case 2:  w = 30; h = 24; gen = 36; break;
	case 3:  w = 32; h = 26; gen = 37; break;
	case 4:  w = 18; h = 14; gen = 22; break;
	case 5:  w = 28; h = 24; gen = 14; break;
	case 6:  w = 28; h = 24; gen = 16; break;
	case 7:  w = 26; h = 26; gen = 3;  break;
	case 8:  w = 28; h = 28; gen = 1;  break;
	case 9:  w = 18; h = 22; gen = 0;  break;
	case 10: w = 18; h = 22; gen = 2;  break;
	case 11: w = 18; h = 16; gen = 15; break;
	case 12: w = 18; h = 16; gen = 13; break;
	case 13: w = 18; h = 16; gen = 19; break;
	case 14: w = 28; h = 24; gen = 20; break;
	case 15: w = 48; h = 38; gen = 46; break;
	case 16: w = 30; h = 24; gen = 38; break;
	case 17: w = 44; h = 34; gen = 47; break;
	case 18: w = 18; h = 14; gen = 26; break;
	case 19: w = 28; h = 24; gen = 12; break;
	case 20: w = 26; h = 26; gen = 5;  break;
	case 21: w = 28; h = 28; gen = 7;  break;
	case 22: w = 28; h = 24; gen = 18; break;
	case 23: w = 18; h = 18; gen = 9;  break;
	case 24: w = 18; h = 16; gen = 11; break;
	case 25: w = 18; h = 22; gen = 4;  break;
	case 26: w = 18; h = 18; gen = 8;  break;
	case 27: w = 18; h = 22; gen = 6;  break;
	case 28: w = 18; h = 16; gen = 17; break;
	case 29: w = 20; h = 20; gen = 10; break;
	case 30: w = 32; h = 26; gen = 39; break;
	case 31: w = 24; h = 18; gen = 27; break;
	case 32: w = 30; h = 24; gen = 35; break;
	case 33: w = 18; h = 14; gen = 22; break;
	case 34: w = 24; h = 18; gen = 25; break;
	case 35: w = 22; h = 18; gen = 29; break;
	case 36: w = 46; h = 36; gen = 43; break;
	case 37: w = 18; h = 14; gen = 21; break;
	case 38: w = 34; h = 28; gen = 42; break;
	case 39: w = 48; h = 40; gen = 50; break;
	case 40: w = 46; h = 38; gen = 49; break;
	case 41: w = 30; h = 24; gen = 41; break;
	case 42: w = 22; h = 16; gen = 23; break;
	case 43: w = 30; h = 24; gen = 32; break;
	case 44: w = 48; h = 38; gen = 48; break;
	case 45: w = 26; h = 20; gen = 31; break;
	case 46: w = 22; h = 18; gen = 30; break;
	case 47: w = 32; h = 24; gen = 39; break;
	case 48: w = 30; h = 24; gen = 34; break;
	case 49: w = 44; h = 34; gen = 43; break;
	case 50: w = 18; h = 14; gen = 24; break;
	default: break;
	}
	*out_w = w;
	*out_h = h;
	*out_gen_sp = gen;
}

static inline void
nd_comp_mesh3d_build_template(nd_mesh3d_builder_t *b, uint16_t mid, nd_mesh3d_slice_t *out_slice)
{
	if (!b || !out_slice)
		return;
	memset(out_slice, 0, sizeof(*out_slice));
	if (mid >= ND_MESH3D_PLANT_BASE && mid < ND_MESH3D_PLANT_BASE + ND_MESH3D_PLANT_COUNT) {
		unsigned off = (unsigned)(mid - ND_MESH3D_PLANT_BASE);
		unsigned sp  = off >> 3u;
		unsigned big = (off >> 2u) & 1u;
		unsigned var = off & 3u;
		float age_norm = nd_seven_plant_slot_age(sp, big, var);
		nd_m3d_build_plant_at_age(b, sp, age_norm, (int)var,
		                          0xB07A0u + sp * 97u, big ? 0u : 1u, out_slice);
	} else if (mid >= ND_MESH3D_STONE_BASE && mid < ND_MESH3D_STONE_BASE + ND_MESH3D_STONE_COUNT) {
		unsigned idx = (unsigned)(mid - ND_MESH3D_STONE_BASE);
		uint16_t sw = 28, sh = 24;
		unsigned gen_sp = 0;
		nd_comp_stone_spec_canonical_params(idx, &sw, &sh, &gen_sp);
		nd_m3d_build_stone_spec(b, gen_sp, sw, sh, out_slice);
	} else if (mid >= ND_MESH3D_MEADOW_BASE && mid < ND_MESH3D_MEADOW_BASE + ND_MESH3D_MEADOW_COUNT) {
		nd_m3d_build_meadow_clump(b, (unsigned)(mid - ND_MESH3D_MEADOW_BASE), out_slice);
	} else if (mid >= ND_MESH3D_UNDERSTORY_BASE && mid < ND_MESH3D_UNDERSTORY_BASE + ND_MESH3D_UNDERSTORY_COUNT) {
		nd_m3d_build_understory_prop(b, (unsigned)(mid - ND_MESH3D_UNDERSTORY_BASE), out_slice);
	} else if (mid >= ND_MESH3D_SHRUB_BASE && mid < ND_MESH3D_SHRUB_BASE + ND_MESH3D_SHRUB_COUNT) {
		nd_m3d_build_shrub_prop(b, (unsigned)(mid - ND_MESH3D_SHRUB_BASE), out_slice);
	} else if (mid >= ND_MESH3D_GEOBREAK_BASE && mid < ND_MESH3D_GEOBREAK_BASE + ND_MESH3D_GEOBREAK_COUNT) {
		nd_m3d_build_geobreak_prop(b, (unsigned)(mid - ND_MESH3D_GEOBREAK_BASE), out_slice);
	} else if (mid >= ND_MESH3D_PLANT_LOD1_BASE && mid < ND_MESH3D_PLANT_LOD1_BASE + ND_MESH3D_PLANT_LOD1_COUNT) {
		unsigned off = (unsigned)(mid - ND_MESH3D_PLANT_LOD1_BASE);
		unsigned sp  = off >> 1u;
		unsigned big = off & 1u;
		float age_norm = nd_seven_plant_slot_age(sp, big, 2u);
		nd_m3d_build_plant_at_age(b, sp, age_norm, 2, 0xB07A0u + sp * 97u, 1u, out_slice);
	}
}

static inline uint8_t
nd_comp_mesh3d_slice_is_opaque(const nd_mesh3d_vert_t *verts, uint32_t vert_count,
                               const nd_mesh3d_slice_t *sl)
{
	if (!verts || !sl || sl->vert_count == 0u || sl->idx_count == 0u)
		return 0u;
	uint32_t v0 = sl->first_vert;
	uint32_t v1 = v0 + sl->vert_count;
	if (v1 > vert_count)
		v1 = vert_count;
	for (uint32_t vi = v0; vi < v1; vi++) {
		float mat = verts[vi].col[3];
		if (mat >= 0.195f && mat <= 0.425f)
			return 0u;
	}
	return 1u;
}

/* =========================================================================
 * 3. World-Scale 2-Cascade Terrain Horizon Ring Compute
 * ========================================================================= */

static inline void nd_comp_horiz_sample_row_span(float *dst_row, int ix0, int ix1,
                                                 float x0, float texel_wu, int32_t ry,
                                                 uint16_t world_id, int32_t step_q16,
                                                 float sea_level)
{
	const float inv_rw = 1.0f / (float)ND_FIELD_ROOM_W;
	int32_t ry4[4] = { ry, ry, ry, ry };
	for (int ix = ix0; ix < ix1; ix += 4) {
		int32_t rx4[4], h4[4];
		int count = ix1 - ix;
		if (count > 4) count = 4;
		for (int k = 0; k < 4; k++) {
			int idx = (k < count) ? (ix + k) : (ix + count - 1);
			float wx = x0 + (float)idx * texel_wu;
			rx4[k] = (int32_t)floorf((wx - 80.0f) * inv_rw + 0.5f);
		}
		nd_field_room_hyp_coarse_4x(world_id, step_q16, rx4, ry4, h4);
		for (int k = 0; k < count; k++) {
			float h = (float)h4[k];
			if (sea_level > -900.0f && h < sea_level)
				h = sea_level;
			dst_row[ix + k] = h;
		}
	}
}

static inline void nd_comp_horizon_sample_field(nd_seven_horizon_ring_t *ring,
                                                uint16_t world_id,
                                                float sea_level,
                                                float cx, float cy, float half_wu)
{
	if (!ring || half_wu <= 0.0f)
		return;
	const int N = ND_TERR_HORIZ_RES;
	nd_planet_scale_t ps = nd_field_get_planet_scale();
	uint32_t epoch = nd_field_get_planet_epoch();
	float texel_wu = (2.0f * half_wu) / (float)(N - 1);
	int32_t step_q16 = 0;
	if (texel_wu >= 2048.0f) {
		double sq = (double)texel_wu * 65536.0;
		if (sq > 2000000000.0) sq = 2000000000.0;
		step_q16 = (int32_t)sq;
	}
	float x0 = cx - half_wu;
	float y0 = cy - half_wu;
	const float inv_rh = 1.0f / (float)ND_FIELD_ROOM_H;

	bool did_scroll = false;
	if (ring->height_valid &&
	    ring->world_id == world_id &&
	    ring->planet_epoch == epoch &&
	    ring->half_wu == half_wu &&
	    ring->sea_level == sea_level) {
		float dx_tex = (cx - ring->cx) / texel_wu;
		float dy_tex = (cy - ring->cy) / texel_wu;
		int sx = (int)floorf(dx_tex + 0.5f);
		int sy = (int)floorf(dy_tex + 0.5f);
		if (fabsf(dx_tex - (float)sx) < 1e-3f &&
		    fabsf(dy_tex - (float)sy) < 1e-3f &&
		    sx > -N && sx < N && sy > -N && sy < N) {
			did_scroll = true;
			if (sx != 0 || sy != 0) {
				int keep_x0 = (sx < 0) ? -sx : 0;
				int keep_x1 = (sx > 0) ? (N - sx) : N;
				int keep_y0 = (sy < 0) ? -sy : 0;
				int keep_y1 = (sy > 0) ? (N - sy) : N;
				int keep_w = keep_x1 - keep_x0;
				float *H = ring->height_wu;
				if (keep_w > 0 && keep_y1 > keep_y0) {
					if (sy >= 0) {
						for (int iy = keep_y0; iy < keep_y1; iy++) {
							memmove(&H[iy * N + keep_x0],
							        &H[(iy + sy) * N + (keep_x0 + sx)],
							        (size_t)keep_w * sizeof(float));
						}
					} else {
						for (int iy = keep_y1 - 1; iy >= keep_y0; iy--) {
							memmove(&H[iy * N + keep_x0],
							        &H[(iy + sy) * N + (keep_x0 + sx)],
							        (size_t)keep_w * sizeof(float));
						}
					}
				}
				for (int iy = 0; iy < keep_y0; iy++) {
					float wy = y0 + (float)iy * texel_wu;
					int32_t ry = (int32_t)floorf((64.0f - wy) * inv_rh + 0.5f);
					nd_comp_horiz_sample_row_span(H + iy * N, 0, N, x0, texel_wu, ry, world_id, step_q16, sea_level);
				}
				for (int iy = keep_y1; iy < N; iy++) {
					float wy = y0 + (float)iy * texel_wu;
					int32_t ry = (int32_t)floorf((64.0f - wy) * inv_rh + 0.5f);
					nd_comp_horiz_sample_row_span(H + iy * N, 0, N, x0, texel_wu, ry, world_id, step_q16, sea_level);
				}
				if (keep_x0 > 0 || keep_x1 < N) {
					for (int iy = keep_y0; iy < keep_y1; iy++) {
						float wy = y0 + (float)iy * texel_wu;
						int32_t ry = (int32_t)floorf((64.0f - wy) * inv_rh + 0.5f);
						if (keep_x0 > 0)
							nd_comp_horiz_sample_row_span(H + iy * N, 0, keep_x0, x0, texel_wu, ry, world_id, step_q16, sea_level);
						if (keep_x1 < N)
							nd_comp_horiz_sample_row_span(H + iy * N, keep_x1, N, x0, texel_wu, ry, world_id, step_q16, sea_level);
					}
				}
			}
		}
	}

	if (!did_scroll) {
		for (int iy = 0; iy < N; iy++) {
			float wy = y0 + (float)iy * texel_wu;
			int32_t ry = (int32_t)floorf((64.0f - wy) * inv_rh + 0.5f);
			nd_comp_horiz_sample_row_span(ring->height_wu + iy * N, 0, N, x0, texel_wu, ry, world_id, step_q16, sea_level);
		}
	}

	float h_min = 1e30f;
	float h_max = -1e30f;
	for (int i = 0; i < N * N; i++) {
		float h = ring->height_wu[i];
		if (h < h_min) h_min = h;
		if (h > h_max) h_max = h;
	}

	ring->cx = cx;
	ring->cy = cy;
	ring->half_wu = half_wu;
	ring->base_z_wu = floorf(0.5f * (h_min + h_max) + 0.5f);
	ring->wu_per_meter = (ps.wu_per_meter > 1.0f) ? ps.wu_per_meter : ND_FIELD_WU_PER_METER;
	ring->sea_level = sea_level;
	ring->world_id = world_id;
	ring->planet_epoch = epoch;
	ring->height_valid = 1u;
	ring->valid = 0u;
}

static inline void nd_comp_horizon_compute_sky_vis(nd_seven_horizon_ring_t *ring)
{
	if (!ring || !ring->height_valid || ring->half_wu <= 0.0f)
		return;
	const int N = ND_TERR_HORIZ_RES;
	const float texel_wu = (2.0f * ring->half_wu) / (float)(N - 1);
	static const int k_dx[8] = {  1,  1,  0, -1, -1, -1,  0,  1 };
	static const int k_dy[8] = {  0,  1,  1,  1,  0, -1, -1, -1 };
	static const float k_dscale[8] = {
		1.0f, 1.41421356f, 1.0f, 1.41421356f,
		1.0f, 1.41421356f, 1.0f, 1.41421356f
	};
	static const int k_rad[6] = { 1, 2, 4, 8, 16, 32 };

	float inv_dist[8][6];
	int step_off[8];
	for (int d = 0; d < 8; d++) {
		step_off[d] = k_dy[d] * N + k_dx[d];
		for (int s = 0; s < 6; s++)
			inv_dist[d][s] = 1.0f / ((float)k_rad[s] * k_dscale[d] * texel_wu);
	}

	const float *H = ring->height_wu;
	float *SVF = ring->sky_vis;
	const int G = (N / 2) + 1;

	for (int gy = 0; gy < G; gy++) {
		int iy = (gy < G - 1) ? (gy * 2) : (N - 1);
		bool y_inner = (iy >= 32 && iy <= N - 33);
		int row_off = iy * N;
		for (int gx = 0; gx < G; gx++) {
			int ix = (gx < G - 1) ? (gx * 2) : (N - 1);
			int cidx = row_off + ix;
			float hc = H[cidx];
			float sum = 0.0f;
			if (y_inner && ix >= 32 && ix <= N - 33) {
				for (int d = 0; d < 8; d++) {
					int st = step_off[d];
					const float *id = inv_dist[d];
					float m = 0.0f;
					float t0 = (H[cidx + st     ] - hc) * id[0]; if (t0 > m) m = t0;
					float t1 = (H[cidx + st *  2] - hc) * id[1]; if (t1 > m) m = t1;
					float t2 = (H[cidx + st *  4] - hc) * id[2]; if (t2 > m) m = t2;
					float t3 = (H[cidx + st *  8] - hc) * id[3]; if (t3 > m) m = t3;
					float t4 = (H[cidx + st * 16] - hc) * id[4]; if (t4 > m) m = t4;
					float t5 = (H[cidx + st * 32] - hc) * id[5]; if (t5 > m) m = t5;
					sum += 1.0f / (1.0f + m * m);
				}
			} else {
				for (int d = 0; d < 8; d++) {
					float m = 0.0f;
					int dx = k_dx[d];
					int dy = k_dy[d];
					const float *id = inv_dist[d];
					for (int s = 0; s < 6; s++) {
						int r = k_rad[s];
						int nx = ix + dx * r;
						int ny = iy + dy * r;
						if (nx < 0 || nx >= N || ny < 0 || ny >= N)
							break;
						float t = (H[ny * N + nx] - hc) * id[s];
						if (t > m) m = t;
					}
					sum += 1.0f / (1.0f + m * m);
				}
			}
			float svf = sum * 0.125f;
			if (svf < 0.25f) svf = 0.25f;
			else if (svf > 1.0f) svf = 1.0f;
			SVF[cidx] = svf;
		}
		for (int ix = 1; ix < N - 1; ix += 2)
			SVF[row_off + ix] = 0.5f * (SVF[row_off + ix - 1] + SVF[row_off + ix + 1]);
	}

	for (int iy = 1; iy < N - 1; iy += 2) {
		float *dst = SVF + iy * N;
		const float *r0 = SVF + (iy - 1) * N;
		const float *r1 = SVF + (iy + 1) * N;
		for (int ix = 0; ix < N; ix++)
			dst[ix] = 0.5f * (r0[ix] + r1[ix]);
	}
}

static inline bool nd_comp_horiz_sample_ring_zocc(const nd_seven_horizon_ring_t *ring,
                                                  float wx, float wy,
                                                  float *out_z_occ, float *out_dist)
{
	if (!ring || !ring->valid || ring->half_wu <= 0.0f)
		return false;
	const int N = ND_TERR_HORIZ_RES;
	float u = (wx - (ring->cx - ring->half_wu)) / (2.0f * ring->half_wu);
	float v = (wy - (ring->cy - ring->half_wu)) / (2.0f * ring->half_wu);
	if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f)
		return false;
	float fx = u * (float)(N - 1);
	float fy = v * (float)(N - 1);
	int ix0 = (int)floorf(fx);
	int iy0 = (int)floorf(fy);
	if (ix0 < 0) ix0 = 0; else if (ix0 >= N - 1) ix0 = N - 2;
	if (iy0 < 0) iy0 = 0; else if (iy0 >= N - 1) iy0 = N - 2;
	float tx = fx - (float)ix0;
	float ty = fy - (float)iy0;
	int i00 = iy0 * N + ix0;
	int i10 = i00 + 1;
	int i01 = i00 + N;
	int i11 = i01 + 1;
	float z0 = ring->z_occ_wu[i00] + (ring->z_occ_wu[i10] - ring->z_occ_wu[i00]) * tx;
	float z1 = ring->z_occ_wu[i01] + (ring->z_occ_wu[i11] - ring->z_occ_wu[i01]) * tx;
	float d0 = ring->caster_dist[i00] + (ring->caster_dist[i10] - ring->caster_dist[i00]) * tx;
	float d1 = ring->caster_dist[i01] + (ring->caster_dist[i11] - ring->caster_dist[i01]) * tx;
	*out_z_occ = z0 + (z1 - z0) * ty;
	*out_dist  = d0 + (d1 - d0) * ty;
	return true;
}

static inline void nd_comp_horizon_sweep_sun(nd_seven_horizon_ring_t *ring,
                                             const float sun_local[3],
                                             const nd_seven_horizon_ring_t *far_seed)
{
	if (!ring || !ring->height_valid || !sun_local || ring->half_wu <= 0.0f)
		return;
	const int N = ND_TERR_HORIZ_RES;
	const float *H = ring->height_wu;
	float *Z = ring->z_occ_wu;
	float *D = ring->caster_dist;

	float lx = sun_local[0];
	float ly = sun_local[1];
	float lz = sun_local[2];
	ring->sun_local[0] = lx;
	ring->sun_local[1] = ly;
	ring->sun_local[2] = lz;

	float h_len = sqrtf(lx * lx + ly * ly);
	if (lz <= -0.10f || h_len < 1e-4f) {
		for (int i = 0; i < N * N; i++) {
			Z[i] = H[i] - 1000.0f;
			D[i] = 0.0f;
		}
		ring->valid = 1u;
		return;
	}

	float eff_lz = (lz > 0.06f) ? lz : 0.06f;
	float ux = lx / h_len;
	float uy = ly / h_len;
	float tan_sun = eff_lz / h_len;
	float texel_wu = (2.0f * ring->half_wu) / (float)(N - 1);
	float x0 = ring->cx - ring->half_wu;
	float y0 = ring->cy - ring->half_wu;
	bool has_seed = (far_seed && far_seed->valid && far_seed->half_wu > 0.0f);

	if (fabsf(ux) >= fabsf(uy)) {
		int step_x = (ux >= 0.0f) ? -1 : 1;
		int ix_start = (ux >= 0.0f) ? (N - 1) : 0;
		float slope_y = uy / fabsf(ux);
		float ds_wu = texel_wu * sqrtf(1.0f + slope_y * slope_y);
		float drop_wu = ds_wu * tan_sun;

		float wx_b = x0 + (float)ix_start * texel_wu;
		for (int iy = 0; iy < N; iy++) {
			int cur = iy * N + ix_start;
			float wy_b = y0 + (float)iy * texel_wu;
			float fz = 0.0f, fd = 0.0f;
			if (has_seed && nd_comp_horiz_sample_ring_zocc(far_seed, wx_b, wy_b, &fz, &fd)) {
				Z[cur] = fz;
				D[cur] = fd;
			} else {
				Z[cur] = H[cur] - drop_wu;
				D[cur] = 0.0f;
			}
		}

		for (int step = 1; step < N; step++) {
			int ix = ix_start + step * step_x;
			int ix_up = ix - step_x;
			float wx_up = x0 + (float)ix_up * texel_wu;
			for (int iy = 0; iy < N; iy++) {
				int cur = iy * N + ix;
				float fy_up = (float)iy + slope_y;
				if (fy_up < 0.0f || fy_up > (float)(N - 1)) {
					float wy_up = y0 + fy_up * texel_wu;
					float fz = 0.0f, fd = 0.0f;
					if (has_seed && nd_comp_horiz_sample_ring_zocc(far_seed, wx_up, wy_up, &fz, &fd)) {
						Z[cur] = fz - drop_wu;
						D[cur] = fd + ds_wu;
					} else {
						Z[cur] = H[cur] - drop_wu;
						D[cur] = 0.0f;
					}
					continue;
				}
				int iy0 = (int)floorf(fy_up);
				float frac = fy_up - (float)iy0;
				int iy1 = (iy0 + 1 < N) ? (iy0 + 1) : (N - 1);
				int i0 = iy0 * N + ix_up;
				int i1 = iy1 * N + ix_up;
				float h_up = H[i0] + (H[i1] - H[i0]) * frac;
				float o_up = Z[i0] + (Z[i1] - Z[i0]) * frac;
				float d_up = D[i0] + (D[i1] - D[i0]) * frac;
				if (h_up >= o_up) {
					Z[cur] = h_up - drop_wu;
					D[cur] = ds_wu;
				} else {
					Z[cur] = o_up - drop_wu;
					D[cur] = d_up + ds_wu;
				}
			}
		}
	} else {
		int step_y = (uy >= 0.0f) ? -1 : 1;
		int iy_start = (uy >= 0.0f) ? (N - 1) : 0;
		float slope_x = ux / fabsf(uy);
		float ds_wu = texel_wu * sqrtf(1.0f + slope_x * slope_x);
		float drop_wu = ds_wu * tan_sun;

		float wy_b = y0 + (float)iy_start * texel_wu;
		for (int ix = 0; ix < N; ix++) {
			int cur = iy_start * N + ix;
			float wx_b = x0 + (float)ix * texel_wu;
			float fz = 0.0f, fd = 0.0f;
			if (has_seed && nd_comp_horiz_sample_ring_zocc(far_seed, wx_b, wy_b, &fz, &fd)) {
				Z[cur] = fz;
				D[cur] = fd;
			} else {
				Z[cur] = H[cur] - drop_wu;
				D[cur] = 0.0f;
			}
		}

		for (int step = 1; step < N; step++) {
			int iy = iy_start + step * step_y;
			int iy_up = iy - step_y;
			float wy_up = y0 + (float)iy_up * texel_wu;
			for (int ix = 0; ix < N; ix++) {
				int cur = iy * N + ix;
				float fx_up = (float)ix + slope_x;
				if (fx_up < 0.0f || fx_up > (float)(N - 1)) {
					float wx_up = x0 + fx_up * texel_wu;
					float fz = 0.0f, fd = 0.0f;
					if (has_seed && nd_comp_horiz_sample_ring_zocc(far_seed, wx_up, wy_up, &fz, &fd)) {
						Z[cur] = fz - drop_wu;
						D[cur] = fd + ds_wu;
					} else {
						Z[cur] = H[cur] - drop_wu;
						D[cur] = 0.0f;
					}
					continue;
				}
				int ix0 = (int)floorf(fx_up);
				float frac = fx_up - (float)ix0;
				int ix1 = (ix0 + 1 < N) ? (ix0 + 1) : (N - 1);
				int i0 = iy_up * N + ix0;
				int i1 = iy_up * N + ix1;
				float h_up = H[i0] + (H[i1] - H[i0]) * frac;
				float o_up = Z[i0] + (Z[i1] - Z[i0]) * frac;
				float d_up = D[i0] + (D[i1] - D[i0]) * frac;
				if (h_up >= o_up) {
					Z[cur] = h_up - drop_wu;
					D[cur] = ds_wu;
				} else {
					Z[cur] = o_up - drop_wu;
					D[cur] = d_up + ds_wu;
				}
			}
		}
	}

	ring->valid = 1u;
}

static inline void nd_comp_horizon_pack_rgba(const nd_seven_horizon_ring_t *ring,
                                             const float sun_local[3],
                                             float *out_rgba)
{
	if (!ring || !out_rgba)
		return;
	const int N = ND_TERR_HORIZ_RES;
	float wpm = (ring->wu_per_meter > 1.0f) ? ring->wu_per_meter : ND_FIELD_WU_PER_METER;
	float inv_wpm = 1.0f / wpm;
	float texel_m = ((2.0f * ring->half_wu) / (float)(N - 1)) * inv_wpm;
	float h_len = sun_local ? sqrtf(sun_local[0] * sun_local[0] + sun_local[1] * sun_local[1]) : 1.0f;
	float eff_lz = (sun_local && sun_local[2] > 0.06f) ? sun_local[2] : 0.06f;
	float tan_sun = (h_len > 1e-4f) ? (eff_lz / h_len) : 10.0f;
	float tan_c = (tan_sun < 2.0f) ? tan_sun : 2.0f;
	float bias_m = fmaxf(0.25f, fminf(40.0f, texel_m * 0.04f * tan_c));
	float min_pen_m = texel_m * 0.14f + 0.35f;

	for (int i = 0; i < N * N; i++) {
		float z_rel_m = (ring->z_occ_wu[i] - ring->base_z_wu) * inv_wpm;
		float svf = ring->sky_vis[i];
		if (svf < 0.25f) svf = 0.25f;
		else if (svf > 1.0f) svf = 1.0f;
		float dist_m = ring->caster_dist[i] * inv_wpm;
		float pen_m = fmaxf(min_pen_m, dist_m * 0.011f + texel_m * 0.08f);
		if (pen_m > 400.0f) pen_m = 400.0f;
		out_rgba[i * 4 + 0] = z_rel_m;
		out_rgba[i * 4 + 1] = svf;
		out_rgba[i * 4 + 2] = pen_m;
		out_rgba[i * 4 + 3] = bias_m;
	}
}

/* =========================================================================
 * 4. Terrain Chunk Sample Packing (Canonical Areole Sampler)
 * ========================================================================= */

static inline uint32_t nd_comp_rgb(int r, int g, int b)
{
	return 0xFF000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r);
}

static inline uint32_t nd_comp_biome_base_rgb(unsigned biome)
{
	switch (biome) {
	case 0:  return nd_comp_rgb( 64, 156, 196);
	case 1:  return nd_comp_rgb(244, 249, 255);
	case 2:  return nd_comp_rgb(134, 140, 126);
	case 3:  return nd_comp_rgb( 88, 148, 106);
	case 4:  return nd_comp_rgb(178, 132,  86);
	case 5:  return nd_comp_rgb( 58, 108,  94);
	case 6:  return nd_comp_rgb(176, 162, 132);
	case 7:  return nd_comp_rgb(148, 136,  88);
	case 8:  return nd_comp_rgb( 64, 108,  78);
	case 9:  return nd_comp_rgb( 58,  94,  76);
	case 10: return nd_comp_rgb(106, 148,  72);
	case 11: return nd_comp_rgb( 92, 136,  74);
	case 12: return nd_comp_rgb(116, 134,  68);
	case 13: return nd_comp_rgb( 52, 112,  68);
	case 14: return nd_comp_rgb(218, 184, 126);
	case 15: return nd_comp_rgb(198, 152,  72);
	case 16: return nd_comp_rgb(142, 140,  68);
	case 17: return nd_comp_rgb( 46, 114,  52);
	case 18: return nd_comp_rgb( 54,  48,  52);
	default: {
		ndw_ground_t g = ndw_biome_style(biome);
		int r, gg, b;
		switch (g.kind) {
		case NDW_G_WATER:
		case NDW_G_SHALLOW_WATER:
		case NDW_G_SAND:   r = 226; gg = 200; b = 140; break;
		case NDW_G_SNOW:   r = 248; gg = 252; b = 255; break;
		case NDW_G_TUNDRA: r = 136; gg = 142; b = 132; break;
		case NDW_G_ASH:    r = 54;  gg = 48;  b = 52;  break;
		default:           r = 78;  gg = 128; b = 60;  break;
		}
		r = r * g.r / 128; gg = gg * g.g / 128; b = b * g.b / 128;
		if (r > 255) r = 255;
		if (gg > 255) gg = 255;
		if (b > 255) b = 255;
		return nd_comp_rgb(r, gg, b);
	}
	}
}

static inline uint32_t nd_comp_blend_rgb(uint32_t c1, uint32_t c2, int alpha)
{
	if (alpha <= 0) return c1;
	if (alpha >= 255) return c2;
	uint32_t rb1 = c1 & 0x00FF00FFu;
	uint32_t g1  = c1 & 0x0000FF00u;
	uint32_t rb2 = c2 & 0x00FF00FFu;
	uint32_t g2  = c2 & 0x0000FF00u;
	uint32_t rb = (rb1 + (((rb2 - rb1) * (uint32_t)alpha) >> 8)) & 0x00FF00FFu;
	uint32_t g  = (g1  + (((g2  - g1 ) * (uint32_t)alpha) >> 8)) & 0x0000FF00u;
	return rb | g;
}

static inline void nd_comp_pack_field_sample(uint16_t world, uint8_t level,
                                             int32_t wx, int32_t wy, int16_t base_wl,
                                             const nd_field_sample_t *pfs, ar_sample_t *out)
{
	(void)level;
	nd_field_sample_t fs = *pfs;
	uint8_t water_depth = fs.is_water ? (uint8_t)(fs.depth > 255 ? 255 : fs.depth) : 0;

	out->val = fs.elevation_q12_4;
	out->attr[0] = fs.bio;
	out->attr[1] = fs.bio2;
	out->attr[2] = fs.blend;
	out->attr[3] = water_depth;
	out->attr[4] = 0;
	out->attr[5] = 0;
	out->attr[6] = 0;
	out->attr[7] = 0;
	int16_t eff_wl = fs.water_level;
	bool eff_is_water = fs.is_water;
	int32_t eff_depth = eff_is_water ? ((int32_t)eff_wl - (fs.elevation_q12_4 >> 4)) : 0;
	if (eff_depth < 0) eff_depth = 0;
	out->attr[3] = (uint8_t)(eff_depth > 255 ? 255 : eff_depth);
	out->attr[6] = 0;
	int32_t shore_ceil_q12_4 = ((int32_t)eff_wl + 4) << 4;
	uint8_t flags = (eff_depth > 0 || (int32_t)fs.elevation_q12_4 <= shore_ceil_q12_4) ? 1u : 0u;
	if (fs.water_level > base_wl)
		flags |= 2u;
	out->flags = flags;
	if (flags) {
		uint16_t wl_u16 = (uint16_t)eff_wl;
		out->attr[4] = (uint8_t)(wl_u16 & 0xFFu);
		out->attr[5] = (uint8_t)(wl_u16 >> 8);
	}

	uint32_t c1 = nd_comp_biome_base_rgb(fs.bio);
	uint32_t c2 = nd_comp_biome_base_rgb(fs.bio2);
	uint8_t blend = fs.blend;
	if (blend > 0 && fs.bio != fs.bio2) {
		static _CHAFF_TLS noise_wcache_t s_eco_c5, s_eco_c3;
		int16_t p_eco[2] = { (int16_t)wy, (int16_t)wx };
		uint32_t n_meso = noise_wpoint_c(&s_eco_c5, p_eco, 5, 8, 0x45434F31u ^ world, 2, NOISE_FADE5) >> 16;
		uint32_t n_loc  = noise_wpoint_c(&s_eco_c3, p_eco, 3, 8, 0x45434F32u ^ world, 2, NOISE_FADE5) >> 16;
		int32_t eco_jitter = ((int32_t)n_meso - 128) + (((int32_t)n_loc - 128) >> 1) - ((int32_t)fs.fine_elev * 2);
		int32_t span = (blend <= 128) ? 128 : 252;
		int32_t env_w = (int32_t)blend * (span - (int32_t)blend);
		if (env_w > 4096) env_w = 4096;
		int32_t mod_blend = (int32_t)blend + ((eco_jitter * env_w) >> 11);
		if (mod_blend < 2) mod_blend = 2;
		if (mod_blend > span - 2) mod_blend = span - 2;
		blend = (uint8_t)mod_blend;
	}
	uint32_t col = (blend > 0 && fs.bio != fs.bio2)
		? nd_comp_blend_rgb(c1, c2, (int)blend) : c1;

	{
		int fine_rel = (int)fs.fine_elev;
		float rain_norm = (float)fs.rain / (float)ND_FIELD_RAIN_MAX;
		if (rain_norm < 0.0f) rain_norm = 0.0f;
		if (rain_norm > 1.0f) rain_norm = 1.0f;
		float t_eff = (float)fs.climate_temp + (0.50f - rain_norm) * 40.5f;
		int snow_w = 0;
		if (t_eff < (float)ND_FIELD_TEMP_MIN && !fs.is_water && fs.bio != BIOME_PERMANENT_ICE) {
			uint32_t c_snow = 0xFFFFFAF6u;
			float sw = ((float)ND_FIELD_TEMP_MIN - t_eff) * (255.0f / 27.0f);
			if (sw > 255.0f) sw = 255.0f;
			snow_w = (int)sw;
			col = nd_comp_blend_rgb(col, c_snow, snow_w);
		}

		int r = (int)(col & 0xFF);
		int g = (int)((col >> 8) & 0xFF);
		int b = (int)((col >> 16) & 0xFF);
		if (fs.bio == BIOME_PERMANENT_ICE || snow_w >= 192) {
			int ice_shade = 252 + (fine_rel >> 3);
			if (ice_shade < 242) ice_shade = 242;
			if (ice_shade > 256) ice_shade = 256;
			r = (244 * ice_shade) >> 8;
			g = (249 * ice_shade) >> 8;
			b = (255 * ice_shade) >> 8;
		} else {
			int shade_q8 = 252 + (fine_rel >> 2);
			if (shade_q8 < 242) shade_q8 = 242;
			if (shade_q8 > 262) shade_q8 = 262;
			r = (r * shade_q8) >> 8;
			g = (g * shade_q8) >> 8;
			b = (b * shade_q8) >> 8;
		}
		if (r < 0) r = 0; else if (r > 255) r = 255;
		if (g < 0) g = 0; else if (g > 255) g = 255;
		if (b < 0) b = 0; else if (b > 255) b = 255;
		uint32_t alpha_u8 = (fs.water_level > base_wl)
			? ND_SUBSTRATE_A_PERCHED : ND_SUBSTRATE_A_OCEAN;
		col = (alpha_u8 << 24) | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
	}
	out->rgba = col;
}

#endif /* ND_SEVEN_COMPUTE_H */
