/*
 * nd_seven_noise_lut.c — Periodic 2D/3D Gradient & Worley-FBM Noise LUT Bakers.
 */

#include "nd_seven_gl_internal.h"

static inline uint8_t nd_lut_quant_u8(float v)
{
	if (v <= 0.0f) return 0u;
	if (v >= 1.0f) return 255u;
	int q = (int)(v * 255.0f + 0.5f);
	return (uint8_t)(q < 0 ? 0 : (q > 255 ? 255 : q));
}

void nd_seven_gl_bake_noise2d_lut(uint8_t *out_rgba, uint32_t dim, uint32_t period)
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
			gl_chaff_grad_dir((int32_t)ix, (int32_t)iy, 0x517CC1B7u, &g1x[k], &g1y[k]);
			gl_chaff_grad_dir((int32_t)ix, (int32_t)iy, 0x9E3779B9u, &g2x[k], &g2y[k]);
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

			dst[0] = nd_lut_quant_u8(v1);
			dst[1] = nd_lut_quant_u8(dx1 * 0.25f + 0.5f);
			dst[2] = nd_lut_quant_u8(dy1 * 0.25f + 0.5f);
			dst[3] = nd_lut_quant_u8(v2);
			dst += 4;
		}
	}

	free(g1x);
	free(tab);
	free(idx_tab);
}

void nd_seven_gl_bake_noise3d_lut(uint8_t *out_rgba, uint32_t dim, uint32_t period)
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
				uint32_t h1 = gl_chaff_hash3((int32_t)ix, (int32_t)iy, (int32_t)iz, 0x7A3D91E5u);
				uint32_t h2 = gl_chaff_hash3((int32_t)ix, (int32_t)iy, (int32_t)iz, 0x7A3D91E5u ^ 0x9E3779B9u);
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

				/* Exact analytical partial derivatives */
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

				dst[0] = nd_lut_quant_u8(val);
				dst[1] = nd_lut_quant_u8(dvx * 0.25f + 0.5f);
				dst[2] = nd_lut_quant_u8(dvy * 0.25f + 0.5f);
				dst[3] = nd_lut_quant_u8(dvz * 0.25f + 0.5f);
				dst += 4;
			}
		}
	}

	free(gx_lat);
	free(tab);
	free(idx_tab);
}

static void gl_build_worley3d_points(float *pts_xyz, uint32_t cells, uint32_t seed)
{
	const float inv16 = 1.0f / 65535.0f;
	for (uint32_t iz = 0; iz < cells; iz++) {
		for (uint32_t iy = 0; iy < cells; iy++) {
			for (uint32_t ix = 0; ix < cells; ix++) {
				uint32_t h1 = gl_chaff_hash3((int32_t)ix, (int32_t)iy, (int32_t)iz, seed);
				uint32_t h2 = gl_chaff_hash3((int32_t)ix, (int32_t)iy, (int32_t)iz, seed ^ 0x9E3779B9u);
				size_t k = ((size_t)iz * (size_t)cells + (size_t)iy) * (size_t)cells + (size_t)ix;
				pts_xyz[k * 3u + 0u] = 0.12f + 0.76f * ((float)(h1 & 0xFFFFu) * inv16);
				pts_xyz[k * 3u + 1u] = 0.12f + 0.76f * ((float)(h1 >> 16u)    * inv16);
				pts_xyz[k * 3u + 2u] = 0.12f + 0.76f * ((float)(h2 & 0xFFFFu) * inv16);
			}
		}
	}
}

static inline float gl_eval_worley3d_inv(const float *pts_xyz, uint32_t cells,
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
	/* Smooth C1 cellular dome: rounded top (f'(0)=0) and C1-zero crevice transition (no hard spherical cliff) */
	float s = 1.0f - min_d2 * 0.96f;
	return (s <= 0.0f) ? 0.0f : ((s >= 1.0f) ? 1.0f : (s * s));
}

static void gl_build_perlin3d_grads(float *g_xyz, uint32_t period, uint32_t seed)
{
	for (uint32_t iz = 0; iz < period; iz++) {
		for (uint32_t iy = 0; iy < period; iy++) {
			for (uint32_t ix = 0; ix < period; ix++) {
				uint32_t h1 = gl_chaff_hash3((int32_t)ix, (int32_t)iy, (int32_t)iz, seed);
				uint32_t h2 = gl_chaff_hash3((int32_t)ix, (int32_t)iy, (int32_t)iz, seed ^ 0x85EBCA6Bu);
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

static inline float gl_eval_perlin3d_periodic(const float *g_xyz, uint32_t period,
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

void nd_seven_gl_bake_cloud_shape3d_lut(uint8_t *out_rgba, uint32_t dim)
{
	if (!out_rgba || dim == 0u)
		return;

	/* Periodic feature/gradient tables: Worley (4, 8, 16) + Perlin (4, 8, 16) */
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
	gl_build_worley3d_points(wpts4,    4u, 0x574F5234u);
	gl_build_worley3d_points(wpts8,    8u, 0x574F5238u);
	gl_build_worley3d_points(wpts16,  16u, 0x574F5236u);
	gl_build_perlin3d_grads(pgrad4,    4u, 0x50455234u);
	gl_build_perlin3d_grads(pgrad8,    8u, 0x50455238u);
	gl_build_perlin3d_grads(pgrad16,  16u, 0x50455236u);

	float inv_d = 1.0f / (float)dim;
	uint8_t *dst = out_rgba;
	for (uint32_t z = 0; z < dim; z++) {
		float uz = ((float)z + 0.5f) * inv_d;
		for (uint32_t y = 0; y < dim; y++) {
			float uy = ((float)y + 0.5f) * inv_d;
			for (uint32_t x = 0; x < dim; x++) {
				float ux = ((float)x + 0.5f) * inv_d;
				float w4  = gl_eval_worley3d_inv(wpts4,   4u, ux *  4.0f, uy *  4.0f, uz *  4.0f);
				float w8  = gl_eval_worley3d_inv(wpts8,   8u, ux *  8.0f, uy *  8.0f, uz *  8.0f);
				float w16 = gl_eval_worley3d_inv(wpts16, 16u, ux * 16.0f, uy * 16.0f, uz * 16.0f);
				float p4  = gl_eval_perlin3d_periodic(pgrad4,   4u, ux *  4.0f, uy *  4.0f, uz *  4.0f);
				float p8  = gl_eval_perlin3d_periodic(pgrad8,   8u, ux *  8.0f, uy *  8.0f, uz *  8.0f);
				float p16 = gl_eval_perlin3d_periodic(pgrad16, 16u, ux * 16.0f, uy * 16.0f, uz * 16.0f);
				float perlin   = 0.50f * p4 + 0.32f * p8 + 0.18f * p16;
				float w_fbm_pw = 0.24f * w4 + 0.44f * w8 + 0.32f * w16;
				float pw_mix   = 0.62f * perlin + 0.38f * w_fbm_pw;
				float pw       = (pw_mix - 0.27f) * (1.0f / 0.44f);
				dst[0] = nd_lut_quant_u8(pw);
				dst[1] = nd_lut_quant_u8(w4);
				dst[2] = nd_lut_quant_u8(w8);
				dst[3] = nd_lut_quant_u8(w16);
				dst += 4;
			}
		}
	}
	free(pgrad16);
	free(wpts16);
}

void nd_seven_gl_downsample_rgba8_3d(const uint8_t *src, uint32_t src_dim, uint8_t *dst)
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

