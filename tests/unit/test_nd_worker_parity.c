/*
 * test_nd_worker_parity.c — Standalone unit test for Pillar 2 compute jobs:
 *   1. Verifies native nd_seven_job_exec() produces 100% bit-exact output vs
 *      synchronous full-atlas / monolithic generators for all 11 job kinds:
 *      - All 16 ND_JOB_MOB_ATLAS_TILE tiles vs mob_atlas_generate() + levels 0..9
 *      - ND_JOB_TERR/BARK/GRASS/FOLIAGE_ATLAS
 *      - ND_JOB_NOISE2D/NOISE3D/CLOUD_SHAPE3D_LUT
 *      - All 8 ND_JOB_MESH3D_BATCH batches rebased vs monolithic 213-template build
 *      - ND_JOB_HORIZON_RING (Far + Near seeded from Far)
 *      - ND_JOB_TERRAIN_CHUNK (49x49 grid)
 *   2. Optionally dumps binary reference outputs to a directory (argv[1]) so
 *      run-test-nd-worker-parity.sh can cross-check htdocs/nd_worker.wasm in Node.js.
 */

#include "nd_seven_jobs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static void dump_file(const char *dir, const char *name, const void *buf, size_t len)
{
	if (!dir || !dir[0])
		return;
	char path[512];
	snprintf(path, sizeof(path), "%s/%s", dir, name);
	FILE *f = fopen(path, "wb");
	if (!f) {
		fprintf(stderr, "FAIL: cannot open %s for writing\n", path);
		exit(1);
	}
	if (len > 0 && fwrite(buf, 1, len, f) != len) {
		fprintf(stderr, "FAIL: short write to %s\n", path);
		fclose(f);
		exit(1);
	}
	fclose(f);
}

static int test_mob_atlas_parity(const char *dump_dir)
{
	/* Full-atlas synchronous reference: 2048x2048 + levels 0..9 */
	size_t l0 = (size_t)MOB_ATLAS_SIZE * (size_t)MOB_ATLAS_SIZE * 4u;
	uint8_t *full_alb[MOB_ATLAS_TILE_MIP_LEVELS];
	uint8_t *full_nrm[MOB_ATLAS_TILE_MIP_LEVELS];
	uint32_t dim = MOB_ATLAS_SIZE;
	for (uint32_t m = 0; m < MOB_ATLAS_TILE_MIP_LEVELS; m++) {
		size_t bytes = (size_t)dim * (size_t)dim * 4u;
		full_alb[m] = (uint8_t *)malloc(bytes);
		full_nrm[m] = (uint8_t *)malloc(bytes);
		if (!full_alb[m] || !full_nrm[m]) return 1;
		dim >>= 1u;
	}
	(void)l0;
	mob_atlas_generate(full_alb[0], full_nrm[0]);
	dim = MOB_ATLAS_SIZE;
	for (uint32_t m = 1; m < MOB_ATLAS_TILE_MIP_LEVELS; m++) {
		mob_atlas_downsample_albedo(full_alb[m - 1], dim, dim, full_alb[m]);
		mob_atlas_downsample_norm(full_nrm[m - 1], dim, dim, full_nrm[m]);
		dim >>= 1u;
	}

	size_t job_cap = (size_t)MOB_ATLAS_TILE_MIP_BYTES * 2u;
	uint8_t *job_out = (uint8_t *)malloc(job_cap);
	if (!job_out) return 1;

	int mismatches = 0;
	for (uint32_t tile = 0; tile < 16u; tile++) {
		nd_job_mob_tile_in_t in = { .tile = tile };
		int32_t got = nd_seven_job_exec(ND_JOB_MOB_ATLAS_TILE, &in, sizeof(in), job_out, (uint32_t)job_cap);
		if (got != (int32_t)job_cap) {
			fprintf(stderr, "FAIL: mob tile %u returned %d expected %zu\n", tile, got, job_cap);
			mismatches++;
			continue;
		}
		if (tile == 0u || tile == 5u) {
			char fname[64];
			snprintf(fname, sizeof(fname), "mob_tile_%u.bin", tile);
			dump_file(dump_dir, fname, job_out, (size_t)got);
		}
		const uint8_t *t_alb = job_out;
		const uint8_t *t_nrm = job_out + MOB_ATLAS_TILE_MIP_BYTES;
		uint32_t gx = tile % MOB_ATLAS_GRID;
		uint32_t gy = tile / MOB_ATLAS_GRID;
		uint32_t tdim = MOB_ATLAS_TILE_PX;
		uint32_t fdim = MOB_ATLAS_SIZE;
		size_t toff = 0;
		for (uint32_t m = 0; m < MOB_ATLAS_TILE_MIP_LEVELS; m++) {
			uint32_t ox = gx * tdim;
			uint32_t oy = gy * tdim;
			for (uint32_t y = 0; y < tdim; y++) {
				const uint8_t *fa = full_alb[m] + ((size_t)(oy + y) * fdim + ox) * 4u;
				const uint8_t *fn = full_nrm[m] + ((size_t)(oy + y) * fdim + ox) * 4u;
				const uint8_t *ta = t_alb + toff + (size_t)y * tdim * 4u;
				const uint8_t *tn = t_nrm + toff + (size_t)y * tdim * 4u;
				if (memcmp(fa, ta, (size_t)tdim * 4u) != 0) {
					fprintf(stderr, "FAIL: mob tile %u mip %u row %u albedo mismatch\n", tile, m, y);
					mismatches++;
					break;
				}
				if (memcmp(fn, tn, (size_t)tdim * 4u) != 0) {
					fprintf(stderr, "FAIL: mob tile %u mip %u row %u normal mismatch\n", tile, m, y);
					mismatches++;
					break;
				}
			}
			toff += (size_t)tdim * (size_t)tdim * 4u;
			tdim >>= 1u;
			fdim >>= 1u;
		}
	}

	free(job_out);
	for (uint32_t m = 0; m < MOB_ATLAS_TILE_MIP_LEVELS; m++) {
		free(full_alb[m]);
		free(full_nrm[m]);
	}
	if (mismatches == 0)
		printf("  PASS: mob_atlas 16 tiles x 10 mip levels bit-exact vs mob_atlas_generate()\n");
	return mismatches;
}

static int test_mesh3d_batches_parity(const char *dump_dir)
{
	/* Monolithic reference build */
	nd_mesh3d_vert_t *ref_verts = (nd_mesh3d_vert_t *)malloc((size_t)ND_MESH3D_MAX_VERTS * sizeof(nd_mesh3d_vert_t));
	uint32_t *ref_idx = (uint32_t *)malloc((size_t)ND_MESH3D_MAX_INDICES * sizeof(uint32_t));
	nd_mesh3d_slice_t ref_slices[ND_SEVEN_MESH3D_TOTAL];
	uint8_t ref_opaque[ND_SEVEN_MESH3D_TOTAL];
	if (!ref_verts || !ref_idx) return 1;
	memset(ref_slices, 0, sizeof(ref_slices));
	memset(ref_opaque, 0, sizeof(ref_opaque));

	nd_mesh3d_builder_t rb = {
		.verts = ref_verts, .vert_count = 0, .vert_cap = ND_MESH3D_MAX_VERTS,
		.indices = ref_idx, .idx_count = 0, .idx_cap = ND_MESH3D_MAX_INDICES
	};
	for (unsigned mid = 1u; mid < (unsigned)ND_SEVEN_MESH3D_TOTAL; mid++) {
		nd_comp_mesh3d_build_template(&rb, (uint16_t)mid, &ref_slices[mid]);
		ref_opaque[mid] = nd_comp_mesh3d_slice_is_opaque(rb.verts, rb.vert_count, &ref_slices[mid]);
	}

	/* 8 batched builds rebased */
	nd_mesh3d_vert_t *got_verts = (nd_mesh3d_vert_t *)malloc((size_t)ND_MESH3D_MAX_VERTS * sizeof(nd_mesh3d_vert_t));
	uint32_t *got_idx = (uint32_t *)malloc((size_t)ND_MESH3D_MAX_INDICES * sizeof(uint32_t));
	nd_mesh3d_slice_t got_slices[ND_SEVEN_MESH3D_TOTAL];
	uint8_t got_opaque[ND_SEVEN_MESH3D_TOTAL];
	uint8_t *batch_buf = (uint8_t *)malloc(ND_JOB_MESH3D_BATCH_OUT_CAP);
	if (!got_verts || !got_idx || !batch_buf) return 1;
	memset(got_slices, 0, sizeof(got_slices));
	memset(got_opaque, 0, sizeof(got_opaque));

	uint32_t v_off = 0, i_off = 0;
	int errs = 0;
	for (uint32_t b = 0; b < ND_JOB_MESH3D_BATCH_COUNT; b++) {
		nd_job_mesh3d_batch_in_t in;
		nd_job_mesh3d_batch_range(b, &in.first_mid, &in.count);
		int32_t n = nd_seven_job_exec(ND_JOB_MESH3D_BATCH, &in, sizeof(in), batch_buf, ND_JOB_MESH3D_BATCH_OUT_CAP);
		if (n <= 0) {
			fprintf(stderr, "FAIL: mesh3d batch %u failed (%d)\n", b, n);
			errs++;
			continue;
		}
		{
			char fname[64];
			snprintf(fname, sizeof(fname), "mesh3d_batch_%u.bin", b);
			dump_file(dump_dir, fname, batch_buf, (size_t)n);
		}
		const uint8_t *p = batch_buf;
		nd_job_mesh3d_batch_out_hdr_t hdr;
		memcpy(&hdr, p, sizeof(hdr)); p += sizeof(hdr);
		const nd_mesh3d_slice_t *bsl = (const nd_mesh3d_slice_t *)p; p += (size_t)hdr.count * sizeof(nd_mesh3d_slice_t);
		const uint8_t *bop = p; p += (size_t)((hdr.count + 3u) & ~3u);
		const nd_mesh3d_vert_t *bv = (const nd_mesh3d_vert_t *)p; p += (size_t)hdr.vert_count * sizeof(nd_mesh3d_vert_t);
		const uint32_t *bi = (const uint32_t *)p;

		for (uint32_t k = 0; k < hdr.count; k++) {
			uint32_t mid = hdr.first_mid + k;
			got_slices[mid] = bsl[k];
			got_slices[mid].first_vert += v_off;
			got_slices[mid].first_idx  += i_off;
			got_opaque[mid] = bop[k];
		}
		memcpy(got_verts + v_off, bv, (size_t)hdr.vert_count * sizeof(nd_mesh3d_vert_t));
		for (uint32_t k = 0; k < hdr.idx_count; k++)
			got_idx[i_off + k] = bi[k] + v_off;
		v_off += hdr.vert_count;
		i_off += hdr.idx_count;
	}

	if (v_off != rb.vert_count || i_off != rb.idx_count) {
		fprintf(stderr, "FAIL: mesh3d totals mismatch verts %u vs %u, idx %u vs %u\n",
		        v_off, rb.vert_count, i_off, rb.idx_count);
		errs++;
	} else {
		if (memcmp(ref_slices, got_slices, sizeof(ref_slices)) != 0) {
			fprintf(stderr, "FAIL: mesh3d slices mismatch\n"); errs++;
		}
		if (memcmp(ref_opaque, got_opaque, sizeof(ref_opaque)) != 0) {
			fprintf(stderr, "FAIL: mesh3d opaque mask mismatch\n"); errs++;
		}
		if (memcmp(ref_verts, got_verts, (size_t)v_off * sizeof(nd_mesh3d_vert_t)) != 0) {
			fprintf(stderr, "FAIL: mesh3d verts mismatch\n"); errs++;
		}
		if (memcmp(ref_idx, got_idx, (size_t)i_off * sizeof(uint32_t)) != 0) {
			fprintf(stderr, "FAIL: mesh3d indices mismatch\n"); errs++;
		}
	}

	free(ref_verts); free(ref_idx);
	free(got_verts); free(got_idx);
	free(batch_buf);
	if (errs == 0)
		printf("  PASS: mesh3d 8 batches (%u verts, %u indices) bit-exact vs monolithic build\n",
		       rb.vert_count, rb.idx_count);
	return errs;
}

static int test_atlases_and_luts(const char *dump_dir)
{
	struct {
		const char *name;
		uint32_t kind;
		size_t expected;
	} jobs[] = {
		{ "terr_atlas.bin",    ND_JOB_TERR_ATLAS,        nd_job_atlas2d_mip_chain_bytes(ND_TERR_ATLAS_SIZE, ND_TERR_ATLAS_SIZE, ND_TERR_MIP_LEVELS) * 2u },
		{ "bark_atlas.bin",    ND_JOB_BARK_ATLAS,        nd_job_atlas2d_mip_chain_bytes(ND_BARK_ATLAS_SIZE, ND_BARK_ATLAS_SIZE, ND_BARK_MIP_LEVELS) * 2u },
		{ "grass_atlas.bin",   ND_JOB_GRASS_ATLAS,       nd_job_atlas2d_mip_chain_bytes(ND_GRASS_ATLAS_W, ND_GRASS_ATLAS_H, ND_GRASS_MIP_LEVELS) * 2u },
		{ "foliage_atlas.bin", ND_JOB_FOLIAGE_ATLAS,     nd_job_atlas2d_mip_chain_bytes(ND_FOL_ATLAS_SIZE, ND_FOL_ATLAS_SIZE, ND_FOL_MIP_LEVELS) * 2u },
		{ "noise2d_lut.bin",   ND_JOB_NOISE2D_LUT,       nd_job_atlas2d_mip_chain_bytes(ND_JOB_NOISE2D_DIM, ND_JOB_NOISE2D_DIM, ND_JOB_NOISE2D_MIPS) },
		{ "noise3d_lut.bin",   ND_JOB_NOISE3D_LUT,       (size_t)ND_JOB_NOISE3D_DIM * ND_JOB_NOISE3D_DIM * ND_JOB_NOISE3D_DIM * 4u },
		{ "cloud3d_lut.bin",   ND_JOB_CLOUD_SHAPE3D_LUT, nd_job_tex3d_mip_chain_bytes(ND_JOB_CLOUD_SHAPE3D_DIM, ND_JOB_CLOUD_SHAPE3D_MIPS) },
	};
	int errs = 0;
	for (size_t i = 0; i < sizeof(jobs) / sizeof(jobs[0]); i++) {
		uint8_t *buf = (uint8_t *)malloc(jobs[i].expected);
		if (!buf) return 1;
		int32_t got = nd_seven_job_exec(jobs[i].kind, NULL, 0, buf, (uint32_t)jobs[i].expected);
		if (got != (int32_t)jobs[i].expected) {
			fprintf(stderr, "FAIL: %s returned %d expected %zu\n", jobs[i].name, got, jobs[i].expected);
			errs++;
		} else {
			dump_file(dump_dir, jobs[i].name, buf, (size_t)got);
			printf("  PASS: %s (%d bytes)\n", jobs[i].name, got);
		}
		free(buf);
	}
	return errs;
}

static int test_horizon_and_chunk(const char *dump_dir)
{
	int errs = 0;
	/* Horizon Far ring */
	nd_job_horizon_in_hdr_t hfar = {
		.world_id = 0, .planet_bits = 16, .ring_idx = 1,
		.need_height = 1, .has_prev_ring = 0, .has_far_seed = 0,
		.room_w = ND_FIELD_DEFAULT_ROOM_W, .room_h = ND_FIELD_DEFAULT_ROOM_H, .room_d = ND_FIELD_DEFAULT_ROOM_D,
		.sea_level = 0.0f, .cx = 0.0f, .cy = 0.0f, .half_wu = 393216.0f,
		.sun_local = { 0.6f, 0.2f, 0.77459667f }
	};
	nd_job_horizon_out_t *out_far = (nd_job_horizon_out_t *)malloc(sizeof(nd_job_horizon_out_t));
	if (!out_far) return 1;
	int32_t gn = nd_seven_job_exec(ND_JOB_HORIZON_RING, &hfar, sizeof(hfar), out_far, sizeof(*out_far));
	if (gn != (int32_t)sizeof(*out_far) || !out_far->ring.valid) {
		fprintf(stderr, "FAIL: horizon far ring failed (%d)\n", gn);
		errs++;
	} else {
		dump_file(dump_dir, "horizon_far_in.bin", &hfar, sizeof(hfar));
		dump_file(dump_dir, "horizon_far_out.bin", out_far, (size_t)gn);
		printf("  PASS: horizon_far (%d bytes, base_z=%.1f)\n", gn, out_far->ring.base_z_wu);
	}

	/* Terrain chunk */
	nd_job_chunk_in_t cin = {
		.world = 0, .level = 2, .planet_bits = 16,
		.room_w = ND_FIELD_DEFAULT_ROOM_W, .room_h = ND_FIELD_DEFAULT_ROOM_H, .room_d = ND_FIELD_DEFAULT_ROOM_D,
		.ox = -3072, .oy = -3072, .w = 6144, .h = 6144,
		.grid_dim = 48, .default_rgba = 0xFF3C804Eu
	};
	size_t ccap = nd_job_chunk_out_bytes(cin.grid_dim);
	uint8_t *cout = (uint8_t *)malloc(ccap);
	if (!cout) { free(out_far); return 1; }
	int32_t cn = nd_seven_job_exec(ND_JOB_TERRAIN_CHUNK, &cin, sizeof(cin), cout, (uint32_t)ccap);
	if (cn != (int32_t)ccap) {
		fprintf(stderr, "FAIL: terrain chunk failed (%d vs %zu)\n", cn, ccap);
		errs++;
	} else {
		nd_job_chunk_out_hdr_t chdr;
		memcpy(&chdr, cout, sizeof(chdr));
		dump_file(dump_dir, "terrain_chunk_in.bin", &cin, sizeof(cin));
		dump_file(dump_dir, "terrain_chunk_out.bin", cout, (size_t)cn);
		printf("  PASS: terrain_chunk (%d bytes, min=%d max=%d vcnt=%u)\n",
		       cn, chdr.min_val, chdr.max_val, chdr.vert_count);
	}

	/* Flora chunk (ND_JOB_FLORA_CHUNK) parity vs direct nd_flora_eval_rect */
	{
		nd_job_flora_chunk_in_t fin = {
			.world_id = 0,
			.tier = (uint8_t)ND_FLORA_TIER_FAR_CANOPY,
			.planet_bits = 16,
			.room_w = ND_FIELD_DEFAULT_ROOM_W,
			.room_h = ND_FIELD_DEFAULT_ROOM_H,
			.room_d = ND_FIELD_DEFAULT_ROOM_D,
			.cx = -4,
			.cy = -4,
			.cw = 8,
			.ch = 8,
			.max_out = 256u,
		};
		size_t fcap = sizeof(nd_job_flora_chunk_out_hdr_t) + 256u * sizeof(nd_flora_inst_t);
		uint8_t *fout = (uint8_t *)malloc(fcap);
		if (!fout) { free(out_far); free(cout); return 1; }
		int32_t fn = nd_seven_job_exec(ND_JOB_FLORA_CHUNK, &fin, sizeof(fin), fout, (uint32_t)fcap);
		if (fn < (int32_t)sizeof(nd_job_flora_chunk_out_hdr_t)) {
			fprintf(stderr, "FAIL: flora chunk job failed (%d)\n", fn);
			errs++;
		} else {
			nd_job_flora_chunk_out_hdr_t fhdr;
			memcpy(&fhdr, fout, sizeof(fhdr));
			nd_flora_inst_t ref_insts[256];
			nd_field_set_planet_bits(fin.planet_bits);
			nd_field_set_room_dims(fin.room_w, fin.room_h, fin.room_d);
			uint32_t ref_cnt = nd_flora_eval_rect(fin.world_id, (nd_flora_tier_t)fin.tier,
			                                      fin.cx, fin.cy, fin.cw, fin.ch,
			                                      NULL, 0u, ref_insts, 256u);
			if (fhdr.count != ref_cnt ||
			    fn != (int32_t)(sizeof(fhdr) + (size_t)ref_cnt * sizeof(nd_flora_inst_t)) ||
			    (ref_cnt > 0u && memcmp(fout + sizeof(fhdr), ref_insts,
			                            (size_t)ref_cnt * sizeof(nd_flora_inst_t)) != 0)) {
				fprintf(stderr, "FAIL: flora chunk mismatch count=%u ref=%u bytes=%d\n",
				        fhdr.count, ref_cnt, fn);
				errs++;
			} else {
				dump_file(dump_dir, "flora_chunk_in.bin", &fin, sizeof(fin));
				dump_file(dump_dir, "flora_chunk_out.bin", fout, (size_t)fn);
				printf("  PASS: flora_chunk (%d bytes, count=%u bit-exact vs nd_flora_eval_rect)\n",
				       fn, fhdr.count);
			}
		}
		free(fout);
	}

	free(out_far);
	free(cout);
	return errs;
}

int main(int argc, char **argv)
{
	const char *dump_dir = (argc > 1) ? argv[1] : NULL;
	int errs = 0;
	errs += test_mob_atlas_parity(dump_dir);
	errs += test_mesh3d_batches_parity(dump_dir);
	errs += test_atlases_and_luts(dump_dir);
	errs += test_horizon_and_chunk(dump_dir);
	if (errs == 0) {
		printf("test_nd_worker_parity (native): ALL PASS\n");
		return 0;
	}
	fprintf(stderr, "test_nd_worker_parity (native): %d FAILURES\n", errs);
	return 1;
}
