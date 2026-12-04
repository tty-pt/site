#!/bin/sh
# Standalone unit test (Phase 4D): 100% HUD plant icon parity
# Asserts every species in external/nd-plant's canonical s_nd_plant_specs[0..ND_PLANT_MAX-1]
# has valid PNG icons for {small,big}/{1..4}.png and zero orphan/space-named directories
# exist under htdocs/nd/art/plant/.
set -eu

. "$(dirname "$0")/common.sh"
unit_tmpdir

cat > "$UNIT_TMPDIR/check_plant_art.c" << 'EOF'
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <nd/plant.h>

static int is_valid_png(const char *path)
{
	static const unsigned char k_sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
	struct stat st;
	if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 200)
		return 0;
	FILE *fp = fopen(path, "rb");
	if (!fp)
		return 0;
	unsigned char hdr[8];
	size_t n = fread(hdr, 1, 8, fp);
	fclose(fp);
	return (n == 8 && memcmp(hdr, k_sig, 8) == 0);
}

static int slug_is_canonical(const char *name)
{
	for (unsigned i = 0; i < ND_PLANT_MAX; i++) {
		if (strcmp(s_nd_plant_specs[i].slug, name) == 0)
			return 1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	const char *art_root = (argc > 1) ? argv[1] : "htdocs/nd/art/plant";
	int errs = 0;
	unsigned png_ok = 0u;

	/* 1. Verify every canonical species has {small,big}/{1..4}.png */
	for (unsigned i = 0; i < ND_PLANT_MAX; i++) {
		const char *slug = s_nd_plant_specs[i].slug;
		if (!slug || !slug[0] || strchr(slug, ' ')) {
			fprintf(stderr, "FAIL: invalid canonical slug [%u]: '%s'\n", i, slug ? slug : "(null)");
			errs++;
			continue;
		}
		static const char *const stages[2] = { "small", "big" };
		for (int s = 0; s < 2; s++) {
			for (unsigned v = 1u; v <= ND_PLANT_ART_VAR_MAX; v++) {
				char path[512];
				snprintf(path, sizeof(path), "%s/%s/%s/%u.png", art_root, slug, stages[s], v);
				if (!is_valid_png(path)) {
					fprintf(stderr, "FAIL: missing or invalid PNG: %s\n", path);
					errs++;
				} else {
					png_ok++;
				}
			}
		}
	}

	/* 2. Verify zero orphan or space-named directories exist under art_root */
	DIR *d = opendir(art_root);
	if (!d) {
		fprintf(stderr, "FAIL: cannot open %s\n", art_root);
		return 1;
	}
	unsigned dir_cnt = 0u;
	struct dirent *de;
	while ((de = readdir(d)) != NULL) {
		if (de->d_name[0] == '.')
			continue;
		char full[512];
		snprintf(full, sizeof(full), "%s/%s", art_root, de->d_name);
		struct stat st;
		if (stat(full, &st) != 0)
			continue;
		if (strchr(de->d_name, ' ') != NULL) {
			fprintf(stderr, "FAIL: space-named entry in %s: '%s'\n", art_root, de->d_name);
			errs++;
		}
		if (!S_ISDIR(st.st_mode)) {
			fprintf(stderr, "FAIL: stray non-directory entry in %s: '%s'\n", art_root, de->d_name);
			errs++;
			continue;
		}
		if (!slug_is_canonical(de->d_name)) {
			fprintf(stderr, "FAIL: orphan plant art directory: %s/%s\n", art_root, de->d_name);
			errs++;
		}
		dir_cnt++;
	}
	closedir(d);

	if (dir_cnt != ND_PLANT_MAX) {
		fprintf(stderr, "FAIL: expected %u canonical dirs in %s, found %u\n",
		        (unsigned)ND_PLANT_MAX, art_root, dir_cnt);
		errs++;
	}
	if (errs > 0) {
		fprintf(stderr, "test_nd_plant_art_parity: FAILED (%d errors)\n", errs);
		return 1;
	}
	printf("test_nd_plant_art_parity: ALL PASS (%u/%u species, %u valid PNGs, 0 orphans)\n",
	       dir_cnt, (unsigned)ND_PLANT_MAX, png_ok);
	return 0;
}
EOF

"$UNIT_CC" -std=c11 -O2 -Wall -Wextra -Werror \
	-I"$REPO_ROOT/external/nd-plant/include" \
	-I"$REPO_ROOT/external/nd-world/include" \
	-I"$REPO_ROOT/external/libchaff/include" \
	-o "$UNIT_TMPDIR/check_plant_art" \
	"$UNIT_TMPDIR/check_plant_art.c" -lm

"$UNIT_TMPDIR/check_plant_art" "$REPO_ROOT/htdocs/nd/art/plant"
"$UNIT_TMPDIR/check_plant_art" "$REPO_ROOT/external/nd-plant/art/plant"
