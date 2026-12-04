/* plant_human_snapshot.c — Pure-C headless EGL + OpenGL 3.3 Core botanical validation harness.
 *
 * Renders all 16 procedural plant species (external/nd-plant) at canonical 45 wu/m scale
 * right beside a 1.69 m (76 wu) adult human (external/nd-mob + external/nd-mob-gl) using:
 *   - Exact nd_m3d_build_plant_from_genes() 3D meshes (zero overrides)
 *   - Exact nd_foliage_atlas / nd_grass_atlas / nd_bark_atlas procedural textures + mipmaps
 *   - Exact nd_mesh3d_vert_t cardU/cardV decoding, alpha-cutout branchlet cards,
 *     triplanar bark relief, normal-mapped foliage + subsurface translucency
 *   - Real directional shadow map casting for both plant and human
 *   - ACES filmic tone mapping + sRGB gamma
 *
 * Outputs individual 960x720 labeled PNGs per species plus multi-species contact sheets
 * (contact_trees.png, contact_herbs.png, contact_herbs_closeup.png) for direct visual
 * validation against real-life botanical species, and enforces automated metric & visual
 * assertions (mesh finiteness, height bounds, pixel contrast/coverage).
 */

#define _POSIX_C_SOURCE 200809L
#define LAM_WEBGL_NATIVE 1

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <png.h>

#include <ttypt/webgl.h>
#include <nd/mob-gl.h>
#include <nd/mob_dna.h>
#include <nd/plant.h>
#include <nd/plant_model.h>
#include <nd/plant_mesh3d.h>
#include <nd/plant_foliage_atlas.h>

#include <assert.h>
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Declare GLEW init without including <GL/glew.h> (avoids GL macro collision with webgl.h) */
extern unsigned char glewExperimental;
extern unsigned int glewInit(void);
extern const unsigned char *glewGetErrorString(unsigned int error);

#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif
#ifndef GL_DEPTH_ATTACHMENT
#define GL_DEPTH_ATTACHMENT 0x8D00
#endif
#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_RENDERBUFFER
#define GL_RENDERBUFFER 0x8D41
#endif
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_TEXTURE_MAX_LEVEL
#define GL_TEXTURE_MAX_LEVEL 0x813D
#endif
#ifndef GL_REPEAT
#define GL_REPEAT 0x2901
#endif
#ifndef GL_LINEAR_MIPMAP_LINEAR
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#endif

#define SNAP_W   960
#define SNAP_H   720
#define TILE_W   (SNAP_W / 2)
#define TILE_H   (SNAP_H / 2)
#define SHAD_SZ  2048
#define HUMAN_H_WU 76.0f /* 1.69 m at 45 wu/m */
#define WU_PER_M 45.0f

static EGLDisplay s_egl_dpy = EGL_NO_DISPLAY;
static EGLContext s_egl_ctx = EGL_NO_CONTEXT;
static EGLSurface s_egl_surf = EGL_NO_SURFACE;

static int
init_headless_gl(void)
{
	PFNEGLGETPLATFORMDISPLAYEXTPROC get_plat =
		(PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
	if (get_plat)
		s_egl_dpy = get_plat(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
	if (s_egl_dpy == EGL_NO_DISPLAY)
		s_egl_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	if (s_egl_dpy == EGL_NO_DISPLAY) {
		fprintf(stderr, "EGL: no display\n");
		return -1;
	}
	EGLint maj = 0, min = 0;
	if (!eglInitialize(s_egl_dpy, &maj, &min)) {
		fprintf(stderr, "EGL: eglInitialize failed\n");
		return -1;
	}
	if (!eglBindAPI(EGL_OPENGL_API)) {
		fprintf(stderr, "EGL: eglBindAPI(OPENGL) failed\n");
		return -1;
	}
	const EGLint cfg_attrs[] = {
		EGL_SURFACE_TYPE,    EGL_PBUFFER_BIT,
		EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
		EGL_RED_SIZE,        8,
		EGL_GREEN_SIZE,      8,
		EGL_BLUE_SIZE,       8,
		EGL_ALPHA_SIZE,      8,
		EGL_DEPTH_SIZE,      24,
		EGL_NONE
	};
	EGLConfig cfg;
	EGLint ncfg = 0;
	if (!eglChooseConfig(s_egl_dpy, cfg_attrs, &cfg, 1, &ncfg) || ncfg < 1) {
		fprintf(stderr, "EGL: eglChooseConfig failed\n");
		return -1;
	}
	const EGLint ctx_attrs[] = {
		EGL_CONTEXT_MAJOR_VERSION, 3,
		EGL_CONTEXT_MINOR_VERSION, 3,
		EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
		EGL_NONE
	};
	s_egl_ctx = eglCreateContext(s_egl_dpy, cfg, EGL_NO_CONTEXT, ctx_attrs);
	if (s_egl_ctx == EGL_NO_CONTEXT) {
		fprintf(stderr, "EGL: eglCreateContext(3.3 Core) failed\n");
		return -1;
	}
	if (!eglMakeCurrent(s_egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, s_egl_ctx)) {
		const EGLint pb_attrs[] = { EGL_WIDTH, SNAP_W, EGL_HEIGHT, SNAP_H, EGL_NONE };
		s_egl_surf = eglCreatePbufferSurface(s_egl_dpy, cfg, pb_attrs);
		if (s_egl_surf == EGL_NO_SURFACE ||
		    !eglMakeCurrent(s_egl_dpy, s_egl_surf, s_egl_surf, s_egl_ctx)) {
			fprintf(stderr, "EGL: eglMakeCurrent failed\n");
			return -1;
		}
	}
	glewExperimental = 1;
	unsigned int err = glewInit();
	if (err != 0 && err != 4 /* GLEW_ERROR_NO_GLX_DISPLAY on EGL surfaceless */) {
		fprintf(stderr, "GLEW init failed (%u): %s\n", err, glewGetErrorString(err));
		return -1;
	}
	return 0;
}

static void
shutdown_headless_gl(void)
{
	if (s_egl_dpy != EGL_NO_DISPLAY) {
		eglMakeCurrent(s_egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
		if (s_egl_surf != EGL_NO_SURFACE) eglDestroySurface(s_egl_dpy, s_egl_surf);
		if (s_egl_ctx != EGL_NO_CONTEXT)  eglDestroyContext(s_egl_dpy, s_egl_ctx);
		eglTerminate(s_egl_dpy);
	}
}

/* Write top-down RGBA8 image to PNG */
static int
write_png_rgba_topdown(const char *path, const uint8_t *rgba_topdown, int w, int h)
{
	FILE *fp = fopen(path, "wb");
	if (!fp) return -1;
	png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
	png_infop info = png ? png_create_info_struct(png) : NULL;
	if (!png || !info || setjmp(png_jmpbuf(png))) {
		if (png) png_destroy_write_struct(&png, &info);
		fclose(fp);
		return -1;
	}
	png_init_io(png, fp);
	png_set_IHDR(png, info, (png_uint_32)w, (png_uint_32)h, 8,
	             PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE,
	             PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
	png_write_info(png, info);
	png_bytep *rows = (png_bytep *)malloc((size_t)h * sizeof(png_bytep));
	for (int y = 0; y < h; y++)
		rows[y] = (png_bytep)(rgba_topdown + (size_t)y * (size_t)w * 4u);
	png_write_image(png, rows);
	png_write_end(png, NULL);
	free(rows);
	png_destroy_write_struct(&png, &info);
	fclose(fp);
	return 0;
}

/* =========================================================================
 * Minimal 5x7 ASCII Bitmap Font for Self-Documenting Specimen Labels
 * ========================================================================= */
static const uint8_t *
glyph_5x7(char c)
{
	static const uint8_t blank[7] = {0,0,0,0,0,0,0};
	static const struct { char ch; uint8_t r[7]; } tbl[] = {
		{'A',{0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}}, {'B',{0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}},
		{'C',{0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}}, {'D',{0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}},
		{'E',{0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}}, {'F',{0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}},
		{'G',{0x0E,0x11,0x10,0x17,0x11,0x11,0x0E}}, {'H',{0x11,0x11,0x11,0x1F,0x11,0x11,0x11}},
		{'I',{0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}}, {'J',{0x07,0x02,0x02,0x02,0x12,0x12,0x0C}},
		{'K',{0x11,0x12,0x14,0x18,0x14,0x12,0x11}}, {'L',{0x10,0x10,0x10,0x10,0x10,0x10,0x1F}},
		{'M',{0x11,0x1B,0x15,0x15,0x11,0x11,0x11}}, {'N',{0x11,0x19,0x15,0x13,0x11,0x11,0x11}},
		{'O',{0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}}, {'P',{0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}},
		{'Q',{0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}}, {'R',{0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}},
		{'S',{0x0E,0x11,0x10,0x0E,0x01,0x11,0x0E}}, {'T',{0x1F,0x04,0x04,0x04,0x04,0x04,0x04}},
		{'U',{0x11,0x11,0x11,0x11,0x11,0x11,0x0E}}, {'V',{0x11,0x11,0x11,0x11,0x11,0x0A,0x04}},
		{'W',{0x11,0x11,0x11,0x15,0x15,0x1B,0x11}}, {'X',{0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}},
		{'Y',{0x11,0x11,0x0A,0x04,0x04,0x04,0x04}}, {'Z',{0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}},
		{'0',{0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}}, {'1',{0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}},
		{'2',{0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}}, {'3',{0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E}},
		{'4',{0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}}, {'5',{0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}},
		{'6',{0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}}, {'7',{0x1F,0x01,0x02,0x04,0x08,0x08,0x08}},
		{'8',{0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}}, {'9',{0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}},
		{'.',{0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}}, {':',{0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}},
		{'-',{0x00,0x00,0x00,0x1F,0x00,0x00,0x00}}, {'(',{0x02,0x04,0x08,0x08,0x08,0x04,0x02}},
		{')',{0x08,0x04,0x02,0x02,0x02,0x04,0x08}}, {'/',{0x01,0x02,0x02,0x04,0x08,0x08,0x10}},
		{'_',{0x00,0x00,0x00,0x00,0x00,0x00,0x1F}}, {'=',{0x00,0x00,0x1F,0x00,0x1F,0x00,0x00}},
		{'+',{0x00,0x04,0x04,0x1F,0x04,0x04,0x00}},
	};
	char u = (char)toupper((unsigned char)c);
	for (size_t i = 0; i < sizeof(tbl) / sizeof(tbl[0]); i++)
		if (tbl[i].ch == u) return tbl[i].r;
	return blank;
}

static void
draw_label_banner(uint8_t *rgba, int w, int h, const char *line1, const char *line2, int scale)
{
	int len1 = (int)strlen(line1);
	int len2 = line2 ? (int)strlen(line2) : 0;
	int max_len = (len1 > len2) ? len1 : len2;
	int pad = 6 * scale;
	int box_w = max_len * 6 * scale + pad * 2;
	int box_h = (line2 ? 17 : 7) * scale + pad * 2;
	if (box_w > w - 16) box_w = w - 16;
	if (box_h > h - 16) box_h = h - 16;

	/* Dark translucent pill */
	for (int y = 8; y < 8 + box_h && y < h; y++) {
		uint8_t *row = rgba + (size_t)y * (size_t)w * 4u;
		for (int x = 8; x < 8 + box_w && x < w; x++) {
			row[x * 4 + 0] = (uint8_t)((row[x * 4 + 0] * 70u) / 255u);
			row[x * 4 + 1] = (uint8_t)((row[x * 4 + 1] * 76u) / 255u);
			row[x * 4 + 2] = (uint8_t)((row[x * 4 + 2] * 86u) / 255u);
			row[x * 4 + 3] = 255u;
		}
	}

	const char *lines[2] = { line1, line2 };
	for (int li = 0; li < 2; li++) {
		if (!lines[li]) continue;
		int oy = 8 + pad + li * 10 * scale;
		int ox = 8 + pad;
		for (const char *p = lines[li]; *p; p++, ox += 6 * scale) {
			const uint8_t *g = glyph_5x7(*p);
			for (int ry = 0; ry < 7; ry++) {
				for (int rx = 0; rx < 5; rx++) {
					if (!(g[ry] & (1u << (4 - rx)))) continue;
					for (int sy = 0; sy < scale; sy++) {
						int py = oy + ry * scale + sy;
						if (py < 0 || py >= h) continue;
						uint8_t *row = rgba + (size_t)py * (size_t)w * 4u;
						for (int sx = 0; sx < scale; sx++) {
							int px = ox + rx * scale + sx;
							if (px < 0 || px >= w) continue;
							row[px * 4 + 0] = (li == 0) ? 248u : 206u;
							row[px * 4 + 1] = (li == 0) ? 248u : 236u;
							row[px * 4 + 2] = (li == 0) ? 240u : 196u;
							row[px * 4 + 3] = 255u;
						}
					}
				}
			}
		}
	}
}

/* Downsample 960x720 top-down image by 2x into 480x360 tile inside contact sheet */
static void
blit_half_tile(const uint8_t *src, int sw, int sh,
               uint8_t *dst, int dw, int dh, int col, int row_idx)
{
	int tw = sw / 2, th = sh / 2;
	int ox = col * tw, oy = row_idx * th;
	for (int y = 0; y < th && oy + y < dh; y++) {
		const uint8_t *s0 = src + (size_t)(y * 2) * (size_t)sw * 4u;
		const uint8_t *s1 = src + (size_t)(y * 2 + 1) * (size_t)sw * 4u;
		uint8_t *d = dst + (size_t)(oy + y) * (size_t)dw * 4u + (size_t)ox * 4u;
		for (int x = 0; x < tw && ox + x < dw; x++) {
			int sx = x * 2;
			for (int c = 0; c < 4; c++) {
				unsigned v = (unsigned)s0[sx * 4 + c] + (unsigned)s0[(sx + 1) * 4 + c]
				           + (unsigned)s1[sx * 4 + c] + (unsigned)s1[(sx + 1) * 4 + c];
				d[x * 4 + c] = (uint8_t)((v + 2u) >> 2u);
			}
		}
	}
}

/* =========================================================================
 * Column-Major 4x4 Matrix Math
 * ========================================================================= */
static void
mat4_mul(const float a[16], const float b[16], float out[16])
{
	float r[16];
	for (int c = 0; c < 4; c++) {
		for (int row = 0; row < 4; row++) {
			r[c * 4 + row] = a[0 * 4 + row] * b[c * 4 + 0]
			               + a[1 * 4 + row] * b[c * 4 + 1]
			               + a[2 * 4 + row] * b[c * 4 + 2]
			               + a[3 * 4 + row] * b[c * 4 + 3];
		}
	}
	memcpy(out, r, sizeof(r));
}

static void
mat4_persp(float fovy_rad, float aspect, float znear, float zfar, float out[16])
{
	float f = 1.0f / tanf(fovy_rad * 0.5f);
	memset(out, 0, 16 * sizeof(float));
	out[0]  = f / aspect;
	out[5]  = f;
	out[10] = (zfar + znear) / (znear - zfar);
	out[11] = -1.0f;
	out[14] = (2.0f * zfar * znear) / (znear - zfar);
}

static void
mat4_lookat(const float eye[3], const float tgt[3], const float up[3], float out[16])
{
	float fx = tgt[0] - eye[0], fy = tgt[1] - eye[1], fz = tgt[2] - eye[2];
	float fl = sqrtf(fx * fx + fy * fy + fz * fz);
	fx /= fl; fy /= fl; fz /= fl;
	float sx = fy * up[2] - fz * up[1];
	float sy = fz * up[0] - fx * up[2];
	float sz = fx * up[1] - fy * up[0];
	float sl = sqrtf(sx * sx + sy * sy + sz * sz);
	sx /= sl; sy /= sl; sz /= sl;
	float ux = sy * fz - sz * fy;
	float uy = sz * fx - sx * fz;
	float uz = sx * fy - sy * fx;

	out[0] = sx;  out[4] = sy;  out[8]  = sz;  out[12] = -(sx * eye[0] + sy * eye[1] + sz * eye[2]);
	out[1] = ux;  out[5] = uy;  out[9]  = uz;  out[13] = -(ux * eye[0] + uy * eye[1] + uz * eye[2]);
	out[2] = -fx; out[6] = -fy; out[10] = -fz; out[14] =  (fx * eye[0] + fy * eye[1] + fz * eye[2]);
	out[3] = 0.0f; out[7] = 0.0f; out[11] = 0.0f; out[15] = 1.0f;
}

static void
mat4_ortho(float l, float r, float b, float t, float n, float f, float out[16])
{
	memset(out, 0, 16 * sizeof(float));
	out[0]  = 2.0f / (r - l);
	out[5]  = 2.0f / (t - b);
	out[10] = -2.0f / (f - n);
	out[12] = -(r + l) / (r - l);
	out[13] = -(t + b) / (t - b);
	out[14] = -(f + n) / (f - n);
	out[15] = 1.0f;
}

static GLuint
compile_prog(const char *vs_src, const char *fs_src, const char *tag)
{
	GLuint vs = glCreateShader(GL_VERTEX_SHADER);
	glShaderSource(vs, vs_src, strlen(vs_src));
	glCompileShader(vs);
	if (!glGetShaderParameter(vs, GL_COMPILE_STATUS)) {
		fprintf(stderr, "VS compile failed (%s)\n", tag);
		exit(1);
	}
	GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
	glShaderSource(fs, fs_src, strlen(fs_src));
	glCompileShader(fs);
	if (!glGetShaderParameter(fs, GL_COMPILE_STATUS)) {
		fprintf(stderr, "FS compile failed (%s)\n", tag);
		exit(1);
	}
	GLuint p = glCreateProgram();
	glAttachShader(p, vs);
	glAttachShader(p, fs);
	glLinkProgram(p);
	if (!glGetProgramParameter(p, GL_LINK_STATUS)) {
		fprintf(stderr, "Program link failed (%s)\n", tag);
		exit(1);
	}
	glDeleteShader(vs);
	glDeleteShader(fs);
	return p;
}

/* =========================================================================
 * Shaders: Sky Backdrop, Meadow Ground + 1m Grid + Shadows, Plant Shadow,
 *          Plant PBR/Foliage (matching nd_seven_gl_shaders_entities.c), Post
 * ========================================================================= */
static const char s_sky_vs[] =
	"#version 300 es\n"
	"precision highp float;\n"
	"layout(location = 0) in vec2 a_uv;\n"
	"out vec2 vUv;\n"
	"void main() { vUv = a_uv; gl_Position = vec4(a_uv * 2.0 - 1.0, 0.9999, 1.0); }\n";

static const char s_sky_fs[] =
	"#version 300 es\n"
	"precision highp float;\n"
	"in vec2 vUv;\n"
	"out vec4 FragColor;\n"
	"void main() {\n"
	"    float t = clamp(vUv.y, 0.0, 1.0);\n"
	"    vec3 horiz = vec3(0.42, 0.56, 0.72);\n"
	"    vec3 zenith = vec3(0.11, 0.24, 0.46);\n"
	"    vec3 col = mix(horiz, zenith, pow(t, 0.72));\n"
	"    FragColor = vec4(col, 1.0);\n"
	"}\n";

static const char s_ground_vs[] =
	"#version 300 es\n"
	"precision highp float;\n"
	"layout(location = 0) in vec2 a_uv;\n"
	"uniform mat4 uMVP;\n"
	"uniform mat4 uLightVP;\n"
	"uniform float uGroundRad;\n"
	"out vec3 vPos;\n"
	"out vec4 vSh;\n"
	"void main() {\n"
	"    vec2 xy = (a_uv * 2.0 - 1.0) * uGroundRad;\n"
	"    vPos = vec3(xy, 0.0);\n"
	"    vSh = uLightVP * vec4(vPos, 1.0);\n"
	"    gl_Position = uMVP * vec4(vPos, 1.0);\n"
	"}\n";

static const char s_ground_fs[] =
	"#version 300 es\n"
	"precision highp float;\n"
	"in vec3 vPos;\n"
	"in vec4 vSh;\n"
	"uniform sampler2D uShadowTex;\n"
	"uniform vec3 uSunDir;\n"
	"uniform float uGroundRad;\n"
	"out vec4 FragColor;\n"
	"float h2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }\n"
	"float vn(vec2 p) {\n"
	"    vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);\n"
	"    return mix(mix(h2(i), h2(i + vec2(1,0)), f.x), mix(h2(i + vec2(0,1)), h2(i + vec2(1,1)), f.x), f.y);\n"
	"}\n"
	"void main() {\n"
	"    float n1 = vn(vPos.xy * 0.035), n2 = vn(vPos.xy * 0.18);\n"
	"    vec3 grass = mix(vec3(0.055, 0.082, 0.030), vec3(0.118, 0.152, 0.052), n1 * 0.65 + n2 * 0.35);\n"
	"    /* Subtle 1-meter (45 wu) botanical scale reference grid on ground */\n"
	"    vec2 mCoord = vPos.xy / 45.0;\n"
	"    vec2 gDist = abs(fract(mCoord + 0.5) - 0.5);\n"
	"    float mLine = 1.0 - smoothstep(0.010, 0.024, min(gDist.x, gDist.y));\n"
	"    float nearFade = 1.0 - smoothstep(180.0, 720.0, length(vPos.xy));\n"
	"    grass = mix(grass, grass * 1.38 + vec3(0.020, 0.024, 0.014), mLine * 0.32 * nearFade);\n"
	"    vec3 sc = vSh.xyz * 0.5 + 0.5;\n"
	"    float vis = 1.0;\n"
	"    if (sc.x > 0.01 && sc.x < 0.99 && sc.y > 0.01 && sc.y < 0.99) {\n"
	"        float refD = sc.z - 0.0022;\n"
	"        float r = 1.2 / 2048.0;\n"
	"        vis = 0.25 * ((refD <= texture(uShadowTex, sc.xy + vec2( r, r)).r ? 1.0 : 0.0)\n"
	"                    + (refD <= texture(uShadowTex, sc.xy + vec2(-r, r)).r ? 1.0 : 0.0)\n"
	"                    + (refD <= texture(uShadowTex, sc.xy + vec2( r,-r)).r ? 1.0 : 0.0)\n"
	"                    + (refD <= texture(uShadowTex, sc.xy + vec2(-r,-r)).r ? 1.0 : 0.0));\n"
	"    }\n"
	"    float ndotl = max(0.0, normalize(uSunDir).z);\n"
	"    vec3 lit = grass * (vec3(1.06, 0.99, 0.87) * (0.98 * ndotl * mix(0.26, 1.0, vis)) + vec3(0.18, 0.24, 0.32));\n"
	"    float dist = length(vPos.xy);\n"
	"    vec3 horiz = vec3(0.42, 0.56, 0.72);\n"
	"    FragColor = vec4(mix(lit, horiz, smoothstep(uGroundRad * 0.38, uGroundRad * 0.96, dist)), 1.0);\n"
	"}\n";

/* Plant Shadow Pass (with exact alpha-cutout branchlet/grass card decoding) */
static const char s_plant_shad_vs[] =
	"#version 300 es\n"
	"precision highp float;\n"
	"layout(location = 0) in vec4 a_pos;\n"
	"layout(location = 1) in vec4 a_norm;\n"
	"layout(location = 2) in vec4 a_col;\n"
	"uniform mat4 uLightVP;\n"
	"out vec2 vCardUV;\n"
	"out float vMat;\n"
	"void main() {\n"
	"    bool hasCardU = (a_pos.w > 1.0);\n"
	"    float cardU = hasCardU ? ((floor(a_pos.w) - 1.0) / 249.0) : -1.0;\n"
	"    float mat = a_col.a;\n"
	"    float cardV = 0.5;\n"
	"    if (hasCardU && mat >= 0.198 && mat <= 0.425) {\n"
	"        if (mat < 0.239) cardV = clamp((mat - 0.200) / 0.038, 0.0, 1.0);\n"
	"        else if (mat < 0.279) cardV = clamp((mat - 0.240) / 0.038, 0.0, 1.0);\n"
	"        else if (mat < 0.319) cardV = clamp((mat - 0.280) / 0.038, 0.0, 1.0);\n"
	"        else if (mat < 0.354) cardV = clamp((mat - 0.320) / 0.030, 0.0, 1.0);\n"
	"        else if (mat < 0.388) cardV = clamp((mat - 0.356) / 0.030, 0.0, 1.0);\n"
	"        else cardV = clamp((mat - 0.390) / 0.030, 0.0, 1.0);\n"
	"    }\n"
	"    vCardUV = vec2(cardU, cardV);\n"
	"    vMat = mat;\n"
	"    gl_Position = uLightVP * vec4(a_pos.xyz, 1.0);\n"
	"}\n";

static const char s_plant_shad_fs[] =
	"#version 300 es\n"
	"precision highp float;\n"
	"in vec2 vCardUV;\n"
	"in float vMat;\n"
	"uniform sampler2D uBranchletTex;\n"
	"uniform sampler2D uGrassTex;\n"
	"out vec4 FragColor;\n"
	"void main() {\n"
	"    float mat = vMat;\n"
	"    bool isFoliage = (mat >= 0.18 && mat <= 0.425);\n"
	"    bool isFolCore = (mat >= 0.18 && mat < 0.195);\n"
	"    if (isFoliage && !isFolCore && vCardUV.x >= 0.0) {\n"
	"        bool isFolConifer   = (mat >= 0.198 && mat < 0.239);\n"
	"        bool isFolOvate     = (mat >= 0.239 && mat < 0.279);\n"
	"        bool isFolLobed     = (mat >= 0.279 && mat < 0.319);\n"
	"        bool isFolGrass     = (mat >= 0.354 && mat <= 0.425);\n"
	"        bool isFolGrassTall = (mat >= 0.388 && mat <= 0.425);\n"
	"        float a;\n"
	"        if (isFolGrass) {\n"
	"            vec2 uv = vec2((isFolGrassTall ? 0.5 : 0.0) + 0.004 + clamp(vCardUV.x, 0.0, 1.0) * 0.492,\n"
	"                           0.004 + clamp(vCardUV.y, 0.0, 1.0) * 0.992);\n"
	"            a = texture(uGrassTex, uv).a;\n"
	"        } else {\n"
	"            vec2 off = isFolConifer ? vec2(0.0, 0.0) : (isFolOvate ? vec2(0.5, 0.0) : (isFolLobed ? vec2(0.0, 0.5) : vec2(0.5, 0.5)));\n"
	"            vec2 uv = off + vec2(0.006 + clamp(vCardUV.x, 0.0, 1.0) * 0.488,\n"
	"                                 0.006 + clamp(vCardUV.y, 0.0, 1.0) * 0.488);\n"
	"            a = texture(uBranchletTex, uv).a;\n"
	"        }\n"
	"        if (a < 0.36) discard;\n"
	"    }\n"
	"    FragColor = vec4(1.0);\n"
	"}\n";

/* Plant Color Pass: Faithful to nd_seven_gl_shaders_entities.c */
static const char s_plant_vs[] =
	"#version 300 es\n"
	"precision highp float;\n"
	"layout(location = 0) in vec4 a_pos;\n"
	"layout(location = 1) in vec4 a_norm;\n"
	"layout(location = 2) in vec4 a_col;\n"
	"uniform mat4 uMVP;\n"
	"uniform mat4 uLightVP;\n"
	"out vec3 vPos;\n"
	"out vec3 vNorm;\n"
	"out vec4 vCol;\n"
	"out float vAO;\n"
	"out vec2 vCardUV;\n"
	"out vec4 vSh;\n"
	"void main() {\n"
	"    bool hasCardU = (a_pos.w > 1.0);\n"
	"    float cardU = hasCardU ? ((floor(a_pos.w) - 1.0) / 249.0) : -1.0;\n"
	"    float mat = a_col.a;\n"
	"    float cardV = 0.5;\n"
	"    if (hasCardU && mat >= 0.198 && mat <= 0.425) {\n"
	"        if (mat < 0.239) cardV = clamp((mat - 0.200) / 0.038, 0.0, 1.0);\n"
	"        else if (mat < 0.279) cardV = clamp((mat - 0.240) / 0.038, 0.0, 1.0);\n"
	"        else if (mat < 0.319) cardV = clamp((mat - 0.280) / 0.038, 0.0, 1.0);\n"
	"        else if (mat < 0.354) cardV = clamp((mat - 0.320) / 0.030, 0.0, 1.0);\n"
	"        else if (mat < 0.388) cardV = clamp((mat - 0.356) / 0.030, 0.0, 1.0);\n"
	"        else cardV = clamp((mat - 0.390) / 0.030, 0.0, 1.0);\n"
	"    }\n"
	"    vPos = a_pos.xyz;\n"
	"    vNorm = a_norm.xyz;\n"
	"    vAO = a_norm.w;\n"
	"    vCol = a_col;\n"
	"    vCardUV = vec2(cardU, cardV);\n"
	"    vSh = uLightVP * vec4(a_pos.xyz, 1.0);\n"
	"    gl_Position = uMVP * vec4(a_pos.xyz, 1.0);\n"
	"}\n";

static const char s_plant_fs[] =
	"#version 300 es\n"
	"precision highp float;\n"
	"in vec3 vPos;\n"
	"in vec3 vNorm;\n"
	"in vec4 vCol;\n"
	"in float vAO;\n"
	"in vec2 vCardUV;\n"
	"in vec4 vSh;\n"
	"uniform vec3 uCamPos;\n"
	"uniform vec3 uSunDir;\n"
	"uniform sampler2D uShadowTex;\n"
	"uniform sampler2D uBranchletTex;\n"
	"uniform sampler2D uBranchletNorm;\n"
	"uniform sampler2D uGrassTex;\n"
	"uniform sampler2D uGrassNorm;\n"
	"uniform sampler2D uBarkTex;\n"
	"uniform sampler2D uBarkNorm;\n"
	"out vec4 FragColor;\n"
	"vec3 to_lin(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }\n"
	"vec2 branchlet_uv(vec2 cuv, bool isCon, bool isOv, bool isLob) {\n"
	"    vec2 off = isCon ? vec2(0.0, 0.0) : (isOv ? vec2(0.5, 0.0) : (isLob ? vec2(0.0, 0.5) : vec2(0.5, 0.5)));\n"
	"    return off + vec2(0.006 + clamp(cuv.x, 0.0, 1.0) * 0.488, 0.006 + clamp(cuv.y, 0.0, 1.0) * 0.488);\n"
	"}\n"
	"vec2 grass_uv(vec2 cuv, bool isTall) {\n"
	"    return vec2((isTall ? 0.5 : 0.0) + 0.004 + clamp(cuv.x, 0.0, 1.0) * 0.492,\n"
	"                0.004 + clamp(cuv.y, 0.0, 1.0) * 0.992);\n"
	"}\n"
	"void main() {\n"
	"    float mat = vCol.a;\n"
	"    bool isBark         = (mat < 0.18);\n"
	"    bool isFoliage      = (mat >= 0.18 && mat <= 0.425);\n"
	"    bool isFolCore      = (mat >= 0.18 && mat < 0.195);\n"
	"    bool isFolConifer   = (mat >= 0.198 && mat < 0.239);\n"
	"    bool isFolOvate     = (mat >= 0.239 && mat < 0.279);\n"
	"    bool isFolLobed     = (mat >= 0.279 && mat < 0.319);\n"
	"    bool isFolGrass     = (mat >= 0.354 && mat <= 0.425);\n"
	"    bool isFolGrassTall = (mat >= 0.388 && mat <= 0.425);\n"
	"    bool isFlower       = (mat > 0.425 && mat <= 0.55);\n"
	"    bool hasBrCard      = (isFoliage && !isFolCore && vCardUV.x >= 0.0);\n"
	"    vec4 brSample = vec4(0.55, 0.5, 0.0, 1.0);\n"
	"    if (hasBrCard) {\n"
	"        brSample = isFolGrass ? texture(uGrassTex, grass_uv(vCardUV, isFolGrassTall))\n"
	"                              : texture(uBranchletTex, branchlet_uv(vCardUV, isFolConifer, isFolOvate, isFolLobed));\n"
	"        if (brSample.a < 0.34) discard;\n"
	"    }\n"
	"    vec3 albedo = vCol.rgb;\n"
	"    if (isFoliage) {\n"
	"        float outerLift = mix(0.84, 1.08, smoothstep(0.24, 0.90, clamp(vAO, 0.0, 1.0)));\n"
	"        albedo = clamp(pow(max(albedo, vec3(0.002)), vec3(0.92)) * outerLift, 0.0, 1.0);\n"
	"    } else if (isBark) {\n"
	"        albedo = clamp(pow(max(albedo, vec3(0.002)), vec3(0.92)) * 1.08, 0.0, 1.0);\n"
	"    }\n"
	"    albedo = to_lin(albedo);\n"
	"    vec3 N = normalize(vNorm);\n"
	"    if (!gl_FrontFacing) {\n"
	"        if (isFoliage || isFlower)\n"
	"            N = normalize(vec3(N.xy * 0.65, -0.22 - 0.24 * (1.0 - clamp(vAO, 0.0, 1.0))));\n"
	"        else\n"
	"            N = -N;\n"
	"    }\n"
	"    vec3 V = normalize(uCamPos - vPos);\n"
	"    vec3 L = normalize(uSunDir);\n"
	"    float microAO = 1.0;\n"
	"    float brTrans = 0.72;\n"
	"    if (isBark) {\n"
	"        int barkClass = int(floor(mat * 200.0 + 0.5));\n"
	"        vec3 tw = pow(abs(N), vec3(4.0));\n"
	"        tw /= max(1e-4, tw.x + tw.y + tw.z);\n"
	"        vec2 bs = (barkClass == 2) ? vec2(0.018, 0.072)\n"
	"                : ((barkClass == 1) ? vec2(0.046, 0.024)\n"
	"                : ((barkClass == 3) ? vec2(0.042, 0.018)\n"
	"                : ((barkClass == 4) ? vec2(0.028, 0.056) : vec2(0.056, 0.014))));\n"
	"        vec2 uvYZ = vec2(vPos.y, vPos.z) * bs;\n"
	"        vec2 uvXZ = vec2(vPos.x, vPos.z) * bs;\n"
	"        vec2 uvXY = vPos.xy * bs.x;\n"
	"        vec4 bDet = texture(uBarkTex, uvYZ) * tw.x + texture(uBarkTex, uvXZ) * tw.y + texture(uBarkTex, uvXY) * tw.z;\n"
	"        vec4 bNrm = texture(uBarkNorm, uvYZ) * tw.x + texture(uBarkNorm, uvXZ) * tw.y + texture(uBarkNorm, uvXY) * tw.z;\n"
	"        vec2 bTexN = (bNrm.rg - 0.5) * 2.0;\n"
	"        N = normalize(N + vec3(-bTexN.x * 0.58, -bTexN.y * 0.48, (bNrm.b - 0.5) * 0.24));\n"
	"        microAO *= clamp(0.68 + 0.42 * bDet.b, 0.42, 1.16);\n"
	"        albedo = clamp(albedo * (0.82 + 0.30 * bDet.r), 0.0, 1.0);\n"
	"    } else if (hasBrCard) {\n"
	"        if (isFolGrass) {\n"
	"            vec4 gN = texture(uGrassNorm, grass_uv(vCardUV, isFolGrassTall));\n"
	"            float rollN = (brSample.g - 0.5) * 2.0;\n"
	"            vec2 gxy = (gN.rg - 0.5) * 2.0;\n"
	"            brTrans = gN.a;\n"
	"            vec3 strawCol = mix(albedo * vec3(1.08, 1.00, 0.72), vec3(0.28, 0.20, 0.06), 0.30) * (0.84 + 0.26 * brSample.r);\n"
	"            vec3 bladeCol = clamp(albedo * (0.76 + 0.36 * brSample.r), 0.0, 1.0);\n"
	"            albedo = mix(bladeCol, strawCol, brSample.b * 0.16);\n"
	"            N = normalize(N + vec3(gxy.x * 0.36 + rollN * 0.18, gxy.y * 0.36 - rollN * 0.12, (gN.b - 0.42) * 0.34));\n"
	"            microAO *= clamp(0.76 + 0.42 * brSample.r, 0.62, 1.18);\n"
	"        } else {\n"
	"            vec4 brN = texture(uBranchletNorm, branchlet_uv(vCardUV, isFolConifer, isFolOvate, isFolLobed));\n"
	"            float rollN = (brSample.g - 0.5) * 2.0;\n"
	"            vec2 txy = (brN.rg - 0.5) * 2.0;\n"
	"            brTrans = brN.a;\n"
	"            vec3 twigCol = mix(albedo * 0.68, vec3(0.164, 0.093, 0.036), 0.52) * (0.88 + 0.28 * brSample.r);\n"
	"            vec3 leafCol = clamp(albedo * (0.82 + 0.44 * brSample.r), 0.0, 1.0);\n"
	"            albedo = mix(leafCol, twigCol, brSample.b * 0.85);\n"
	"            N = normalize(N + vec3(txy.x * 0.52 + rollN * 0.22, txy.y * 0.52 - rollN * 0.16, (brN.b - 0.45) * 0.34));\n"
	"            microAO *= clamp(0.80 + 0.42 * brSample.r * (0.88 + 0.24 * brN.b), 0.72, 1.20);\n"
	"        }\n"
	"    }\n"
	"    /* Shadow map visibility */\n"
	"    vec3 sc = vSh.xyz * 0.5 + 0.5;\n"
	"    float shVis = 1.0;\n"
	"    if (sc.x > 0.01 && sc.x < 0.99 && sc.y > 0.01 && sc.y < 0.99) {\n"
	"        float bias = isFoliage ? 0.0045 : 0.0028;\n"
	"        float refD = sc.z - bias;\n"
	"        float r = 1.1 / 2048.0;\n"
	"        shVis = 0.25 * ((refD <= texture(uShadowTex, sc.xy + vec2( r, r)).r ? 1.0 : 0.0)\n"
	"                      + (refD <= texture(uShadowTex, sc.xy + vec2(-r, r)).r ? 1.0 : 0.0)\n"
	"                      + (refD <= texture(uShadowTex, sc.xy + vec2( r,-r)).r ? 1.0 : 0.0)\n"
	"                      + (refD <= texture(uShadowTex, sc.xy + vec2(-r,-r)).r ? 1.0 : 0.0));\n"
	"    }\n"
	"    float ndotl = max(0.0, dot(N, L));\n"
	"    float ndotv = max(0.0, dot(N, V));\n"
	"    float wrapDiff = clamp((dot(N, L) + 0.42) / 1.42, 0.0, 1.0);\n"
	"    float diff = mix(ndotl, wrapDiff, isFoliage ? 0.44 : 0.20);\n"
	"    float vAOc = clamp(vAO, 0.0, 1.0);\n"
	"    float cavityAO = isFoliage ? mix(0.28, 1.06, vAOc) : mix(0.46, 1.06, vAOc);\n"
	"    float contactAO = mix(0.58, 1.0, smoothstep(0.0, 5.2, vPos.z));\n"
	"    float ao = clamp(cavityAO * contactAO * microAO, isFoliage ? 0.20 : 0.30, 1.14);\n"
	"    float selfVis = mix(isFoliage ? 0.35 : 0.28, 1.0, shVis) * mix(0.25, 1.0, smoothstep(0.22, 0.80, vAOc));\n"
	"    vec3 ambCol = mix(vec3(0.48, 0.64, 0.50), vec3(1.12, 1.24, 1.38), clamp(0.5 + 0.5 * N.z, 0.0, 1.0));\n"
	"    vec3 sunCol = vec3(1.06, 0.99, 0.88);\n"
	"    vec3 lit = albedo * (ambCol * 0.38 + sunCol * (0.92 * diff * selfVis)) * ao;\n"
	"    if (isFoliage || isFlower) {\n"
	"        vec3 H = normalize(L + V);\n"
	"        float backTrans = max(0.0, dot(-N, L) + 0.34);\n"
	"        float rimTrans  = (1.0 - ndotv) * max(0.0, L.z);\n"
	"        float sss = (0.48 * backTrans + 0.32 * rimTrans) * smoothstep(0.32, 0.90, vAOc) * (hasBrCard ? (0.25 + 1.05 * brTrans) : 0.65);\n"
	"        lit += albedo * vec3(0.22, 0.42, 0.03) * (sss * 0.55 * mix(0.35, 1.0, shVis));\n"
	"        float fres = 0.04 + 0.20 * pow(1.0 - ndotv, 4.0);\n"
	"        lit += mix(albedo, vec3(1.0, 0.97, 0.84), 0.35) * (pow(max(0.0, dot(N, H)), 20.0) * fres * 0.36 * selfVis);\n"
	"    }\n"
	"    FragColor = vec4(lit, 1.0);\n"
	"}\n";

static const char s_post_vs[] =
	"#version 300 es\n"
	"precision highp float;\n"
	"layout(location = 0) in vec2 a_uv;\n"
	"out vec2 vUv;\n"
	"void main() { vUv = a_uv; gl_Position = vec4(a_uv * 2.0 - 1.0, 0.0, 1.0); }\n";

static const char s_post_fs[] =
	"#version 300 es\n"
	"precision highp float;\n"
	"in vec2 vUv;\n"
	"uniform sampler2D uHdrTex;\n"
	"out vec4 FragColor;\n"
	"void main() {\n"
	"    vec3 x = max(texture(uHdrTex, vUv).rgb * 1.15, vec3(0.0));\n"
	"    vec3 mapped = (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14);\n"
	"    FragColor = vec4(pow(clamp(mapped, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);\n"
	"}\n";

/* =========================================================================
 * Procedural Foliage / Grass / Bark Texture Uploaders (with real mip chains)
 * ========================================================================= */
typedef void (*downsample_fn)(const uint8_t *src, int sw, int sh, uint8_t *dst);

static GLuint
upload_mip_tex(const uint8_t *lvl0, int w, int h, int levels, int wrap, downsample_fn ds_fn)
{
	GLuint tex = glCreateTexture();
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels - 1);

	uint8_t *cur = (uint8_t *)malloc((size_t)w * (size_t)h * 4u);
	uint8_t *nxt = (uint8_t *)malloc((size_t)w * (size_t)h * 4u);
	memcpy(cur, lvl0, (size_t)w * (size_t)h * 4u);
	int cw = w, ch = h;
	for (int lv = 0; lv < levels; lv++) {
		glTexImage2D(GL_TEXTURE_2D, lv, GL_RGBA8, cw, ch, 0, GL_RGBA, GL_UNSIGNED_BYTE, cur);
		if (lv + 1 < levels) {
			ds_fn(cur, cw, ch, nxt);
			cw = (cw > 1) ? (cw >> 1) : 1;
			ch = (ch > 1) ? (ch >> 1) : 1;
			uint8_t *tmp = cur; cur = nxt; nxt = tmp;
		}
	}
	free(cur);
	free(nxt);
	return tex;
}

typedef struct {
	GLuint branchlet_tex, branchlet_norm;
	GLuint grass_tex, grass_norm;
	GLuint bark_tex, bark_norm;
	GLuint sky_prog, ground_prog, plant_shad_prog, plant_prog, post_prog;
	GLuint quad_vao, plant_vao, plant_vbo, plant_ibo;
	GLuint shad_fbo, shad_tex;
	GLuint hdr_fbo, hdr_tex, hdr_rbo;
	lam_webgl_surface_t *surf;
} renderer_t;

typedef struct {
	float min_x, max_x, min_y, max_y, min_z, max_z;
	float low_r;   /* max horizontal radius in z < 85 wu (human clearance zone) */
	float crown_r; /* max horizontal radius overall */
} plant_bbox_t;

static plant_bbox_t
measure_plant_mesh(const nd_mesh3d_vert_t *verts, uint32_t vcount)
{
	plant_bbox_t bb = { 1e9f, -1e9f, 1e9f, -1e9f, 1e9f, -1e9f, 0.0f, 0.0f };
	for (uint32_t i = 0; i < vcount; i++) {
		float x = verts[i].pos[0], y = verts[i].pos[1], z = verts[i].pos[2];
		if (!isfinite(x) || !isfinite(y) || !isfinite(z)) {
			fprintf(stderr, "FAIL: non-finite vertex in plant mesh at idx %u\n", i);
			exit(1);
		}
		if (x < bb.min_x) bb.min_x = x;
		if (x > bb.max_x) bb.max_x = x;
		if (y < bb.min_y) bb.min_y = y;
		if (y > bb.max_y) bb.max_y = y;
		if (z < bb.min_z) bb.min_z = z;
		if (z > bb.max_z) bb.max_z = z;
		float r = sqrtf(x * x + y * y);
		if (r > bb.crown_r) bb.crown_r = r;
		if (z >= 4.0f && z <= 88.0f && r > bb.low_r) bb.low_r = r;
	}
	if (bb.min_z < 0.0f) bb.min_z = 0.0f;
	return bb;
}

static nd_mob_actor_in_t
make_human_actor(float x, float y, float yaw)
{
	nd_mob_actor_in_t a;
	memset(&a, 0, sizeof(a));
	a.ref = 1001u;
	a.dna = creature_dna_human_default(1001u);
	a.dna.arch.biped.garment_top = 0u; /* ranger tunic for clear outdoor contrast against green foliage */
	a.dna.arch.biped.hair_style = 1u;
	a.dna.arch.biped.hair_length = 0.45f;
	a.dna.palette[0] = 0xEAC0A2FFu;
	a.dna.palette[1] = 0x4A2E1CFFu;
	a.dna.palette[2] = 0x8A3228FFu; /* warm brick-crimson tunic: unmistakably distinct from green foliage & brown bark */
	a.dna.palette[3] = 0x3C342EFFu;
	a.state.age = 0.55f;
	a.state.weight = 0.58f;
	a.state.seed = 1001u;
	a.world_x = a.rel_x = x;
	a.world_y = a.rel_y = y;
	a.world_z = a.rel_z = 0.0f;
	a.yaw_rad = yaw;
	a.scale_wu_per_m = WU_PER_M;
	a.water_z = -1000.0f;
	a.alpha = 1.0f;
	a.flags = ND_MOB_ACT_HAS_ANIM_PARAMS;
	a.anim.anim_sec = 0.4f;
	return a;
}

/* Render one plant + human frame into a top-down SNAP_W x SNAP_H RGBA buffer,
 * verify visual telemetry (edge energy, non-blank, non-saturated), and stamp labels. */
static double
render_plant_human_shot(renderer_t *r,
                        const nd_mesh3d_vert_t *verts, uint32_t vcount,
                        const uint32_t *indices, uint32_t icount,
                        const plant_bbox_t *bb,
                        int closeup_mode,
                        const char *line1, const char *line2,
                        uint8_t *out_topdown_rgba)
{
	/* Upload this species mesh */
	glBindVertexArray(r->plant_vao);
	glBindBuffer(GL_ARRAY_BUFFER, r->plant_vbo);
	glBufferData(GL_ARRAY_BUFFER, verts, (size_t)vcount * sizeof(nd_mesh3d_vert_t), GL_STATIC_DRAW);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, r->plant_ibo);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices, (size_t)icount * sizeof(uint32_t), GL_STATIC_DRAW);
	glBindVertexArray(0);

	/* Place 1.69 m human cleanly on screen-left (+X in camera looking from +Y to -Y)
	 * just outside the plant's lower-height clearance radius so neither clips nor hides the other. */
	float human_x = bb->low_r + (bb->max_z >= 100.0f ? 28.0f : 18.0f);
	if (bb->max_z >= 100.0f && human_x < 46.0f) human_x = 46.0f;
	if (bb->max_z >= 100.0f && human_x > bb->crown_r + 34.0f) human_x = bb->crown_r + 34.0f;
	float human_y = (bb->max_z >= 100.0f) ? fminf(bb->low_r * 0.30f + 16.0f, 44.0f) : 6.0f;

	nd_mob_actor_in_t human = make_human_actor(human_x, human_y, -0.32f);
	nd_mob_gl_sync(&human, 1u, 0.016f);

	/* Compute union bounding box of {plant, human} (or tight lower-body + plant in closeup_mode) */
	float u_min_x = bb->min_x;
	float u_max_x = fmaxf(bb->max_x, human_x + 18.0f);
	float u_max_z = closeup_mode ? fmaxf(bb->max_z * 1.18f, 32.0f)
	                             : fmaxf(bb->max_z, HUMAN_H_WU);
	float u_span_x = (u_max_x - u_min_x);
	float u_span_z = u_max_z;
	float cx = 0.5f * (u_min_x + u_max_x);
	float cz = 0.50f * u_span_z;

	/* Fit union bounding box cleanly inside 38-deg vertical FOV (4:3 aspect) with ~14% breathing room */
	const float fovy = 38.0f * (3.14159265f / 180.0f);
	const float aspect = (float)SNAP_W / (float)SNAP_H;
	float tan_v = tanf(fovy * 0.5f);
	float tan_h = tan_v * aspect;
	float dist_v = (u_span_z * 0.62f) / tan_v;
	float dist_h = (u_span_x * 0.60f) / tan_h;
	float cam_dist = fmaxf(dist_v, dist_h) + fmaxf(bb->max_y, human_y) + 12.0f;
	if (cam_dist < 48.0f) cam_dist = 48.0f;

	/* Natural outdoor viewing height: eye-level (~1.7 m) for medium/tall trees, gently elevated for herbs */
	float eye_z = closeup_mode ? fmaxf(cz * 1.12f, 18.0f)
	                           : fmaxf(cz * 0.92f, fminf(72.0f, u_span_z * 0.68f));
	float eye[3] = { cx + cam_dist * 0.06f, cam_dist, eye_z };
	float tgt[3] = { cx, 0.0f, cz };
	float up[3]  = { 0.0f, 0.0f, 1.0f };

	float sun[3] = { -0.52f, 0.56f, 0.64f };
	float slen = sqrtf(sun[0]*sun[0] + sun[1]*sun[1] + sun[2]*sun[2]);
	sun[0] /= slen; sun[1] /= slen; sun[2] /= slen;

	float shad_r = fmaxf(u_span_x, u_span_z) * 0.88f + 45.0f;
	float l_eye[3] = { cx + sun[0] * shad_r * 2.2f, sun[1] * shad_r * 2.2f, cz + sun[2] * shad_r * 2.2f };
	float l_view[16], l_proj[16], light_vp[16];
	mat4_lookat(l_eye, tgt, up, l_view);
	mat4_ortho(-shad_r, shad_r, -shad_r, shad_r, shad_r * 0.15f, shad_r * 5.0f, l_proj);
	mat4_mul(l_proj, l_view, light_vp);

	/* 1. Directional Shadow Map Pass (Plant + Human) */
	glBindFramebuffer(GL_FRAMEBUFFER, r->shad_fbo);
	glViewport(0, 0, SHAD_SZ, SHAD_SZ);
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_TRUE);
	glDisable(GL_CULL_FACE);
	glClear(GL_DEPTH_BUFFER_BIT);

	glUseProgram(r->plant_shad_prog);
	glUniformMatrix4fv(glGetUniformLocation(r->plant_shad_prog, "uLightVP", 8), 1, GL_FALSE, light_vp);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, r->branchlet_tex);
	glUniform1i(glGetUniformLocation(r->plant_shad_prog, "uBranchletTex", 13), 0);
	glActiveTexture(GL_TEXTURE0 + 1);
	glBindTexture(GL_TEXTURE_2D, r->grass_tex);
	glUniform1i(glGetUniformLocation(r->plant_shad_prog, "uGrassTex", 9), 1);
	glBindVertexArray(r->plant_vao);
	glDrawElements(GL_TRIANGLES, (GLsizei)icount, GL_UNSIGNED_INT, 0);
	glBindVertexArray(0);

	nd_mob_shadow_pass_t spass;
	memset(&spass, 0, sizeof(spass));
	memcpy(spass.light_vp, light_vp, sizeof(light_vp));
	spass.sea_level = -1000.0f;
	int shd = nd_mob_gl_draw_shadow(&spass);
	assert(shd > 0);

	/* 2. HDR Color Pass: Sky + Meadow Ground + Plant + Human */
	float view[16], proj[16], mvp[16];
	float znear = fmaxf(1.0f, cam_dist * 0.008f);
	float zfar  = fmaxf(3200.0f, cam_dist * 8.0f);
	mat4_lookat(eye, tgt, up, view);
	mat4_persp(fovy, aspect, znear, zfar, proj);
	mat4_mul(proj, view, mvp);

	glBindFramebuffer(GL_FRAMEBUFFER, r->hdr_fbo);
	glViewport(0, 0, SNAP_W, SNAP_H);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	/* 2a. Sky gradient */
	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glDisable(GL_BLEND);
	glDisable(GL_CULL_FACE);
	glUseProgram(r->sky_prog);
	glBindVertexArray(r->quad_vao);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glBindVertexArray(0);

	/* 2b. Ground with 1m scale grid + shadows */
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_TRUE);
	float ground_rad = fmaxf(1600.0f, cam_dist * 3.2f);
	glUseProgram(r->ground_prog);
	glActiveTexture(GL_TEXTURE0 + 12);
	glBindTexture(GL_TEXTURE_2D, r->shad_tex);
	glUniform1i(glGetUniformLocation(r->ground_prog, "uShadowTex", 10), 12);
	glUniformMatrix4fv(glGetUniformLocation(r->ground_prog, "uMVP", 4), 1, GL_FALSE, mvp);
	glUniformMatrix4fv(glGetUniformLocation(r->ground_prog, "uLightVP", 8), 1, GL_FALSE, light_vp);
	glUniform3fv(glGetUniformLocation(r->ground_prog, "uSunDir", 7), 1, sun);
	glUniform1f(glGetUniformLocation(r->ground_prog, "uGroundRad", 10), ground_rad);
	glBindVertexArray(r->quad_vao);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glBindVertexArray(0);

	/* 2c. Plant 3D mesh (double-sided for foliage branchlet cards) */
	glDisable(GL_CULL_FACE);
	glUseProgram(r->plant_prog);
	glUniformMatrix4fv(glGetUniformLocation(r->plant_prog, "uMVP", 4), 1, GL_FALSE, mvp);
	glUniformMatrix4fv(glGetUniformLocation(r->plant_prog, "uLightVP", 8), 1, GL_FALSE, light_vp);
	glUniform3fv(glGetUniformLocation(r->plant_prog, "uCamPos", 7), 1, eye);
	glUniform3fv(glGetUniformLocation(r->plant_prog, "uSunDir", 7), 1, sun);
	glActiveTexture(GL_TEXTURE0 + 12);
	glBindTexture(GL_TEXTURE_2D, r->shad_tex);
	glUniform1i(glGetUniformLocation(r->plant_prog, "uShadowTex", 10), 12);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, r->branchlet_tex);
	glUniform1i(glGetUniformLocation(r->plant_prog, "uBranchletTex", 13), 0);
	glActiveTexture(GL_TEXTURE0 + 1);
	glBindTexture(GL_TEXTURE_2D, r->branchlet_norm);
	glUniform1i(glGetUniformLocation(r->plant_prog, "uBranchletNorm", 14), 1);
	glActiveTexture(GL_TEXTURE0 + 2);
	glBindTexture(GL_TEXTURE_2D, r->grass_tex);
	glUniform1i(glGetUniformLocation(r->plant_prog, "uGrassTex", 9), 2);
	glActiveTexture(GL_TEXTURE0 + 3);
	glBindTexture(GL_TEXTURE_2D, r->grass_norm);
	glUniform1i(glGetUniformLocation(r->plant_prog, "uGrassNorm", 10), 3);
	glActiveTexture(GL_TEXTURE0 + 4);
	glBindTexture(GL_TEXTURE_2D, r->bark_tex);
	glUniform1i(glGetUniformLocation(r->plant_prog, "uBarkTex", 8), 4);
	glActiveTexture(GL_TEXTURE0 + 5);
	glBindTexture(GL_TEXTURE_2D, r->bark_norm);
	glUniform1i(glGetUniformLocation(r->plant_prog, "uBarkNorm", 9), 5);
	glBindVertexArray(r->plant_vao);
	glDrawElements(GL_TRIANGLES, (GLsizei)icount, GL_UNSIGNED_INT, 0);
	glBindVertexArray(0);

	/* 2d. 1.69 m Human actor (exact external/nd-mob-gl renderer) */
	nd_mob_frame_t frame;
	memset(&frame, 0, sizeof(frame));
	memcpy(frame.mvp, mvp, sizeof(mvp));
	memcpy(frame.shadow_vp, light_vp, sizeof(light_vp));
	memcpy(frame.cam_pos, eye, sizeof(float) * 3u);
	memcpy(frame.sun_dir, sun, sizeof(float) * 3u);
	frame.east[0]  = 1.0f;
	frame.south[1] = 1.0f;
	frame.up[2]    = 1.0f;
	frame.sky_col[0] = 0.56f; frame.sky_col[1] = 0.72f; frame.sky_col[2] = 0.88f;
	frame.shadow_tex_unit = 12u;
	frame.shadow_active   = 1u;
	frame.fog_start       = ground_rad * 0.45f;
	frame.fog_end         = ground_rad * 1.10f;
	frame.sea_level       = -1000.0f;
	frame.atmo_intensity  = 0.25f;
	int col_draws = nd_mob_gl_draw_color(&frame);
	assert(col_draws > 0);

	/* 3. ACES Filmic Tone Mapping + sRGB Gamma */
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glViewport(0, 0, SNAP_W, SNAP_H);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glUseProgram(r->post_prog);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, r->hdr_tex);
	glUniform1i(glGetUniformLocation(r->post_prog, "uHdrTex", 7), 0);
	glBindVertexArray(r->quad_vao);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glBindVertexArray(0);
	glUseProgram(0);

	/* Read back bottom-up RGBA and flip to top-down */
	uint8_t *raw = (uint8_t *)malloc((size_t)SNAP_W * (size_t)SNAP_H * 4u);
	lam_webgl_surface_read_rgba(r->surf, 0, 0, SNAP_W, SNAP_H, raw);
	for (int y = 0; y < SNAP_H; y++) {
		memcpy(out_topdown_rgba + (size_t)y * (size_t)SNAP_W * 4u,
		       raw + (size_t)(SNAP_H - 1 - y) * (size_t)SNAP_W * 4u,
		       (size_t)SNAP_W * 4u);
	}
	free(raw);

	/* Quantitative image validation before stamping HUD text */
	double grad_sum = 0.0;
	uint64_t total_px = (uint64_t)SNAP_W * (uint64_t)SNAP_H;
	uint64_t near_black = 0, near_white = 0;
	for (int y = 0; y < SNAP_H; y++) {
		const uint8_t *row = out_topdown_rgba + (size_t)y * (size_t)SNAP_W * 4u;
		for (int x = 0; x < SNAP_W; x++) {
			uint32_t rv = row[x * 4 + 0], gv = row[x * 4 + 1], bv = row[x * 4 + 2];
			uint32_t l = (rv * 77u + gv * 150u + bv * 29u) >> 8u;
			if (l <= 6u) near_black++;
			if (rv >= 252u && gv >= 252u && bv >= 252u) near_white++;
			if (x > 0 && y > 0) {
				const uint8_t *pl = &row[(x - 1) * 4];
				const uint8_t *pu = &out_topdown_rgba[((size_t)(y - 1) * (size_t)SNAP_W + (size_t)x) * 4u];
				grad_sum += (double)(abs((int)rv - (int)pl[0]) + abs((int)gv - (int)pl[1]) + abs((int)bv - (int)pl[2])
				                   + abs((int)rv - (int)pu[0]) + abs((int)gv - (int)pu[1]) + abs((int)bv - (int)pu[2]));
			}
		}
	}
	double edge_e = grad_sum / (double)total_px;
	double black_pct = 100.0 * (double)near_black / (double)total_px;
	double white_pct = 100.0 * (double)near_white / (double)total_px;
	if (edge_e < 2.0 || black_pct > 5.0 || white_pct > 5.0) {
		fprintf(stderr, "FAIL: visual telemetry out of bounds for %s (edge=%.2f black=%.2f%% white=%.2f%%)\n",
		        line1, edge_e, black_pct, white_pct);
		exit(1);
	}

	draw_label_banner(out_topdown_rgba, SNAP_W, SNAP_H, line1, line2, 2);
	return edge_e;
}

int
main(int argc, char **argv)
{
	const char *out_dir = (argc > 1) ? argv[1] : "/tmp/plant_human_snap";
	if (init_headless_gl() != 0) return 1;

	renderer_t r;
	memset(&r, 0, sizeof(r));
	r.surf = lam_webgl_surface_create(SNAP_W, SNAP_H);
	if (!r.surf) { fprintf(stderr, "lam_webgl_surface_create failed\n"); return 1; }
	lam_webgl_begin(r.surf);

	nd_mob_gl_register_mem();
	nd_mob_gl_init(0);

	/* Bake & upload exact procedural botanical atlases from external/nd-plant */
	{
		uint8_t *fol = (uint8_t *)malloc((size_t)ND_FOL_ATLAS_SIZE * ND_FOL_ATLAS_SIZE * 4u);
		uint8_t *fol_n = (uint8_t *)malloc((size_t)ND_FOL_ATLAS_SIZE * ND_FOL_ATLAS_SIZE * 4u);
		nd_foliage_atlas_bake_level0(fol);
		nd_foliage_atlas_bake_normals_level0(fol, fol_n);
		r.branchlet_tex  = upload_mip_tex(fol,   ND_FOL_ATLAS_SIZE, ND_FOL_ATLAS_SIZE, ND_FOL_MIP_LEVELS, GL_CLAMP_TO_EDGE, nd_foliage_atlas_downsample);
		r.branchlet_norm = upload_mip_tex(fol_n, ND_FOL_ATLAS_SIZE, ND_FOL_ATLAS_SIZE, ND_FOL_MIP_LEVELS, GL_CLAMP_TO_EDGE, nd_foliage_atlas_downsample_normals);
		free(fol);
		free(fol_n);

		uint8_t *gr = (uint8_t *)malloc((size_t)ND_GRASS_ATLAS_W * ND_GRASS_ATLAS_H * 4u);
		uint8_t *gr_n = (uint8_t *)malloc((size_t)ND_GRASS_ATLAS_W * ND_GRASS_ATLAS_H * 4u);
		nd_grass_atlas_bake_level0(gr);
		nd_grass_atlas_bake_normals_level0(gr, gr_n);
		r.grass_tex  = upload_mip_tex(gr,   ND_GRASS_ATLAS_W, ND_GRASS_ATLAS_H, ND_GRASS_MIP_LEVELS, GL_CLAMP_TO_EDGE, nd_grass_atlas_downsample);
		r.grass_norm = upload_mip_tex(gr_n, ND_GRASS_ATLAS_W, ND_GRASS_ATLAS_H, ND_GRASS_MIP_LEVELS, GL_CLAMP_TO_EDGE, nd_foliage_atlas_downsample_normals);
		free(gr);
		free(gr_n);

		uint8_t *bk = (uint8_t *)malloc((size_t)ND_BARK_ATLAS_SIZE * ND_BARK_ATLAS_SIZE * 4u);
		uint8_t *bk_n = (uint8_t *)malloc((size_t)ND_BARK_ATLAS_SIZE * ND_BARK_ATLAS_SIZE * 4u);
		nd_bark_atlas_bake_level0(bk);
		nd_bark_atlas_bake_normals_level0(bk, bk_n);
		r.bark_tex  = upload_mip_tex(bk,   ND_BARK_ATLAS_SIZE, ND_BARK_ATLAS_SIZE, ND_BARK_MIP_LEVELS, GL_REPEAT, nd_bark_atlas_downsample);
		r.bark_norm = upload_mip_tex(bk_n, ND_BARK_ATLAS_SIZE, ND_BARK_ATLAS_SIZE, ND_BARK_MIP_LEVELS, GL_REPEAT, nd_bark_atlas_downsample_normals);
		free(bk);
		free(bk_n);
	}

	/* Shadow FBO */
	r.shad_fbo = glCreateFramebuffer();
	r.shad_tex = glCreateTexture();
	glBindTexture(GL_TEXTURE_2D, r.shad_tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, SHAD_SZ, SHAD_SZ, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
	glBindFramebuffer(GL_FRAMEBUFFER, r.shad_fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, r.shad_tex, 0);

	/* HDR Color FBO */
	r.hdr_fbo = glCreateFramebuffer();
	r.hdr_tex = glCreateTexture();
	r.hdr_rbo = glCreateRenderbuffer();
	glBindTexture(GL_TEXTURE_2D, r.hdr_tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, SNAP_W, SNAP_H, 0, GL_RGBA, GL_FLOAT, NULL);
	glBindRenderbuffer(GL_RENDERBUFFER, r.hdr_rbo);
	glRenderbufferStorageMultisample(GL_RENDERBUFFER, 0, GL_DEPTH_COMPONENT24, SNAP_W, SNAP_H);
	glBindFramebuffer(GL_FRAMEBUFFER, r.hdr_fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, r.hdr_tex, 0);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, r.hdr_rbo);

	/* Fullscreen / ground quad VAO */
	static const float quad_uvs[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
	r.quad_vao = glCreateVertexArray();
	GLuint quad_vbo = glCreateBuffer();
	glBindVertexArray(r.quad_vao);
	glBindBuffer(GL_ARRAY_BUFFER, quad_vbo);
	glBufferData(GL_ARRAY_BUFFER, quad_uvs, sizeof(quad_uvs), GL_STATIC_DRAW);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
	glBindVertexArray(0);

	/* Plant mesh VAO (matches nd_mesh3d_vert_t: 48-byte stride) */
	r.plant_vao = glCreateVertexArray();
	r.plant_vbo = glCreateBuffer();
	r.plant_ibo = glCreateBuffer();
	glBindVertexArray(r.plant_vao);
	glBindBuffer(GL_ARRAY_BUFFER, r.plant_vbo);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, r.plant_ibo);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(nd_mesh3d_vert_t), 0u);
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(nd_mesh3d_vert_t), 16u);
	glEnableVertexAttribArray(2);
	glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(nd_mesh3d_vert_t), 32u);
	glBindVertexArray(0);

	r.sky_prog        = compile_prog(s_sky_vs, s_sky_fs, "sky");
	r.ground_prog     = compile_prog(s_ground_vs, s_ground_fs, "ground");
	r.plant_shad_prog = compile_prog(s_plant_shad_vs, s_plant_shad_fs, "plant_shad");
	r.plant_prog      = compile_prog(s_plant_vs, s_plant_fs, "plant");
	r.post_prog       = compile_prog(s_post_vs, s_post_fs, "post");

	/* Mesh builder buffer (reused per species) */
	nd_mesh3d_vert_t *verts = (nd_mesh3d_vert_t *)malloc(65536u * sizeof(nd_mesh3d_vert_t));
	uint32_t *indices = (uint32_t *)malloc(262144u * sizeof(uint32_t));
	uint8_t *frame_rgba = (uint8_t *)malloc((size_t)SNAP_W * (size_t)SNAP_H * 4u);

	/* Contact sheets (all 31 species cleanly grouped):
	 *   contact_trees_conifers.png    : 3x2 grid (1440x720) — 6 conifers
	 *   contact_trees_broadleaf.png   : 4x3 grid (1920x1080) — 12 broadleaf, palm & bamboo trees
	 *   contact_shrubs_herbs.png      : 5x3 grid (2400x1080) — 13 tree-fern, shrubs, cacti, herbs & lichen (full human scale)
	 *   contact_shrubs_herbs_closeup.png: 4x3 grid (1920x1080) — 12 close-ups of species < 2.6 m beside human boots/legs */
	const int con_cols = 3, con_rows = 2;
	const int brd_cols = 4, brd_rows = 3;
	const int shb_cols = 5, shb_rows = 3;
	const int cls_cols = 4, cls_rows = 3;
	const int con_w = TILE_W * con_cols, con_h = TILE_H * con_rows;
	const int brd_w = TILE_W * brd_cols, brd_h = TILE_H * brd_rows;
	const int shb_w = TILE_W * shb_cols, shb_h = TILE_H * shb_rows;
	const int cls_w = TILE_W * cls_cols, cls_h = TILE_H * cls_rows;
	uint8_t *con_sheet = (uint8_t *)malloc((size_t)con_w * con_h * 4u);
	uint8_t *brd_sheet = (uint8_t *)malloc((size_t)brd_w * brd_h * 4u);
	uint8_t *shb_sheet = (uint8_t *)malloc((size_t)shb_w * shb_h * 4u);
	uint8_t *cls_sheet = (uint8_t *)malloc((size_t)cls_w * cls_h * 4u);
	for (size_t i = 0; i < (size_t)con_w * con_h; i++) { con_sheet[i*4+0]=22; con_sheet[i*4+1]=26; con_sheet[i*4+2]=32; con_sheet[i*4+3]=255; }
	for (size_t i = 0; i < (size_t)brd_w * brd_h; i++) { brd_sheet[i*4+0]=22; brd_sheet[i*4+1]=26; brd_sheet[i*4+2]=32; brd_sheet[i*4+3]=255; }
	for (size_t i = 0; i < (size_t)shb_w * shb_h; i++) { shb_sheet[i*4+0]=22; shb_sheet[i*4+1]=26; shb_sheet[i*4+2]=32; shb_sheet[i*4+3]=255; }
	for (size_t i = 0; i < (size_t)cls_w * cls_h; i++) { cls_sheet[i*4+0]=22; cls_sheet[i*4+1]=26; cls_sheet[i*4+2]=32; cls_sheet[i*4+3]=255; }
	int con_slot = 0, brd_slot = 0, shb_slot = 0, cls_slot = 0;
	uint64_t total_mature_verts = 0u, total_mature_indices = 0u;

	printf("SP  %-26s | TGT_M  ACT_M  CROWN_M | xHUMAN |  VERTS    TRIS | EDGE\n", "SPECIES");
	printf("----+----------------------------+-----------------------+--------+----------------+------\n");

	for (unsigned sp = 0; sp < ND_PLANT_MAX; sp++) {
		const nd_plant_spec_t *spec = &s_nd_plant_specs[sp];
		nd_mesh3d_builder_t b = { verts, 0u, 65536u, indices, 0u, 262144u };
		nd_mesh3d_slice_t slice;
		memset(&slice, 0, sizeof(slice));
		nd_m3d_build_plant_from_genes(&b, spec, 1 /* is_big */, 0 /* var_idx */,
		                              0xB07A0u + sp * 97u, &slice);
		assert(slice.vert_count > 0u && slice.idx_count > 0u);
		total_mature_verts   += slice.vert_count;
		total_mature_indices += slice.idx_count;

		plant_bbox_t bb = measure_plant_mesh(verts + slice.first_vert, slice.vert_count);
		float tgt_h_m = (float)spec->genes.big_h / WU_PER_M;
		float act_h_m = bb.max_z / WU_PER_M;
		float crown_w_m = (bb.max_x - bb.min_x) / WU_PER_M;
		float ratio_h = bb.max_z / HUMAN_H_WU;

		/* Enforce species metric scale invariant: actual height stays faithful to botanical target */
		if (act_h_m < tgt_h_m * 0.50f || act_h_m > tgt_h_m * 1.45f) {
			fprintf(stderr, "FAIL: species %u (%s) height %.2fm outside [%.2f..%.2f]m\n",
			        sp, spec->name, act_h_m, tgt_h_m * 0.50f, tgt_h_m * 1.45f);
			return 1;
		}

		char line1[128], line2[128], pbuf[512];
		snprintf(line1, sizeof(line1), "%02u %s", sp, spec->name);
		snprintf(line2, sizeof(line2), "H:%.2fM (%.1fX HUMAN) W:%.2fM", act_h_m, ratio_h, crown_w_m);

		double edge = render_plant_human_shot(&r,
		                                      verts + slice.first_vert, slice.vert_count,
		                                      indices + slice.first_idx, slice.idx_count,
		                                      &bb, 0, line1, line2, frame_rgba);

		snprintf(pbuf, sizeof(pbuf), "%s/sp%02u_%s.png", out_dir, sp, spec->slug);
		if (write_png_rgba_topdown(pbuf, frame_rgba, SNAP_W, SNAP_H) != 0) {
			fprintf(stderr, "FAIL: could not write %s\n", pbuf);
			return 1;
		}

		printf("%02u  %-26s | %5.2f  %5.2f   %5.2f  | %5.2fx | %6u  %6u | %4.1f\n",
		       sp, spec->name, tgt_h_m, act_h_m, crown_w_m, ratio_h,
		       slice.vert_count, slice.idx_count / 3u, edge);

		/* Route into organized category contact sheets based on botanical phenotype */
		PlantSpeciesDef sp_def;
		plant_species_init_preset(&sp_def, sp);
		bool is_conifer = (sp_def.canonical_genome.leaf.complexity == PLANT_LEAF_NEEDLE);
		bool is_tall_tree = (spec->genes.big_h >= 180u); /* >= 4.0 m trees, palms & giant bamboo */

		if (is_conifer && is_tall_tree) {
			assert(con_slot < con_cols * con_rows);
			blit_half_tile(frame_rgba, SNAP_W, SNAP_H, con_sheet, con_w, con_h,
			               con_slot % con_cols, con_slot / con_cols);
			con_slot++;
		} else if (is_tall_tree) {
			assert(brd_slot < brd_cols * brd_rows);
			blit_half_tile(frame_rgba, SNAP_W, SNAP_H, brd_sheet, brd_w, brd_h,
			               brd_slot % brd_cols, brd_slot / brd_cols);
			brd_slot++;
		} else {
			assert(shb_slot < shb_cols * shb_rows);
			blit_half_tile(frame_rgba, SNAP_W, SNAP_H, shb_sheet, shb_w, shb_h,
			               shb_slot % shb_cols, shb_slot / shb_cols);
			shb_slot++;

			if (tgt_h_m < 2.60f) {
				/* Also render boot/knee close-up for shrubs, cacti, herbs, reeds & lichen */
				char c_line1[128];
				snprintf(c_line1, sizeof(c_line1), "%02u %s (CLOSEUP)", sp, spec->name);
				render_plant_human_shot(&r,
				                        verts + slice.first_vert, slice.vert_count,
				                        indices + slice.first_idx, slice.idx_count,
				                        &bb, 1, c_line1, line2, frame_rgba);
				snprintf(pbuf, sizeof(pbuf), "%s/sp%02u_%s_closeup.png", out_dir, sp, spec->slug);
				write_png_rgba_topdown(pbuf, frame_rgba, SNAP_W, SNAP_H);
				assert(cls_slot < cls_cols * cls_rows);
				blit_half_tile(frame_rgba, SNAP_W, SNAP_H, cls_sheet, cls_w, cls_h,
				               cls_slot % cls_cols, cls_slot / cls_cols);
				cls_slot++;
			}
		}
	}

	assert(con_slot == 6 && brd_slot == 12 && shb_slot == 13 && cls_slot == 12);
	printf("\nGeometry Summary: 31 mature species = %llu verts, %llu tris (proj 248 templates ~ %llu / %u verts)\n",
	       (unsigned long long)total_mature_verts, (unsigned long long)(total_mature_indices / 3u),
	       (unsigned long long)(total_mature_verts * 6u), (unsigned)ND_MESH3D_MAX_VERTS);

	char spath[512];
	snprintf(spath, sizeof(spath), "%s/contact_trees_conifers.png", out_dir);
	write_png_rgba_topdown(spath, con_sheet, con_w, con_h);
	snprintf(spath, sizeof(spath), "%s/contact_trees_broadleaf.png", out_dir);
	write_png_rgba_topdown(spath, brd_sheet, brd_w, brd_h);
	snprintf(spath, sizeof(spath), "%s/contact_shrubs_herbs.png", out_dir);
	write_png_rgba_topdown(spath, shb_sheet, shb_w, shb_h);
	snprintf(spath, sizeof(spath), "%s/contact_shrubs_herbs_closeup.png", out_dir);
	write_png_rgba_topdown(spath, cls_sheet, cls_w, cls_h);

	/* Bark-only woody skeleton sheet for all 15 woody trees (verifies zero harp sticks / floating roots) */
	{
		static const unsigned s_woody_sp[15] = { 0, 1, 2, 4, 5, 7, 10, 11, 12, 13, 16, 23, 25, 26, 27 };
		const int sk_cols = 5, sk_rows = 3;
		const int sk_w = TILE_W * sk_cols, sk_h = TILE_H * sk_rows;
		uint8_t *sk_sheet = (uint8_t *)malloc((size_t)sk_w * sk_h * 4u);
		uint32_t *bark_idx = (uint32_t *)malloc(262144u * sizeof(uint32_t));
		for (size_t i = 0; i < (size_t)sk_w * sk_h; i++) { sk_sheet[i*4+0]=22; sk_sheet[i*4+1]=26; sk_sheet[i*4+2]=32; sk_sheet[i*4+3]=255; }
		for (int si = 0; si < 15; si++) {
			unsigned sp = s_woody_sp[si];
			const nd_plant_spec_t *spec = &s_nd_plant_specs[sp];
			nd_mesh3d_builder_t b = { verts, 0u, 65536u, indices, 0u, 262144u };
			nd_mesh3d_slice_t slice;
			memset(&slice, 0, sizeof(slice));
			nd_m3d_build_plant_from_genes(&b, spec, 1, 0, 0xB07A0u + sp * 97u, &slice);
			uint32_t b_cnt = 0u;
			for (uint32_t ii = 0u; ii + 2u < slice.idx_count; ii += 3u) {
				uint32_t i0 = indices[slice.first_idx + ii + 0u];
				uint32_t i1 = indices[slice.first_idx + ii + 1u];
				uint32_t i2 = indices[slice.first_idx + ii + 2u];
				if (verts[slice.first_vert + i0].col[3] < 0.18f &&
				    verts[slice.first_vert + i1].col[3] < 0.18f &&
				    verts[slice.first_vert + i2].col[3] < 0.18f) {
					bark_idx[b_cnt++] = i0;
					bark_idx[b_cnt++] = i1;
					bark_idx[b_cnt++] = i2;
				}
			}
			plant_bbox_t bb = measure_plant_mesh(verts + slice.first_vert, slice.vert_count);
			char l1[128], l2[128];
			snprintf(l1, sizeof(l1), "%02u %s (SKELETON)", sp, spec->name);
			snprintf(l2, sizeof(l2), "WOOD TRIS:%u  H:%.1fM", b_cnt / 3u, bb.max_z / WU_PER_M);
			render_plant_human_shot(&r, verts + slice.first_vert, slice.vert_count,
			                        bark_idx, b_cnt, &bb, 0, l1, l2, frame_rgba);
			blit_half_tile(frame_rgba, SNAP_W, SNAP_H, sk_sheet, sk_w, sk_h, si % sk_cols, si / sk_cols);
		}
		snprintf(spath, sizeof(spath), "%s/contact_skeleton_trees.png", out_dir);
		write_png_rgba_topdown(spath, sk_sheet, sk_w, sk_h);
		free(bark_idx);
		free(sk_sheet);
	}

	/* 5-stage ontogeny sheet (Seedling, Sapling, Pole, Mature, Veteran beside 1.69m human) */
	{
		static const unsigned s_onto_sp[6] = { 1, 10, 7, 16, 26, 11 };
		const int on_cols = ND_PLANT_AGE_BUCKETS, on_rows = 6;
		const int on_w = TILE_W * on_cols, on_h = TILE_H * on_rows;
		uint8_t *on_sheet = (uint8_t *)malloc((size_t)on_w * on_h * 4u);
		for (size_t i = 0; i < (size_t)on_w * on_h; i++) { on_sheet[i*4+0]=22; on_sheet[i*4+1]=26; on_sheet[i*4+2]=32; on_sheet[i*4+3]=255; }
		for (int ri = 0; ri < on_rows; ri++) {
			unsigned sp = s_onto_sp[ri];
			const nd_plant_spec_t *spec = &s_nd_plant_specs[sp];
			for (uint8_t bkt = 0u; bkt < ND_PLANT_AGE_BUCKETS; bkt++) {
				float age = plant_age_bucket_center(bkt);
				nd_mesh3d_builder_t b = { verts, 0u, 65536u, indices, 0u, 262144u };
				nd_mesh3d_slice_t slice;
				memset(&slice, 0, sizeof(slice));
				nd_m3d_build_plant_at_age(&b, sp, age, 0, 0xB07A0u + sp * 97u, 0u, &slice);
				plant_bbox_t bb = measure_plant_mesh(verts + slice.first_vert, slice.vert_count);
				char l1[128], l2[128];
				snprintf(l1, sizeof(l1), "%s [%s]", spec->name, plant_age_bucket_name(bkt));
				snprintf(l2, sizeof(l2), "AGE:%.2f H:%.2fM W:%.2fM", age, bb.max_z / WU_PER_M, (bb.max_x - bb.min_x) / WU_PER_M);
				render_plant_human_shot(&r, verts + slice.first_vert, slice.vert_count,
				                        indices + slice.first_idx, slice.idx_count,
				                        &bb, 0, l1, l2, frame_rgba);
				blit_half_tile(frame_rgba, SNAP_W, SNAP_H, on_sheet, on_w, on_h, (int)bkt, ri);
			}
		}
		snprintf(spath, sizeof(spath), "%s/contact_ontogeny_trees.png", out_dir);
		write_png_rgba_topdown(spath, on_sheet, on_w, on_h);
		free(on_sheet);
	}

	printf("PASS: plant_human_snapshot rendered all %u species + skeletons + 5-stage ontogeny -> %s\n",
	       (unsigned)ND_PLANT_MAX, out_dir);

	free(con_sheet);
	free(brd_sheet);
	free(shb_sheet);
	free(cls_sheet);
	free(frame_rgba);
	free(verts);
	free(indices);
	nd_mob_gl_shutdown(1);
	lam_webgl_end();
	lam_webgl_surface_destroy(r.surf);
	shutdown_headless_gl();
	return 0;
}
