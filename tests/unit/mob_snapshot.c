/* mob_snapshot.c — Pure-C headless EGL + OpenGL 3.3 Core mob visual inspection harness.
 *
 * Renders multi-species lineups, Baby->Elder ontogeny progressions, and
 * close-up Portrait inspections through the exact real external/nd-mob-gl shaders
 * (Pass A shadow map -> HDR FBO ground + nd_mob_gl_draw_color -> ACES sRGB post),
 * saving 1280x720 PNG screenshots via libpng for direct visual review.
 *
 * Zero browser, zero X11 display, zero server, zero Python.
 */

#define _POSIX_C_SOURCE 200809L
#define LAM_WEBGL_NATIVE 1

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <png.h>

#include <ttypt/webgl.h>
#include <nd/mob-gl.h>
#include <nd/mob_dna.h>

#include <assert.h>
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

#define SNAP_W 1280
#define SNAP_H 720
#define SHAD_SZ 1024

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

static int
write_png_rgba(const char *path, const uint8_t *rgba_bottom_up, int w, int h)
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
		rows[y] = (png_bytep)(rgba_bottom_up + (size_t)(h - 1 - y) * (size_t)w * 4u);
	png_write_image(png, rows);
	png_write_end(png, NULL);
	free(rows);
	png_destroy_write_struct(&png, &info);
	fclose(fp);
	return 0;
}

/* Column-major 4x4 matrix math */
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
compile_prog(const char *vs_src, const char *fs_src)
{
	GLuint vs = glCreateShader(GL_VERTEX_SHADER);
	glShaderSource(vs, vs_src, strlen(vs_src));
	glCompileShader(vs);
	if (!glGetShaderParameter(vs, GL_COMPILE_STATUS))
		fprintf(stderr, "VS compile failed\n");
	GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
	glShaderSource(fs, fs_src, strlen(fs_src));
	glCompileShader(fs);
	if (!glGetShaderParameter(fs, GL_COMPILE_STATUS))
		fprintf(stderr, "FS compile failed\n");
	GLuint p = glCreateProgram();
	glAttachShader(p, vs);
	glAttachShader(p, fs);
	glLinkProgram(p);
	if (!glGetProgramParameter(p, GL_LINK_STATUS))
		fprintf(stderr, "Program link failed\n");
	glDeleteShader(vs);
	glDeleteShader(fs);
	return p;
}

static const char s_ground_vs[] =
	"#version 300 es\n"
	"precision highp float;\n"
	"layout(location = 0) in vec2 a_uv;\n"
	"uniform mat4 uMVP;\n"
	"uniform mat4 uLightVP;\n"
	"out vec3 vPos;\n"
	"out vec4 vSh;\n"
	"void main() {\n"
	"    vec2 xy = (a_uv * 2.0 - 1.0) * 1400.0;\n"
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
	"out vec4 FragColor;\n"
	"float h2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }\n"
	"float vn(vec2 p) {\n"
	"    vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);\n"
	"    return mix(mix(h2(i), h2(i + vec2(1,0)), f.x), mix(h2(i + vec2(0,1)), h2(i + vec2(1,1)), f.x), f.y);\n"
	"}\n"
	"void main() {\n"
	"    float n1 = vn(vPos.xy * 0.045), n2 = vn(vPos.xy * 0.22);\n"
	"    vec3 grass = mix(vec3(0.055, 0.075, 0.032), vec3(0.115, 0.140, 0.055), n1 * 0.65 + n2 * 0.35);\n"
	"    vec3 sc = vSh.xyz * 0.5 + 0.5;\n"
	"    float vis = 1.0;\n"
	"    if (sc.x > 0.01 && sc.x < 0.99 && sc.y > 0.01 && sc.y < 0.99) {\n"
	"        float refD = sc.z - 0.0025;\n"
	"        float r = 1.2 / 1024.0;\n"
	"        vis = 0.25 * ((refD <= texture(uShadowTex, sc.xy + vec2( r, r)).r ? 1.0 : 0.0)\n"
	"                    + (refD <= texture(uShadowTex, sc.xy + vec2(-r, r)).r ? 1.0 : 0.0)\n"
	"                    + (refD <= texture(uShadowTex, sc.xy + vec2( r,-r)).r ? 1.0 : 0.0)\n"
	"                    + (refD <= texture(uShadowTex, sc.xy + vec2(-r,-r)).r ? 1.0 : 0.0));\n"
	"    }\n"
	"    float ndotl = max(0.0, normalize(uSunDir).z);\n"
	"    vec3 lit = grass * (vec3(1.05, 0.98, 0.86) * (0.94 * ndotl * mix(0.24, 1.0, vis)) + vec3(0.16, 0.21, 0.27));\n"
	"    float dist = length(vPos.xy);\n"
	"    vec3 sky = vec3(0.18, 0.26, 0.36);\n"
	"    FragColor = vec4(mix(lit, sky, smoothstep(500.0, 1350.0, dist)), 1.0);\n"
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

static void
analyze_shot_pixels(const char *label, const uint8_t *rgba_bottom_up, int w, int h)
{
	/* Sample bottom-center ground strip vs center subject band for contrast,
	 * dynamic range, shadow visibility, and zero-clipping sanity checks. */
	uint64_t total_px = (uint64_t)w * (uint64_t)h;
	uint64_t near_black = 0, near_white = 0, colorful = 0;
	double luma_sum = 0.0, luma_sq_sum = 0.0;
	double grad_sum = 0.0;
	uint32_t min_l = 255, max_l = 0;

	/* Compare against expected sky/grass luma bands */
	for (int y = 0; y < h; y++) {
		const uint8_t *row = rgba_bottom_up + (size_t)y * (size_t)w * 4u;
		for (int x = 0; x < w; x++) {
			uint32_t r = row[x * 4 + 0];
			uint32_t g = row[x * 4 + 1];
			uint32_t b = row[x * 4 + 2];
			uint32_t l = (r * 77u + g * 150u + b * 29u) >> 8u;
			if (l < min_l) min_l = l;
			if (l > max_l) max_l = l;
			if (l <= 8u) near_black++;
			if (r >= 250u && g >= 250u && b >= 250u) near_white++;
			uint32_t mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
			uint32_t mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
			if (mx - mn >= 36u) colorful++;
			luma_sum += (double)l;
			luma_sq_sum += (double)l * (double)l;
			if (x > 0 && y > 0) {
				const uint8_t *px_l = &row[(x - 1) * 4];
				const uint8_t *px_d = &rgba_bottom_up[((size_t)(y - 1) * (size_t)w + (size_t)x) * 4u];
				int dlx = abs((int)r - (int)px_l[0]) + abs((int)g - (int)px_l[1]) + abs((int)b - (int)px_l[2]);
				int dly = abs((int)r - (int)px_d[0]) + abs((int)g - (int)px_d[1]) + abs((int)b - (int)px_d[2]);
				grad_sum += (double)(dlx + dly);
			}
		}
	}

	/* Inspect central subject window (x: 20%..80%, y: 20%..80%) */
	uint64_t subj_px = 0, subj_hi = 0, subj_dark = 0;
	for (int y = h / 5; y < (h * 4) / 5; y++) {
		const uint8_t *row = rgba_bottom_up + (size_t)y * (size_t)w * 4u;
		for (int x = w / 5; x < (w * 4) / 5; x++) {
			uint32_t r = row[x * 4 + 0];
			uint32_t g = row[x * 4 + 1];
			uint32_t b = row[x * 4 + 2];
			uint32_t l = (r * 77u + g * 150u + b * 29u) >> 8u;
			subj_px++;
			if (l >= 165u) subj_hi++;
			if (l <= 55u)  subj_dark++;
		}
	}

	double mean_l = luma_sum / (double)total_px;
	double std_l  = sqrt(fmax(0.0, (luma_sq_sum / (double)total_px) - mean_l * mean_l));
	double edge_e = grad_sum / (double)total_px;
	double white_pct = 100.0 * (double)near_white / (double)total_px;
	double black_pct = 100.0 * (double)near_black / (double)total_px;
	double sdark_pct = 100.0 * (double)subj_dark  / (double)subj_px;
	printf("SNAP %-12s | luma=[%u..%u] mean=%.1f std=%.1f edge=%.2f | white=%.2f%% black=%.2f%% color=%.1f%% | subj_hi=%.1f%% subj_dark=%.1f%%\n",
	       label, min_l, max_l, mean_l, std_l, edge_e,
	       white_pct, black_pct, 100.0 * (double)colorful / (double)total_px,
	       100.0 * (double)subj_hi / (double)subj_px, sdark_pct);
	if (edge_e < 3.5 || sdark_pct < 1.2 || white_pct > 2.5 || black_pct > 2.5) {
		fprintf(stderr, "FAIL: visual telemetry out of bounds for %s\n", label);
		exit(1);
	}
}

static void
render_shot(const char *label, const char *png_path,
            const nd_mob_actor_in_t *actors, unsigned count,
            const float eye[3], const float tgt[3],
            GLuint hdr_fbo, GLuint hdr_tex, GLuint shad_fbo, GLuint shad_tex,
            lam_webgl_surface_t *out_surf, GLuint quad_vao, GLuint ground_prog, GLuint post_prog)
{
	nd_mob_gl_sync(actors, count, 0.016f);

	float sun[3] = { -0.52f, 0.55f, 0.65f };
	float slen = sqrtf(sun[0]*sun[0] + sun[1]*sun[1] + sun[2]*sun[2]);
	sun[0] /= slen; sun[1] /= slen; sun[2] /= slen;

	float l_eye[3] = { tgt[0] + sun[0]*400.0f, tgt[1] + sun[1]*400.0f, tgt[2] + sun[2]*400.0f };
	float l_up[3]  = { 0.0f, 0.0f, 1.0f };
	float l_view[16], l_proj[16], light_vp[16];
	mat4_lookat(l_eye, tgt, l_up, l_view);
	mat4_ortho(-240.0f, 240.0f, -240.0f, 240.0f, 40.0f, 900.0f, l_proj);
	mat4_mul(l_proj, l_view, light_vp);

	/* 1. Pass A: directional shadow map */
	glBindFramebuffer(GL_FRAMEBUFFER, shad_fbo);
	glViewport(0, 0, SHAD_SZ, SHAD_SZ);
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_TRUE);
	glClear(GL_DEPTH_BUFFER_BIT);
	nd_mob_shadow_pass_t spass;
	memset(&spass, 0, sizeof(spass));
	memcpy(spass.light_vp, light_vp, sizeof(light_vp));
	spass.sea_level = -1000.0f;
	int shd = nd_mob_gl_draw_shadow(&spass);
	assert(shd > 0);

	/* 2. Pass C1: HDR render of sky + ground + mobs */
	float up[3] = { 0.0f, 0.0f, 1.0f };
	float view[16], proj[16], mvp[16];
	mat4_lookat(eye, tgt, up, view);
	mat4_persp(42.0f * (3.14159265f / 180.0f), (float)SNAP_W / (float)SNAP_H, 2.0f, 3000.0f, proj);
	mat4_mul(proj, view, mvp);

	glBindFramebuffer(GL_FRAMEBUFFER, hdr_fbo);
	glViewport(0, 0, SNAP_W, SNAP_H);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_TRUE);
	glDisable(GL_BLEND);
	glClearColor(0.24f, 0.34f, 0.46f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	glUseProgram(ground_prog);
	glActiveTexture(GL_TEXTURE0 + 12);
	glBindTexture(GL_TEXTURE_2D, shad_tex);
	glUniform1i(glGetUniformLocation(ground_prog, "uShadowTex", 10), 12);
	glUniformMatrix4fv(glGetUniformLocation(ground_prog, "uMVP", 4), 1, GL_FALSE, mvp);
	glUniformMatrix4fv(glGetUniformLocation(ground_prog, "uLightVP", 8), 1, GL_FALSE, light_vp);
	glUniform3fv(glGetUniformLocation(ground_prog, "uSunDir", 7), 1, sun);
	glBindVertexArray(quad_vao);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glBindVertexArray(0);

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
	frame.fog_start       = 650.0f;
	frame.fog_end         = 1800.0f;
	frame.sea_level       = -1000.0f;
	frame.atmo_intensity  = 0.35f;

	int col_draws = nd_mob_gl_draw_color(&frame);
	assert(col_draws > 0);

	/* 3. ACES Filmic Tone Mapping + sRGB Gamma into lam_webgl_surface_t */
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glViewport(0, 0, SNAP_W, SNAP_H);
	glDisable(GL_DEPTH_TEST);
	glUseProgram(post_prog);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, hdr_tex);
	glUniform1i(glGetUniformLocation(post_prog, "uHdrTex", 7), 0);
	glBindVertexArray(quad_vao);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glBindVertexArray(0);
	glUseProgram(0);

	uint8_t *rgba = (uint8_t *)malloc((size_t)SNAP_W * (size_t)SNAP_H * 4u);
	lam_webgl_surface_read_rgba(out_surf, 0, 0, SNAP_W, SNAP_H, rgba);
	write_png_rgba(png_path, rgba, SNAP_W, SNAP_H);
	analyze_shot_pixels(label, rgba, SNAP_W, SNAP_H);
	free(rgba);
}

static nd_mob_actor_in_t
make_actor(uint64_t ref, creature_dna_t dna, float age, float x, float y, float z, float yaw)
{
	nd_mob_actor_in_t a;
	memset(&a, 0, sizeof(a));
	a.ref = ref;
	a.dna = dna;
	a.state.age = age;
	a.state.weight = 0.60f;
	a.state.seed = (uint32_t)ref;
	a.world_x = a.rel_x = x;
	a.world_y = a.rel_y = y;
	a.world_z = a.rel_z = z;
	a.yaw_rad = yaw;
	a.scale_wu_per_m = 45.0f;
	a.water_z = -1000.0f;
	a.alpha = 1.0f;
	a.flags = ND_MOB_ACT_HAS_ANIM_PARAMS;
	a.anim.anim_sec = 0.4f;
	return a;
}

int
main(int argc, char **argv)
{
	const char *out_dir = (argc > 1) ? argv[1] : "/tmp/mob_snap";
	if (init_headless_gl() != 0) return 1;

	lam_webgl_surface_t *surf = lam_webgl_surface_create(SNAP_W, SNAP_H);
	if (!surf) { fprintf(stderr, "lam_webgl_surface_create failed\n"); return 1; }
	lam_webgl_begin(surf);

	nd_mob_gl_register_mem();
	nd_mob_gl_init(0);

	GLuint shad_fbo = glCreateFramebuffer();
	GLuint shad_tex = glCreateTexture();
	glBindTexture(GL_TEXTURE_2D, shad_tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, SHAD_SZ, SHAD_SZ, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
	glBindFramebuffer(GL_FRAMEBUFFER, shad_fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shad_tex, 0);

	GLuint hdr_fbo = glCreateFramebuffer();
	GLuint hdr_tex = glCreateTexture();
	GLuint hdr_rbo = glCreateRenderbuffer();
	glBindTexture(GL_TEXTURE_2D, hdr_tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, SNAP_W, SNAP_H, 0, GL_RGBA, GL_FLOAT, NULL);
	glBindRenderbuffer(GL_RENDERBUFFER, hdr_rbo);
	glRenderbufferStorageMultisample(GL_RENDERBUFFER, 0, GL_DEPTH_COMPONENT24, SNAP_W, SNAP_H);
	glBindFramebuffer(GL_FRAMEBUFFER, hdr_fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hdr_tex, 0);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, hdr_rbo);

	static const float quad_uvs[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
	GLuint quad_vao = glCreateVertexArray();
	GLuint quad_vbo = glCreateBuffer();
	glBindVertexArray(quad_vao);
	glBindBuffer(GL_ARRAY_BUFFER, quad_vbo);
	glBufferData(GL_ARRAY_BUFFER, quad_uvs, sizeof(quad_uvs), GL_STATIC_DRAW);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
	glBindVertexArray(0);

	GLuint ground_prog = compile_prog(s_ground_vs, s_ground_fs);
	GLuint post_prog   = compile_prog(s_post_vs, s_post_fs);
	char pbuf[512];

	/* 1. Animals lineup */
	{
		nd_mob_actor_in_t a[8];
		a[0] = make_actor(1,  creature_dna_for_species(CREATURE_SPECIES_LAMB, 1u),   0.15f, -138.0f,  0.0f,  0.0f,  0.42f);
		a[1] = make_actor(2,  creature_dna_for_species(CREATURE_SPECIES_SHEEP, 2u),  0.65f,  -98.0f,  0.0f,  0.0f,  0.46f);
		a[2] = make_actor(3,  creature_dna_for_species(CREATURE_SPECIES_HORSE, 3u),  0.65f,  -40.0f,  0.0f,  0.0f,  0.55f);
		a[3] = make_actor(4,  creature_dna_for_species(CREATURE_SPECIES_COW, 4u),    0.65f,   20.0f,  0.0f,  0.0f, -0.45f);
		a[4] = make_actor(5,  creature_dna_for_species(CREATURE_SPECIES_WOLF, 5u),   0.60f,   72.0f,  0.0f,  0.0f, -0.42f);
		a[5] = make_actor(6,  creature_dna_for_species(CREATURE_SPECIES_BEAR, 6u),   0.65f,  118.0f,  0.0f,  0.0f, -0.48f);
		a[6] = make_actor(7,  creature_dna_for_species(CREATURE_SPECIES_OWL, 7u),    0.65f, -102.0f, 32.0f, 38.0f,  0.30f);
		a[6].flags |= ND_MOB_ACT_AIRBORNE;
		a[7] = make_actor(8,  creature_dna_for_species(CREATURE_SPECIES_PARROT, 8u), 0.55f,   66.0f, 32.0f, 46.0f, -0.32f);
		a[7].flags |= ND_MOB_ACT_AIRBORNE;

		float eye[3] = { 0.0f, 262.0f, 76.0f }, tgt[3] = { 0.0f, 0.0f, 38.0f };
		snprintf(pbuf, sizeof(pbuf), "%s/animals.png", out_dir);
		render_shot("animals", pbuf, a, 8u, eye, tgt, hdr_fbo, hdr_tex, shad_fbo, shad_tex, surf, quad_vao, ground_prog, post_prog);
	}

	/* 2. Humans lineup (Wanderer, Knight, Archmage, Elf Ranger, Dwarf, Half-Orc) */
	{
		nd_mob_actor_in_t h[6];
		creature_dna_t d0 = creature_dna_human_default(10u);
		d0.arch.biped.weapon_r = 5u; d0.arch.biped.weapon_l = 3u;
		h[0] = make_actor(10, d0, 0.55f, -155.0f, 0.0f, 0.0f, -0.25f);

		creature_dna_t d1 = creature_dna_human_default(11u);
		d1.arch.biped.garment_top = 2u; d1.arch.biped.headgear = 2u; d1.arch.biped.cloak_len = 1u;
		d1.arch.biped.weapon_r = 1u; d1.arch.biped.weapon_l = 1u;
		d1.palette[2] = 0x7E848BFFu; d1.palette[3] = 0x6A2020FFu;
		h[1] = make_actor(11, d1, 0.55f, -92.0f, 0.0f, 0.0f, -0.15f);

		creature_dna_t d2 = creature_dna_human_default(12u);
		d2.arch.biped.garment_bottom = 1u; d2.arch.biped.headgear = 1u; d2.arch.biped.beard_style = 2u;
		d2.arch.biped.cloak_len = 2u; d2.arch.biped.weapon_r = 2u;
		d2.palette[1] = 0xD8D4CCFFu; d2.palette[2] = 0x2A3256FFu; d2.palette[3] = 0x8B6C34FFu;
		h[2] = make_actor(12, d2, 0.86f, -30.0f, 0.0f, 0.0f, -0.05f);

		creature_dna_t d3 = creature_dna_human_default(13u);
		d3.arch.biped.garment_top = 1u; d3.arch.biped.hair_style = 2u; d3.arch.biped.hair_length = 0.85f;
		d3.arch.biped.cloak_len = 1u; d3.arch.biped.weapon_r = 3u; d3.arch.biped.weapon_l = 2u;
		d3.arch.biped.face.ear_point = 0.90f;
		d3.palette[0] = 0xF0CCB2FFu; d3.palette[1] = 0xD8B064FFu; d3.palette[2] = 0x2B4830FFu; d3.palette[3] = 0x443222FFu;
		h[3] = make_actor(13, d3, 0.50f, 30.0f, 0.0f, 0.0f, 0.10f);

		creature_dna_t d4 = creature_dna_human_default(14u);
		d4.base_scale = 1.32f; d4.shoulder_width = 0.72f;
		d4.arch.biped.garment_top = 2u; d4.arch.biped.headgear = 2u; d4.arch.biped.beard_style = 2u;
		d4.arch.biped.weapon_r = 4u; d4.arch.biped.weapon_l = 1u;
		d4.palette[1] = 0x9C4422FFu; d4.palette[2] = 0x62666DFFu; d4.palette[3] = 0x5E3E26FFu;
		h[4] = make_actor(14, d4, 0.62f, 92.0f, 0.0f, 0.0f, 0.20f);

		creature_dna_t d5 = creature_dna_human_default(15u);
		d5.base_scale = 1.92f; d5.shoulder_width = 0.76f;
		d5.arch.biped.garment_top = 1u; d5.arch.biped.hair_style = 1u; d5.arch.biped.weapon_r = 4u;
		d5.arch.biped.face.jaw_width = 0.92f; d5.arch.biped.face.brow_depth = 0.88f; d5.arch.biped.face.ear_point = 0.65f;
		d5.palette[0] = 0x6B8458FFu; d5.palette[1] = 0x22201EFFu; d5.palette[2] = 0x543828FFu; d5.palette[3] = 0x3A2E28FFu;
		h[5] = make_actor(15, d5, 0.58f, 155.0f, 0.0f, 0.0f, 0.25f);

		float eye[3] = { 0.0f, 268.0f, 76.0f }, tgt[3] = { 0.0f, 0.0f, 44.0f };
		snprintf(pbuf, sizeof(pbuf), "%s/humans.png", out_dir);
		render_shot("humans", pbuf, h, 6u, eye, tgt, hdr_fbo, hdr_tex, shad_fbo, shad_tex, surf, quad_vao, ground_prog, post_prog);
	}

	/* 3. Ontogeny Aging Progression (Baby -> Child -> Youth -> Adult -> Elder) */
	{
		nd_mob_actor_in_t ag[5];
		static const float ages[5] = { 0.05f, 0.22f, 0.40f, 0.58f, 0.88f };
		creature_dna_t base = creature_dna_human_default(20u);
		base.arch.biped.hair_style = 2u; base.arch.biped.hair_length = 0.55f;
		base.arch.biped.beard_style = 1u;
		base.palette[0] = 0xE8BEA2FFu; base.palette[1] = 0x523422FFu;
		base.palette[2] = 0x3C4C64FFu; base.palette[3] = 0x3A2E26FFu;
		for (int i = 0; i < 5; i++)
			ag[i] = make_actor((uint64_t)(20 + i), base, ages[i], -120.0f + (float)i * 60.0f, 0.0f, 0.0f, -0.10f);

		float eye[3] = { 0.0f, 214.0f, 59.0f }, tgt[3] = { 0.0f, 0.0f, 36.0f };
		snprintf(pbuf, sizeof(pbuf), "%s/aging.png", out_dir);
		render_shot("aging", pbuf, ag, 5u, eye, tgt, hdr_fbo, hdr_tex, shad_fbo, shad_tex, surf, quad_vao, ground_prog, post_prog);
	}

	/* 4. Close-up Portrait Shot (Face + Eyes + Hair + Armor detail) */
	{
		nd_mob_actor_in_t pt[2];
		creature_dna_t f1 = creature_dna_human_default(30u);
		f1.arch.biped.hair_style = 2u; f1.arch.biped.hair_length = 0.65f;
		f1.arch.biped.face.eye_color = 0x3C82B4FFu;
		f1.arch.biped.garment_top = 2u;
		f1.palette[0] = 0xECC4A8FFu; f1.palette[1] = 0x5A3620FFu; f1.palette[2] = 0x787E84FFu;
		pt[0] = make_actor(30, f1, 0.55f, -18.0f, 0.0f, 0.0f, -0.18f);

		creature_dna_t f2 = creature_dna_human_default(31u);
		f2.arch.biped.hair_style = 1u; f2.arch.biped.beard_style = 2u;
		f2.arch.biped.face.jaw_width = 0.82f; f2.arch.biped.face.brow_depth = 0.80f;
		f2.arch.biped.face.ear_point = 0.85f; f2.arch.biped.face.eye_color = 0xD4A238FFu;
		f2.palette[0] = 0xD2A486FFu; f2.palette[1] = 0x322218FFu; f2.palette[2] = 0x3A4E36FFu;
		pt[1] = make_actor(31, f2, 0.65f, 18.0f, 0.0f, 0.0f, 0.18f);

		float eye[3] = { 0.0f, 68.0f, 70.0f }, tgt[3] = { 0.0f, 0.0f, 68.0f };
		snprintf(pbuf, sizeof(pbuf), "%s/portraits.png", out_dir);
		render_shot("portraits", pbuf, pt, 2u, eye, tgt, hdr_fbo, hdr_tex, shad_fbo, shad_tex, surf, quad_vao, ground_prog, post_prog);
	}

	/* 5. Close-up Lamb & Sheep (Volumetric 8-shell wool + eyes + hooves) */
	{
		nd_mob_actor_in_t ls[2];
		ls[0] = make_actor(40, creature_dna_for_species(CREATURE_SPECIES_LAMB, 40u),  0.15f, -18.0f, 0.0f, 0.0f, -0.45f);
		ls[1] = make_actor(41, creature_dna_for_species(CREATURE_SPECIES_SHEEP, 41u), 0.65f,  18.0f, 0.0f, 0.0f,  0.40f);
		float eye[3] = { 0.0f, 82.0f, 34.0f }, tgt[3] = { 0.0f, 0.0f, 18.0f };
		snprintf(pbuf, sizeof(pbuf), "%s/lamb_closeup.png", out_dir);
		render_shot("lamb_close", pbuf, ls, 2u, eye, tgt, hdr_fbo, hdr_tex, shad_fbo, shad_tex, surf, quad_vao, ground_prog, post_prog);
	}

	/* 6. Diagnostic: Tight Face & Hair Close-Up (front + 3/4 profile of adult male & female) */
	{
		nd_mob_actor_in_t fc[3];
		creature_dna_t m1 = creature_dna_human_default(50u);
		m1.arch.biped.hair_style = 1u; m1.arch.biped.hair_length = 0.40f;
		m1.arch.biped.face.eye_color = 0x3C6E98FFu;
		m1.arch.biped.garment_top = 2u;
		m1.palette[0] = 0xE6BC9EFFu; m1.palette[1] = 0x4A2E1CFFu; m1.palette[2] = 0x5E646BFFu;
		fc[0] = make_actor(50, m1, 0.55f, -13.0f, 0.0f, 0.0f, -0.06f); /* front */
		fc[1] = make_actor(51, m1, 0.55f,   0.0f, 0.0f, 0.0f,  0.62f); /* 3/4 profile */

		creature_dna_t m2 = creature_dna_human_default(52u);
		m2.arch.biped.hair_style = 2u; m2.arch.biped.hair_length = 0.72f;
		m2.arch.biped.face.jaw_width = 0.35f; m2.arch.biped.face.cheekbone = 0.70f;
		m2.arch.biped.face.eye_color = 0x4A7A58FFu;
		m2.palette[0] = 0xECC6AAFFu; m2.palette[1] = 0x6A3A20FFu; m2.palette[2] = 0x2F4838FFu;
		fc[2] = make_actor(52, m2, 0.48f,  13.0f, 0.0f, 0.0f, -0.22f);

		float eye[3] = { 0.0f, 44.0f, 74.0f }, tgt[3] = { 0.0f, 0.0f, 73.0f };
		snprintf(pbuf, sizeof(pbuf), "%s/face_close.png", out_dir);
		render_shot("face_close", pbuf, fc, 3u, eye, tgt, hdr_fbo, hdr_tex, shad_fbo, shad_tex, surf, quad_vao, ground_prog, post_prog);
	}

	/* 7. Diagnostic: Armor, Tunic Collar, Shoulders & Contrapposto Close-Up */
	{
		nd_mob_actor_in_t ac[3];
		creature_dna_t kn = creature_dna_human_default(60u);
		kn.arch.biped.garment_top = 2u; kn.arch.biped.hair_style = 1u;
		kn.arch.biped.cloak_len = 1u; kn.arch.biped.weapon_r = 1u; kn.arch.biped.weapon_l = 1u;
		kn.palette[0] = 0xE6BC9EFFu; kn.palette[1] = 0x442B1AFFu;
		kn.palette[2] = 0x5E646BFFu; kn.palette[3] = 0x5E2220FFu;
		ac[0] = make_actor(60, kn, 0.56f, -34.0f, 0.0f, 0.0f, -0.22f);

		creature_dna_t rn = creature_dna_human_default(61u);
		rn.arch.biped.garment_top = 0u; rn.arch.biped.hair_style = 2u; rn.arch.biped.hair_length = 0.65f;
		rn.arch.biped.cloak_len = 1u;
		rn.palette[0] = 0xDFB698FFu; rn.palette[1] = 0x382418FFu;
		rn.palette[2] = 0x2E4A36FFu; rn.palette[3] = 0x4E3422FFu;
		ac[1] = make_actor(61, rn, 0.58f, 0.0f, 0.0f, 0.0f, 0.14f);

		creature_dna_t kn34 = kn;
		ac[2] = make_actor(62, kn34, 0.56f, 34.0f, 0.0f, 0.0f, 0.78f); /* side-3/4 armor depth check */

		float eye[3] = { 0.0f, 118.0f, 56.0f }, tgt[3] = { 0.0f, 0.0f, 46.0f };
		snprintf(pbuf, sizeof(pbuf), "%s/armor_close.png", out_dir);
		render_shot("armor_close", pbuf, ac, 3u, eye, tgt, hdr_fbo, hdr_tex, shad_fbo, shad_tex, surf, quad_vao, ground_prog, post_prog);
	}

	/* 8. Diagnostic: Strict Side-Profile Silhouettes of Horse, Cow, Wolf, Bear */
	{
		nd_mob_actor_in_t qp[4];
		qp[0] = make_actor(70, creature_dna_for_species(CREATURE_SPECIES_HORSE, 3u), 0.65f, -148.0f, 0.0f, 0.0f,  1.42f);
		qp[1] = make_actor(71, creature_dna_for_species(CREATURE_SPECIES_COW,   4u), 0.65f,  -34.0f, 0.0f, 0.0f,  1.42f);
		qp[2] = make_actor(72, creature_dna_for_species(CREATURE_SPECIES_WOLF,  5u), 0.60f,   44.0f, 0.0f, 0.0f, -1.42f);
		qp[3] = make_actor(73, creature_dna_for_species(CREATURE_SPECIES_BEAR,  6u), 0.65f,  128.0f, 0.0f, 0.0f, -1.42f);
		float eye[3] = { 0.0f, 325.0f, 56.0f }, tgt[3] = { -6.0f, 0.0f, 38.0f };
		snprintf(pbuf, sizeof(pbuf), "%s/quad_profiles.png", out_dir);
		render_shot("quad_prof", pbuf, qp, 4u, eye, tgt, hdr_fbo, hdr_tex, shad_fbo, shad_tex, surf, quad_vao, ground_prog, post_prog);
	}

	nd_mob_gl_shutdown(1);
	lam_webgl_end();
	lam_webgl_surface_destroy(surf);
	shutdown_headless_gl();
	return 0;
}
