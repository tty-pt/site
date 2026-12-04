/*
 * nd_seven_gl_pipes.c — Async WebGL2 Shader Compilation, Program Linkers & Pipeline Prewarm.
 */

#include "nd_seven_gl_internal.h"
#include <nd/mob-gl.h>
#include <ttypt/stl_job.h>
#include "nd_seven_jobs.h"

static GLuint compile_shader(GLenum type, const char *src)
{
	GLuint sh = glCreateShader(type);
	if (!sh) return 0;
	glShaderSource(sh, src, strlen(src));
	glCompileShader(sh);
	return sh;
}

static GLuint create_program_with_vs_async(GLuint vs, const char *fs_src)
{
	if (!vs) return 0;
	GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
	if (!fs) return 0;
	GLuint prog = glCreateProgram();
	if (!prog) {
		glDeleteShader(fs);
		return 0;
	}
	glAttachShader(prog, vs);
	glAttachShader(prog, fs);
	glLinkProgram(prog);
	glDeleteShader(fs);
	return prog;
}

GLuint create_program_async(const char *vs_src, const char *fs_src)
{
	GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
	if (!vs) return 0;
	GLuint prog = create_program_with_vs_async(vs, fs_src);
	glDeleteShader(vs);
	return prog;
}

static void gl_init_mesh3d_pipe_locs(gl_mesh3d_pipe_t *pipe)
{
	if (!pipe->prog)
		return;
	if (!glGetProgramParameter(pipe->prog, GL_LINK_STATUS)) {
		glDeleteProgram(pipe->prog);
		pipe->prog = 0;
		return;
	}
	GLuint p = pipe->prog;
	gl_bind_frame_ubo_prog(p);
	pipe->uSeaLevel              = glGetUniformLocation(p, "uSeaLevel", 9);
	pipe->uCloudShadowMap        = glGetUniformLocation(p, "uCloudShadowMap", 15);
	pipe->uTerrHorizonMap        = glGetUniformLocation(p, "uTerrHorizonMap", 15);
	pipe->uShadowPass            = glGetUniformLocation(p, "uShadowPass", 11);
	pipe->uBranchletTex          = glGetUniformLocation(p, "uBranchletTex", 13);
	pipe->uBranchletNorm         = glGetUniformLocation(p, "uBranchletNorm", 14);
	pipe->uGrassTex              = glGetUniformLocation(p, "uGrassTex", 9);
	pipe->uGrassNorm             = glGetUniformLocation(p, "uGrassNorm", 10);
	pipe->uBarkTex               = glGetUniformLocation(p, "uBarkTex", 8);
	pipe->uBarkNorm              = glGetUniformLocation(p, "uBarkNorm", 9);
	pipe->uTerrDetailTex         = glGetUniformLocation(p, "uTerrDetailTex", 14);
	pipe->uTerrNormTex           = glGetUniformLocation(p, "uTerrNormTex", 12);
	pipe->uTreeShadowTex         = glGetUniformLocation(p, "uTreeShadowTex", 14);
	pipe->uNoise2DTex            = glGetUniformLocation(p, "uNoise2DTex", 11);
	glUseProgram(p);
	if (pipe->uTerrDetailTex >= 0)  glUniform1i(pipe->uTerrDetailTex, 1);
	if (pipe->uTerrNormTex >= 0)    glUniform1i(pipe->uTerrNormTex, 2);
	if (pipe->uTerrHorizonMap >= 0) glUniform1i(pipe->uTerrHorizonMap, 10);
	if (pipe->uNoise2DTex >= 0)     glUniform1i(pipe->uNoise2DTex, 13);
}

static void gl_init_mesh3d_shadow_pipe_locs(gl_mesh3d_shadow_pipe_t *pipe)
{
	if (!pipe->prog)
		return;
	if (!glGetProgramParameter(pipe->prog, GL_LINK_STATUS)) {
		glDeleteProgram(pipe->prog);
		pipe->prog = 0;
		return;
	}
	GLuint p = pipe->prog;
	gl_bind_frame_ubo_prog(p);
	pipe->uSeaLevel              = glGetUniformLocation(p, "uSeaLevel", 9);
	pipe->uTreeShadowWriteOrigin = glGetUniformLocation(p, "uTreeShadowWriteOrigin", 22);
	pipe->uTreeShadowWriteVP     = glGetUniformLocation(p, "uTreeShadowWriteVP", 18);
	pipe->uBranchletTex          = glGetUniformLocation(p, "uBranchletTex", 13);
	pipe->uGrassTex              = glGetUniformLocation(p, "uGrassTex", 9);
	pipe->uNoise2DTex            = glGetUniformLocation(p, "uNoise2DTex", 11);
	glUseProgram(p);
	if (pipe->uBranchletTex >= 0) glUniform1i(pipe->uBranchletTex, 3);
	if (pipe->uGrassTex >= 0)     glUniform1i(pipe->uGrassTex, 5);
	if (pipe->uNoise2DTex >= 0)   glUniform1i(pipe->uNoise2DTex, 13);
}

static void gl_link_terrain_pipe(gl_terrain_pipe_t *tp)
{
	if (!tp->prog)
		return;
	if (!glGetProgramParameter(tp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(tp->prog);
		tp->prog = 0;
		return;
	}
	GLuint p = tp->prog;
	gl_bind_frame_ubo_prog(p);
	tp->uHeightTex        = glGetUniformLocation(p, "uHeightTex", 10);
	tp->uSubstrateTex     = glGetUniformLocation(p, "uSubstrateTex", 13);
	tp->uHeightScale      = glGetUniformLocation(p, "uHeightScale", 12);
	tp->uPlanetCenter     = glGetUniformLocation(p, "uPlanetCenter", 13);
	tp->uBodyRot          = glGetUniformLocation(p, "uBodyRot", 8);
	tp->uTorusRadii       = glGetUniformLocation(p, "uTorusRadii", 11);
	tp->uCloudShadowMap   = glGetUniformLocation(p, "uCloudShadowMap", 15);
	tp->uLambWakeHead     = glGetUniformLocation(p, "uLambWakeHead", 13);
	tp->uLambWakeXYT0     = glGetUniformLocation(p, "uLambWakeXYT0", 13);
	tp->uLambWakeXYT1     = glGetUniformLocation(p, "uLambWakeXYT1", 13);
	tp->uLambWakeVel0     = glGetUniformLocation(p, "uLambWakeVel0", 13);
	tp->uLambWakeVel1     = glGetUniformLocation(p, "uLambWakeVel1", 13);
	tp->uTreeShadowTex    = glGetUniformLocation(p, "uTreeShadowTex", 14);
	tp->uTerrHorizonMap   = glGetUniformLocation(p, "uTerrHorizonMap", 15);
	tp->uTerrDetailTex    = glGetUniformLocation(p, "uTerrDetailTex", 14);
	tp->uTerrNormTex      = glGetUniformLocation(p, "uTerrNormTex", 12);
	tp->uNoise2DTex       = glGetUniformLocation(p, "uNoise2DTex", 11);
	tp->uNoise3DTex       = glGetUniformLocation(p, "uNoise3DTex", 11);
	tp->uCloudWthGlobal   = glGetUniformLocation(p, "uCloudWthGlobal", 15);
	tp->uWthGlobalValid   = glGetUniformLocation(p, "uWthGlobalValid", 15);
	tp->aGridUV           = glGetAttribLocation(p, "a_grid_uv", 9);

	/* Bind immutable sampler units and constant height scale once per program */
	glUseProgram(p);
	if (tp->uHeightTex >= 0)      glUniform1i(tp->uHeightTex, 0);
	if (tp->uSubstrateTex >= 0)   glUniform1i(tp->uSubstrateTex, 1);
	if (tp->uCloudShadowMap >= 0) glUniform1i(tp->uCloudShadowMap, 7);
	if (tp->uCloudWthGlobal >= 0) glUniform1i(tp->uCloudWthGlobal, 8);
	if (tp->uTerrHorizonMap >= 0) glUniform1i(tp->uTerrHorizonMap, 9);
	if (tp->uTerrDetailTex >= 0)  glUniform1i(tp->uTerrDetailTex, 10);
	if (tp->uTerrNormTex >= 0)    glUniform1i(tp->uTerrNormTex, 11);
	if (tp->uTreeShadowTex >= 0)  glUniform1i(tp->uTreeShadowTex, 12);
	if (tp->uNoise2DTex >= 0)     glUniform1i(tp->uNoise2DTex, 13);
	if (tp->uNoise3DTex >= 0)     glUniform1i(tp->uNoise3DTex, 14);
	if (tp->uHeightScale >= 0)    glUniform1f(tp->uHeightScale, 1.0f);
	if (tp->uWthGlobalValid >= 0) glUniform1f(tp->uWthGlobalValid, 0.0f);
}

static void gl_link_cloud_comp_pipe(gl_cloud_comp_pipe_t *ccp)
{
	if (!ccp->prog)
		return;
	if (!glGetProgramParameter(ccp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(ccp->prog);
		ccp->prog = 0;
		return;
	}
	GLuint p = ccp->prog;
	ccp->uCloudTex        = glGetUniformLocation(p, "uCloudTex", 9);
	ccp->uCloudUvScale    = glGetUniformLocation(p, "uCloudUvScale", 13);
	ccp->uSceneUvScale    = glGetUniformLocation(p, "uSceneUvScale", 13);
	ccp->uCloudDepthTex   = glGetUniformLocation(p, "uCloudDepthTex", 14);
	ccp->uSceneDepthTex   = glGetUniformLocation(p, "uSceneDepthTex", 14);
	ccp->uBilateralActive = glGetUniformLocation(p, "uBilateralActive", 16);

	/* Bind immutable sampler texture units once at link time */
	glUseProgram(p);
	if (ccp->uCloudTex >= 0)      glUniform1i(ccp->uCloudTex, 6);
	if (ccp->uSceneDepthTex >= 0) glUniform1i(ccp->uSceneDepthTex, 5);
	if (ccp->uCloudDepthTex >= 0) glUniform1i(ccp->uCloudDepthTex, 11);
}

static void gl_link_cloud_reproj_pipe(gl_cloud_reproj_pipe_t *crp)
{
	if (!crp->prog)
		return;
	if (!glGetProgramParameter(crp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(crp->prog);
		crp->prog = 0;
		return;
	}
	GLuint p = crp->prog;
	crp->uCloudQuarterTex = glGetUniformLocation(p, "uCloudQuarterTex", 16);
	crp->uCloudHistTex    = glGetUniformLocation(p, "uCloudHistTex", 13);
	crp->uSceneDepthTex   = glGetUniformLocation(p, "uSceneDepthTex", 14);
	crp->uReprojMat       = glGetUniformLocation(p, "uReprojMat", 10);
	crp->uQuarterUvScale  = glGetUniformLocation(p, "uQuarterUvScale", 15);
	crp->uPrevUvScale     = glGetUniformLocation(p, "uPrevUvScale", 12);
	crp->uSceneUvScale    = glGetUniformLocation(p, "uSceneUvScale", 13);
	crp->uCloudSubpixel   = glGetUniformLocation(p, "uCloudSubpixel", 14);
	crp->uHistoryValid    = glGetUniformLocation(p, "uHistoryValid", 13);

	/* Bind immutable sampler texture units once at link time */
	glUseProgram(p);
	if (crp->uSceneDepthTex >= 0)   glUniform1i(crp->uSceneDepthTex, 5);
	if (crp->uCloudQuarterTex >= 0) glUniform1i(crp->uCloudQuarterTex, 6);
	if (crp->uCloudHistTex >= 0)    glUniform1i(crp->uCloudHistTex, 12);
}

static void gl_link_cloud_vol_pipe(gl_cloud_vol_pipe_t *cvp)
{
	if (!cvp->prog)
		return;
	if (!glGetProgramParameter(cvp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(cvp->prog);
		cvp->prog = 0;
		return;
	}
	GLuint p = cvp->prog;
	gl_bind_frame_ubo_prog(p);
	cvp->uCamFwd        = glGetUniformLocation(p, "uCamFwd", 7);
	cvp->uCamRight      = glGetUniformLocation(p, "uCamRight", 9);
	cvp->uCamUp         = glGetUniformLocation(p, "uCamUp", 6);
	cvp->uTanHalfAspect = glGetUniformLocation(p, "uTanHalfAspect", 14);
	cvp->uNearFar       = glGetUniformLocation(p, "uNearFar", 8);
	cvp->uCloudJitter   = glGetUniformLocation(p, "uCloudJitter", 12);
	cvp->uEast          = glGetUniformLocation(p, "uEast", 5);
	cvp->uSouth         = glGetUniformLocation(p, "uSouth", 6);
	cvp->uZenith        = glGetUniformLocation(p, "uZenith", 7);
	cvp->uEyeLocal      = glGetUniformLocation(p, "uEyeLocal", 9);
	cvp->uRefWorldXY    = glGetUniformLocation(p, "uRefWorldXY", 11);
	cvp->uInvTorusScale = glGetUniformLocation(p, "uInvTorusScale", 14);
	cvp->uCurvature     = glGetUniformLocation(p, "uCurvature", 10);
	cvp->uTorusEye      = glGetUniformLocation(p, "uTorusEye", 9);
	cvp->uTorusRadii    = glGetUniformLocation(p, "uTorusRadii", 11);
	cvp->uBodyRot       = glGetUniformLocation(p, "uBodyRot", 8);
	cvp->uCloudParams   = glGetUniformLocation(p, "uCloudParams", 12);
	cvp->uWthNearWin     = glGetUniformLocation(p, "uWthNearWin", 11);
	cvp->uWthFarWin      = glGetUniformLocation(p, "uWthFarWin", 10);
	cvp->uWthGlobalValid = glGetUniformLocation(p, "uWthGlobalValid", 15);
	cvp->uCloudWindDir   = glGetUniformLocation(p, "uCloudWindDir", 13);
	cvp->uSceneUvScale   = glGetUniformLocation(p, "uSceneUvScale", 13);
	cvp->uSeaLevel       = glGetUniformLocation(p, "uSeaLevel", 9);
	cvp->uSceneDepthTex  = glGetUniformLocation(p, "uSceneDepthTex", 14);
	cvp->uCloudWthNear   = glGetUniformLocation(p, "uCloudWthNear", 13);
	cvp->uCloudWthFar    = glGetUniformLocation(p, "uCloudWthFar", 12);
	cvp->uCloudWthGlobal = glGetUniformLocation(p, "uCloudWthGlobal", 15);
	cvp->uNoise2DTex     = glGetUniformLocation(p, "uNoise2DTex", 11);
	cvp->uCloudShape3D   = glGetUniformLocation(p, "uCloudShape3D", 13);

	/* Bind immutable sampler texture units once at link time */
	glUseProgram(p);
	if (cvp->uSceneDepthTex >= 0)  glUniform1i(cvp->uSceneDepthTex, 5);
	if (cvp->uCloudWthNear >= 0)   glUniform1i(cvp->uCloudWthNear, 7);
	if (cvp->uCloudWthFar >= 0)    glUniform1i(cvp->uCloudWthFar, 8);
	if (cvp->uCloudWthGlobal >= 0) glUniform1i(cvp->uCloudWthGlobal, 9);
	if (cvp->uNoise2DTex >= 0)     glUniform1i(cvp->uNoise2DTex, 13);
	if (cvp->uCloudShape3D >= 0)   glUniform1i(cvp->uCloudShape3D, 15);
	if (cvp->uCloudJitter >= 0)    glUniform2f(cvp->uCloudJitter, 0.0f, 0.0f);
	if (cvp->uInvTorusScale >= 0)  glUniform2f(cvp->uInvTorusScale, 1.0f, 1.0f);
	if (cvp->uWthGlobalValid >= 0) glUniform1f(cvp->uWthGlobalValid, 0.0f);
}

static void gl_link_cloud_wth_pipe(gl_cloud_wth_pipe_t *cwp)
{
	if (!cwp->prog)
		return;
	if (!glGetProgramParameter(cwp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(cwp->prog);
		cwp->prog = 0;
		return;
	}
	GLuint p = cwp->prog;
	cwp->uWthWin   = glGetUniformLocation(p, "uWthWin", 7);
	cwp->uAnimTime = glGetUniformLocation(p, "uAnimTime", 9);
	cwp->uSeaWet   = glGetUniformLocation(p, "uSeaWet", 7);
	cwp->uWthFw    = glGetUniformLocation(p, "uWthFw", 6);
	cwp->uDeckSpan = glGetUniformLocation(p, "uDeckSpan", 9);
}

static void gl_link_ssao_pipe(gl_ssao_pipe_t *sp)
{
	if (!sp->prog)
		return;
	if (!glGetProgramParameter(sp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(sp->prog);
		sp->prog = 0;
		return;
	}
	GLuint p = sp->prog;
	sp->uDepthTex     = glGetUniformLocation(p, "uDepthTex", 9);
	sp->uNearFar      = glGetUniformLocation(p, "uNearFar", 8);
	sp->uProjScale    = glGetUniformLocation(p, "uProjScale", 10);
	sp->uViewport     = glGetUniformLocation(p, "uViewport", 9);
	sp->uAnimTime     = glGetUniformLocation(p, "uAnimTime", 9);
	sp->uSceneUvScale = glGetUniformLocation(p, "uSceneUvScale", 13);
}

static void gl_link_bloom_pipe(gl_bloom_pipe_t *bp)
{
	if (!bp->prog)
		return;
	if (!glGetProgramParameter(bp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(bp->prog);
		bp->prog = 0;
		return;
	}
	GLuint p = bp->prog;
	bp->uSrcTex    = glGetUniformLocation(p, "uSrcTex", 7);
	bp->uTexelSize = glGetUniformLocation(p, "uTexelSize", 10);
	bp->uPassDir   = glGetUniformLocation(p, "uPassDir", 8);
	bp->uUvScale   = glGetUniformLocation(p, "uUvScale", 8);
}

static void gl_link_sky_pipe(gl_sky_pipe_t *sp)
{
	if (!sp->prog)
		return;
	if (!glGetProgramParameter(sp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(sp->prog);
		sp->prog = 0;
		return;
	}
	GLuint p = sp->prog;
	gl_bind_frame_ubo_prog(p);
	sp->uCamFwd        = glGetUniformLocation(p, "uCamFwd", 7);
	sp->uCamRight      = glGetUniformLocation(p, "uCamRight", 9);
	sp->uCamUp         = glGetUniformLocation(p, "uCamUp", 6);
	sp->uTanHalfAspect = glGetUniformLocation(p, "uTanHalfAspect", 14);
	sp->uEast          = glGetUniformLocation(p, "uEast", 5);
	sp->uSouth         = glGetUniformLocation(p, "uSouth", 6);
	sp->uZenith        = glGetUniformLocation(p, "uZenith", 7);
	sp->uTorusEye      = glGetUniformLocation(p, "uTorusEye", 9);
	sp->uTorusRadii    = glGetUniformLocation(p, "uTorusRadii", 11);
	sp->uAtmoHaloVis   = glGetUniformLocation(p, "uAtmoHaloVis", 12);
}

static void gl_link_water_pipe(gl_water_pipe_t *wp)
{
	if (!wp->prog)
		return;
	if (!glGetProgramParameter(wp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(wp->prog);
		wp->prog = 0;
		return;
	}
	GLuint p = wp->prog;
	gl_bind_frame_ubo_prog(p);
	wp->uHeightTex      = glGetUniformLocation(p, "uHeightTex", 10);
	wp->uSubstrateTex   = glGetUniformLocation(p, "uSubstrateTex", 13);
	wp->uChunkOrigin    = glGetUniformLocation(p, "uChunkOrigin", 12);
	wp->uChunkRelOrigin = glGetUniformLocation(p, "uChunkRelOrigin", 15);
	wp->uChunkSpan      = glGetUniformLocation(p, "uChunkSpan", 10);
	wp->uChunkLayers    = glGetUniformLocation(p, "uChunkLayers", 12);
	wp->uHeightScale    = glGetUniformLocation(p, "uHeightScale", 12);
	wp->uSeaLevel       = glGetUniformLocation(p, "uSeaLevel", 9);
	wp->uPlanetCenter   = glGetUniformLocation(p, "uPlanetCenter", 13);
	wp->uBodyRot        = glGetUniformLocation(p, "uBodyRot", 8);
	wp->uTorusRadii     = glGetUniformLocation(p, "uTorusRadii", 11);
	wp->uCloudShadowMap = glGetUniformLocation(p, "uCloudShadowMap", 15);
	wp->uTerrHorizonMap = glGetUniformLocation(p, "uTerrHorizonMap", 15);
	wp->uLambWakeHead   = glGetUniformLocation(p, "uLambWakeHead", 13);
	wp->uLambWakeXYT0   = glGetUniformLocation(p, "uLambWakeXYT0", 13);
	wp->uLambWakeXYT1   = glGetUniformLocation(p, "uLambWakeXYT1", 13);
	wp->uLambWakeVel0   = glGetUniformLocation(p, "uLambWakeVel0", 13);
	wp->uLambWakeVel1   = glGetUniformLocation(p, "uLambWakeVel1", 13);
	wp->uSceneColor     = glGetUniformLocation(p, "uSceneColor", 11);
	wp->uSceneDepth     = glGetUniformLocation(p, "uSceneDepth", 11);
	wp->uViewport       = glGetUniformLocation(p, "uViewport", 9);
	wp->uSceneUvScale   = glGetUniformLocation(p, "uSceneUvScale", 13);
	wp->uNearFar        = glGetUniformLocation(p, "uNearFar", 8);
	wp->uProjScale      = glGetUniformLocation(p, "uProjScale", 10);
	wp->uNoise2DTex     = glGetUniformLocation(p, "uNoise2DTex", 11);
	wp->uNoise3DTex     = glGetUniformLocation(p, "uNoise3DTex", 11);
	wp->uWaterMode      = glGetUniformLocation(p, "uWaterMode", 10);
	wp->aGridUV         = glGetAttribLocation(p, "a_grid_uv", 9);
	glUseProgram(p);
	if (wp->uHeightTex >= 0)      glUniform1i(wp->uHeightTex, 0);
	if (wp->uSubstrateTex >= 0)   glUniform1i(wp->uSubstrateTex, 1);
	if (wp->uSceneColor >= 0)     glUniform1i(wp->uSceneColor, 4);
	if (wp->uSceneDepth >= 0)     glUniform1i(wp->uSceneDepth, 5);
	if (wp->uCloudShadowMap >= 0) glUniform1i(wp->uCloudShadowMap, 7);
	if (wp->uTerrHorizonMap >= 0) glUniform1i(wp->uTerrHorizonMap, 9);
	if (wp->uNoise2DTex >= 0)     glUniform1i(wp->uNoise2DTex, 13);
	if (wp->uNoise3DTex >= 0)     glUniform1i(wp->uNoise3DTex, 14);
	if (wp->uWaterMode >= 0)      glUniform1i(wp->uWaterMode, 0);
}

static void gl_link_bb_pipe(gl_billboard_pipe_t *bp)
{
	if (!bp->prog)
		return;
	if (!glGetProgramParameter(bp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(bp->prog);
		bp->prog = 0;
		return;
	}
	GLuint p = bp->prog;
	gl_bind_frame_ubo_prog(p);
	bp->uAtlasTex       = glGetUniformLocation(p, "uAtlasTex", 9);
	bp->uAtlasNormTex   = glGetUniformLocation(p, "uAtlasNormTex", 13);
	bp->uSeaLevel       = glGetUniformLocation(p, "uSeaLevel", 9);
	bp->uCloudShadowMap = glGetUniformLocation(p, "uCloudShadowMap", 15);
	bp->uTerrHorizonMap = glGetUniformLocation(p, "uTerrHorizonMap", 15);
	bp->uPass           = glGetUniformLocation(p, "uPass", 5);
	bp->uCamAngles      = glGetUniformLocation(p, "uCamAngles", 10);
	bp->uHiZTex         = glGetUniformLocation(p, "uHiZTex", 7);
	bp->uHiZActive      = glGetUniformLocation(p, "uHiZActive", 10);
	bp->uTreeShadowTex  = glGetUniformLocation(p, "uTreeShadowTex", 14);
	bp->uNoise2DTex     = glGetUniformLocation(p, "uNoise2DTex", 11);
	bp->uNoise3DTex     = glGetUniformLocation(p, "uNoise3DTex", 11);
	bp->aPos            = glGetAttribLocation(p, "a_pos", 5);
	bp->aUV             = glGetAttribLocation(p, "a_uv", 4);
	bp->aTint           = glGetAttribLocation(p, "a_tint", 6);
	bp->aLocalPos       = glGetAttribLocation(p, "a_local_pos", 11);
	bp->aQuadUV         = glGetAttribLocation(p, "a_quad_uv", 9);
	bp->aSpriteBounds   = glGetAttribLocation(p, "a_sprite_bounds", 15);
	glUseProgram(p);
	if (bp->uTerrHorizonMap >= 0) glUniform1i(bp->uTerrHorizonMap, 9);
	if (bp->uNoise2DTex >= 0) glUniform1i(bp->uNoise2DTex, 13);
	if (bp->uNoise3DTex >= 0) glUniform1i(bp->uNoise3DTex, 14);
}

static void gl_link_terrain_shadow_pipe(gl_terrain_shadow_pipe_t *tp)
{
	if (!tp->prog)
		return;
	if (!glGetProgramParameter(tp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(tp->prog);
		tp->prog = 0;
		return;
	}
	GLuint p = tp->prog;
	tp->uHeightTex             = glGetUniformLocation(p, "uHeightTex", 10);
	tp->uChunkOrigin           = glGetUniformLocation(p, "uChunkOrigin", 12);
	tp->uChunkSpan             = glGetUniformLocation(p, "uChunkSpan", 10);
	tp->uChunkLayer            = glGetUniformLocation(p, "uChunkLayer", 11);
	tp->uHeightScale           = glGetUniformLocation(p, "uHeightScale", 12);
	tp->uTreeShadowWriteOrigin = glGetUniformLocation(p, "uTreeShadowWriteOrigin", 22);
	tp->uTreeShadowWriteVP     = glGetUniformLocation(p, "uTreeShadowWriteVP", 18);
	tp->aGridUV                = glGetAttribLocation(p, "a_grid_uv", 9);
}

static void gl_link_csm_pipe(gl_csm_pipe_t *cp)
{
	if (!cp->prog)
		return;
	if (!glGetProgramParameter(cp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(cp->prog);
		cp->prog = 0;
		return;
	}
	GLuint p = cp->prog;
	cp->uCsm          = glGetUniformLocation(p, "uCsm", 4);
	cp->uAnimTime     = glGetUniformLocation(p, "uAnimTime", 9);
	cp->uSeaWet       = glGetUniformLocation(p, "uSeaWet", 7);
	cp->uDeckSpan     = glGetUniformLocation(p, "uDeckSpan", 9);
	cp->uCloudShape3D = glGetUniformLocation(p, "uCloudShape3D", 13);
	if (cp->uCloudShape3D >= 0) {
		glUseProgram(p);
		glUniform1i(cp->uCloudShape3D, 15);
	}
}

static void gl_link_post_pipe(gl_post_pipe_t *pp)
{
	if (!pp->prog)
		return;
	if (!glGetProgramParameter(pp->prog, GL_LINK_STATUS)) {
		glDeleteProgram(pp->prog);
		pp->prog = 0;
		return;
	}
	GLuint p = pp->prog;
	pp->uSceneTex     = glGetUniformLocation(p, "uSceneTex", 9);
	pp->uBloomTex     = glGetUniformLocation(p, "uBloomTex", 9);
	pp->uSsaoTex      = glGetUniformLocation(p, "uSsaoTex", 8);
	pp->uSsaoActive   = glGetUniformLocation(p, "uSsaoActive", 11);
	pp->uBloomActive  = glGetUniformLocation(p, "uBloomActive", 12);
	pp->uExposure     = glGetUniformLocation(p, "uExposure", 9);
	pp->uCamDist      = glGetUniformLocation(p, "uCamDist", 8);
	pp->uSceneUvScale = glGetUniformLocation(p, "uSceneUvScale", 13);
	pp->uPostUvScale  = glGetUniformLocation(p, "uPostUvScale", 12);
	pp->uSceneTexel   = glGetUniformLocation(p, "uSceneTexel", 11);
	pp->uFxaaActive   = glGetUniformLocation(p, "uFxaaActive", 11);
}

void init_pipelines(void)
{
	/* Probe GL context readiness before allocating buffers or queuing shaders:
	 * in WASM worker mode, the real stage canvas attaches via stele:canvas_attach
	 * a few milliseconds after the first tick. Deferring init until a real context
	 * exists avoids double-compiling shaders across a throwaway canvas. */
	GLuint probe = glCreateBuffer();
	if (!probe)
		return;
	glDeleteBuffer(probe);

	nd_boot_init(&s_gl.boot, ND_BOOT_ALL_REQUIRED);

	/* Upload static geometry VBOs/IBOs and 1x1 neutral noise placeholders BEFORE
	 * queuing async shader compiles so frame 0 stays sub-millisecond on CPU. */
	init_grid_buffers();
	gl_init_noise_lut_placeholders();
	(void)stl_job_init(ND_WORKER_WASM_URL, 4, nd_seven_job_exec);
	(void)nd_mob_gl_register_mem();
	(void)nd_mob_gl_init(ND_MOB_GL_FLAG_ASYNC_ATLAS);
	gl_submit_boot_jobs();

	/* Tier A (17 Essential Scene + Ground Lighting Shaders): kick off ALL simultaneously
	 * so KHR_parallel_shader_compile compiles them in parallel on driver threads while
	 * the loading curtain is up (NEVER calling GL_LINK_STATUS synchronously). */
	s_gl.sky_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_sky(), nd_seven_gl_fs_sky());
	s_gl.terrain_pipes[ND_TERR_VAR_DRY_NEAR].pending_prog =
		create_program_async(nd_seven_gl_vs_terrain(), nd_seven_gl_fs_terrain_dry_near());
	s_gl.terrain_pipes[ND_TERR_VAR_SEABED_NEAR].pending_prog =
		create_program_async(nd_seven_gl_vs_terrain(), nd_seven_gl_fs_terrain_seabed_near());
	s_gl.water_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_water(), nd_seven_gl_fs_water());
	s_gl.post_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_csm(), nd_seven_gl_fs_post());
	s_gl.bb_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_billboard(), nd_seven_gl_fs_billboard());
	s_gl.mesh3d_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_mesh3d(), nd_seven_gl_fs_mesh3d());
	s_gl.mesh3d_opaque_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_mesh3d(), nd_seven_gl_fs_mesh3d_opaque());
	s_gl.grass_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_grass(), nd_seven_gl_fs_grass());
	s_gl.impostor_bake_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_impostor_bake(), nd_seven_gl_fs_impostor_bake());
	s_gl.impostor_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_impostor(), nd_seven_gl_fs_impostor());
	s_gl.csm_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_csm(), nd_seven_gl_fs_csm());
	s_gl.terrain_shadow_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_terrain_shadow(), nd_seven_gl_fs_terrain_shadow());
	s_gl.mesh3d_shadow_alpha_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_mesh3d_shadow(), nd_seven_gl_fs_mesh3d_shadow_alpha());
	s_gl.mesh3d_shadow_opaque_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_mesh3d_shadow(), nd_seven_gl_fs_mesh3d_shadow_opaque());
	s_gl.ssao_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_csm(), nd_seven_gl_fs_ssao());
	s_gl.bloom_pipe.pending_prog =
		create_program_async(nd_seven_gl_vs_csm(), nd_seven_gl_fs_bloom());

	s_gl.initialized = true;
	s_gl.pipelines_ready = false;
	s_gl.tier_b_queued = false;
	s_gl.tier_b_done = false;
	s_gl.shader_queue_stage = 0;
	gl_sync_boot_state();
}

#define GL_SHADER_QUEUE_GROUND_STAGES 4u
#define GL_SHADER_QUEUE_STAGES        9u

static void gl_queue_next_shader_stage(void)
{
	if (s_gl.shader_queue_stage >= GL_SHADER_QUEUE_STAGES)
		return;
	s_gl.tier_b_queued = true;
	switch (s_gl.shader_queue_stage++) {
	/* Tier B: Volumetric cloud deck shaders (streamed 1/frame after curtain lift) */
	case 0:
		s_gl.cloud_wth_pipe.pending_prog =
			create_program_async(nd_seven_gl_vs_csm(), nd_seven_gl_fs_cloud_wth());
		break;
	case 1:
		s_gl.cloud_comp_pipe.pending_prog =
			create_program_async(nd_seven_gl_vs_csm(), nd_seven_gl_fs_cloud_comp());
		break;
	case 2:
		s_gl.cloud_vol_pipe.pending_prog =
			create_program_async(nd_seven_gl_vs_cloud_vol(), nd_seven_gl_fs_cloud_vol());
		break;
	case 3:
		s_gl.cloud_reproj_pipe.pending_prog =
			create_program_async(nd_seven_gl_vs_csm(), nd_seven_gl_fs_cloud_reproj());
		break;
	/* Mid/high-altitude & orbital terrain variants (deferred until ground settled or camera climbs) */
	case 4:
		s_gl.terrain_pipes[ND_TERR_VAR_DRY_CSM].pending_prog =
			create_program_async(nd_seven_gl_vs_terrain(), nd_seven_gl_fs_terrain_dry_csm());
		break;
	case 5:
		s_gl.terrain_pipes[ND_TERR_VAR_SEABED_MID].pending_prog =
			create_program_async(nd_seven_gl_vs_terrain(), nd_seven_gl_fs_terrain_seabed_mid());
		break;
	case 6:
		s_gl.terrain_pipes[ND_TERR_VAR_MACRO].pending_prog =
			create_program_async(nd_seven_gl_vs_terrain(), nd_seven_gl_fs_terrain_macro());
		break;
	case 7:
		s_gl.terrain_pipes[ND_TERR_VAR_MACRO_FAR].pending_prog =
			create_program_async(nd_seven_gl_vs_terrain(), nd_seven_gl_fs_terrain_macro_far());
		break;
	case 8:
		s_gl.terrain_pipes[ND_TERR_VAR_ORBIT].pending_prog =
			create_program_async(nd_seven_gl_vs_terrain(), nd_seven_gl_fs_terrain_orbit());
		break;
	default:
		break;
	}
}

#define GL_POLL_PIPE(pipe_ptr, link_fn, pending_cnt) do { \
	if ((pipe_ptr)->pending_prog) { \
		if (glGetProgramParameter((pipe_ptr)->pending_prog, GL_COMPLETION_STATUS_KHR)) { \
			(pipe_ptr)->prog = (pipe_ptr)->pending_prog; \
			(pipe_ptr)->pending_prog = 0; \
			link_fn(pipe_ptr); \
		} else { \
			(pending_cnt)++; \
		} \
	} \
} while (0)

void poll_tier_b_pipelines(bool force_all)
{
	if (s_gl.tier_b_done)
		return;

	int in_flight = 0;

	for (int i = 0; i < ND_TERR_VAR_COUNT; i++)
		GL_POLL_PIPE(&s_gl.terrain_pipes[i], gl_link_terrain_pipe, in_flight);

	GL_POLL_PIPE(&s_gl.csm_pipe,                  gl_link_csm_pipe,                 in_flight);
	GL_POLL_PIPE(&s_gl.terrain_shadow_pipe,       gl_link_terrain_shadow_pipe,      in_flight);
	GL_POLL_PIPE(&s_gl.mesh3d_shadow_alpha_pipe,  gl_init_mesh3d_shadow_pipe_locs,  in_flight);
	GL_POLL_PIPE(&s_gl.mesh3d_shadow_opaque_pipe, gl_init_mesh3d_shadow_pipe_locs,  in_flight);

	GL_POLL_PIPE(&s_gl.cloud_vol_pipe,    gl_link_cloud_vol_pipe,    in_flight);
	GL_POLL_PIPE(&s_gl.cloud_wth_pipe,    gl_link_cloud_wth_pipe,    in_flight);
	GL_POLL_PIPE(&s_gl.cloud_comp_pipe,   gl_link_cloud_comp_pipe,   in_flight);
	GL_POLL_PIPE(&s_gl.cloud_reproj_pipe, gl_link_cloud_reproj_pipe, in_flight);
	GL_POLL_PIPE(&s_gl.ssao_pipe,         gl_link_ssao_pipe,         in_flight);
	GL_POLL_PIPE(&s_gl.bloom_pipe,        gl_link_bloom_pipe,        in_flight);

	/* Queue at most 1 Tier-B shader in flight at a time so background volumetric cloud
	 * and orbital shader compiles never stall interactive 60 FPS frames after curtain lift. */
	if (s_gl.shader_queue_stage < GL_SHADER_QUEUE_STAGES && (force_all || in_flight == 0)) {
		bool allow_queue = true;
		if (!force_all && s_gl.shader_queue_stage >= GL_SHADER_QUEUE_GROUND_STAGES) {
			allow_queue = (s_gl.cur_dist > 1200.0f) || (in_flight == 0 && s_gl.frame_count >= 16u);
		}
		if (allow_queue) {
			gl_queue_next_shader_stage();
			in_flight++;
		}
	}

	if (s_gl.shader_queue_stage >= GL_SHADER_QUEUE_STAGES && in_flight == 0)
		s_gl.tier_b_done = true;
}

bool check_pipelines_ready(void)
{
	if (s_gl.pipelines_ready)
		return true;
	if (!s_gl.initialized)
		return false;

	int boot_pending = 0;
	GL_POLL_PIPE(&s_gl.sky_pipe,                            gl_link_sky_pipe,         boot_pending);
	GL_POLL_PIPE(&s_gl.terrain_pipes[ND_TERR_VAR_DRY_NEAR], gl_link_terrain_pipe,     boot_pending);
	GL_POLL_PIPE(&s_gl.terrain_pipes[ND_TERR_VAR_SEABED_NEAR], gl_link_terrain_pipe,  boot_pending);
	GL_POLL_PIPE(&s_gl.water_pipe,                          gl_link_water_pipe,       boot_pending);
	GL_POLL_PIPE(&s_gl.post_pipe,                           gl_link_post_pipe,        boot_pending);
	GL_POLL_PIPE(&s_gl.bb_pipe,                             gl_link_bb_pipe,          boot_pending);
	GL_POLL_PIPE(&s_gl.mesh3d_pipe,                         gl_init_mesh3d_pipe_locs, boot_pending);
	GL_POLL_PIPE(&s_gl.mesh3d_opaque_pipe,                  gl_init_mesh3d_pipe_locs, boot_pending);
	GL_POLL_PIPE(&s_gl.grass_pipe,                          nd_seven_gl_link_grass_pipe,          boot_pending);
	GL_POLL_PIPE(&s_gl.impostor_bake_pipe,                  nd_seven_gl_link_impostor_bake_pipe,  boot_pending);
	GL_POLL_PIPE(&s_gl.impostor_pipe,                       nd_seven_gl_link_impostor_pipe,       boot_pending);
	GL_POLL_PIPE(&s_gl.csm_pipe,                            gl_link_csm_pipe,         boot_pending);
	GL_POLL_PIPE(&s_gl.terrain_shadow_pipe,                 gl_link_terrain_shadow_pipe,          boot_pending);
	GL_POLL_PIPE(&s_gl.mesh3d_shadow_alpha_pipe,            gl_init_mesh3d_shadow_pipe_locs,      boot_pending);
	GL_POLL_PIPE(&s_gl.mesh3d_shadow_opaque_pipe,           gl_init_mesh3d_shadow_pipe_locs,      boot_pending);
	GL_POLL_PIPE(&s_gl.ssao_pipe,                           gl_link_ssao_pipe,        boot_pending);
	GL_POLL_PIPE(&s_gl.bloom_pipe,                          gl_link_bloom_pipe,       boot_pending);

	if (boot_pending > 0) {
		gl_sync_boot_state();
		return false;
	}

	s_gl.pipelines_ready = true;
	gl_sync_boot_state();
	return true;
}

#undef GL_POLL_PIPE

void nd_seven_gl_shader_progress(int *out_ready, int *out_total)
{
	int total = 26;
	int ready = 0;
	if (s_gl.sky_pipe.prog) ready++;
	if (s_gl.terrain_pipes[ND_TERR_VAR_DRY_NEAR].prog) ready++;
	if (s_gl.terrain_pipes[ND_TERR_VAR_SEABED_NEAR].prog) ready++;
	if (s_gl.terrain_pipes[ND_TERR_VAR_DRY_CSM].prog) ready++;
	if (s_gl.terrain_pipes[ND_TERR_VAR_SEABED_MID].prog) ready++;
	if (s_gl.terrain_pipes[ND_TERR_VAR_MACRO].prog) ready++;
	if (s_gl.terrain_pipes[ND_TERR_VAR_MACRO_FAR].prog) ready++;
	if (s_gl.terrain_pipes[ND_TERR_VAR_ORBIT].prog) ready++;
	if (s_gl.water_pipe.prog) ready++;
	if (s_gl.post_pipe.prog) ready++;
	if (s_gl.bb_pipe.prog) ready++;
	if (s_gl.mesh3d_pipe.prog) ready++;
	if (s_gl.mesh3d_opaque_pipe.prog) ready++;
	if (s_gl.grass_pipe.prog) ready++;
	if (s_gl.impostor_bake_pipe.prog) ready++;
	if (s_gl.impostor_pipe.prog) ready++;
	if (s_gl.csm_pipe.prog) ready++;
	if (s_gl.terrain_shadow_pipe.prog) ready++;
	if (s_gl.mesh3d_shadow_alpha_pipe.prog) ready++;
	if (s_gl.mesh3d_shadow_opaque_pipe.prog) ready++;
	if (s_gl.cloud_vol_pipe.prog) ready++;
	if (s_gl.cloud_wth_pipe.prog) ready++;
	if (s_gl.cloud_comp_pipe.prog) ready++;
	if (s_gl.cloud_reproj_pipe.prog) ready++;
	if (s_gl.ssao_pipe.prog) ready++;
	if (s_gl.bloom_pipe.prog) ready++;
	if (out_ready) *out_ready = ready;
	if (out_total) *out_total = total;
}

bool gl_prewarm_pipelines(void)
{
	if (s_gl.pipelines_prewarmed || !s_gl.pipelines_ready || !s_gl.scene_ok || !s_gl.grid_vbo_macro)
		return false;

	/* Prewarm Tier-B pipelines incrementally only after the loading curtain lifts. */
	if (!nd_boot_is_curtain_lifted(&s_gl.boot))
		return false;

	/* Prewarm only Tier-B specialized terrain/cloud_vol pipelines (Tier-A ground/water
	 * shaders are already live from Reveal Frame 1). */
	static const uint8_t warm_order[6] = {
		ND_TERR_VAR_DRY_CSM,
		ND_TERR_VAR_SEABED_MID,
		ND_TERR_VAR_MACRO,
		ND_TERR_VAR_MACRO_FAR,
		ND_TERR_VAR_ORBIT,
		ND_TERR_VAR_COUNT + 1, /* cloud_vol */
	};
	const uint8_t total_steps = (uint8_t)(sizeof(warm_order) / sizeof(warm_order[0]));
	int pick = -1;
	bool any_unwarmed_unlinked = false;
	for (uint8_t o = 0; o < total_steps; o++) {
		uint8_t s = warm_order[o];
		if (s_gl.prewarmed_mask & (1u << s))
			continue;
		GLuint prog = 0;
		if (s < ND_TERR_VAR_COUNT)
			prog = s_gl.terrain_pipes[s].prog;
		else if (s == ND_TERR_VAR_COUNT)
			prog = s_gl.water_pipe.prog;
		else
			prog = s_gl.cloud_vol_pipe.prog;
		if (prog) {
			pick = (int)s;
			break;
		}
		any_unwarmed_unlinked = true;
	}

	if (pick < 0) {
		if (s_gl.tier_b_done || !any_unwarmed_unlinked) {
			s_gl.pipelines_prewarmed = true;
			if (s_gl.prewarm_dummy_rgba) {
				glDeleteTexture(s_gl.prewarm_dummy_rgba);
				s_gl.prewarm_dummy_rgba = 0;
			}
		}
		return false;
	}

	uint8_t idx = (uint8_t)pick;
	gl_upload_frame_ubo();
	if (!s_gl.height_array || !s_gl.substrate_array)
		gl_ensure_chunk_arrays(49u, 49u);
	if (!s_gl.prewarm_dummy_rgba) {
		uint8_t dummy_c[4] = { 128, 128, 128, 255 };
		s_gl.prewarm_dummy_rgba = glCreateTexture();
		glActiveTexture(GL_TEXTURE0 + 7);
		glBindTexture(GL_TEXTURE_2D, s_gl.prewarm_dummy_rgba);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, dummy_c);
	}

	GLuint dummy_rgba = s_gl.prewarm_dummy_rgba;

	static const GLenum rgba_units[] = {
		GL_TEXTURE0 + 7, GL_TEXTURE0 + 8, GL_TEXTURE0 + 9, GL_TEXTURE0 + 10, GL_TEXTURE0 + 11, GL_TEXTURE0 + 12
	};
	for (size_t i = 0; i < sizeof(rgba_units) / sizeof(rgba_units[0]); i++) {
		glActiveTexture(rgba_units[i]);
		glBindTexture(GL_TEXTURE_2D, dummy_rgba);
	}

	glViewport(0, 0, 1, 1);
	glDisable(GL_CULL_FACE);
	glDisable(GL_STENCIL_TEST);

	if (idx < ND_TERR_VAR_COUNT) {
		/* 1. Prewarm one instanced terrain variant into scene_fbo (RGBA16F MSAA) */
		const gl_terrain_pipe_t *tp = &s_gl.terrain_pipes[idx];
		if (tp->prog) {
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D_ARRAY, s_gl.height_array);
			glActiveTexture(GL_TEXTURE1);
			glBindTexture(GL_TEXTURE_2D_ARRAY, s_gl.substrate_array);
			glActiveTexture(GL_TEXTURE0);
			glEnable(GL_DEPTH_TEST);
			glDepthFunc(GL_LEQUAL);
			glDepthMask(GL_TRUE);
			glDisable(GL_BLEND);
			glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
			glUseProgram(tp->prog);
			if (s_gl.grid_vao_arr[0]) {
				glBindVertexArray(s_gl.grid_vao_arr[0]);
				glDrawElementsInstanced(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, 0, 1);
				glBindVertexArray(0);
			} else {
				glBindBuffer(GL_ARRAY_BUFFER, s_gl.grid_vbo_macro);
				glEnableVertexAttribArray(0);
				glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, 0);
				glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_gl.grid_ibo_macro);
				glDrawElementsInstanced(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, 0, 1);
			}
		}
	} else if (idx == ND_TERR_VAR_COUNT) {
		/* 2. Prewarm water pipeline into scene_fbo (exact color-mask & depth-mask state) */
		if (s_gl.water_pipe.prog) {
			glBindBuffer(GL_ARRAY_BUFFER, s_gl.grid_vbo_macro);
			glEnableVertexAttribArray(0);
			glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, 0);
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_gl.grid_ibo_macro);
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D_ARRAY, s_gl.height_array);
			glActiveTexture(GL_TEXTURE1);
			glBindTexture(GL_TEXTURE_2D_ARRAY, s_gl.substrate_array);
			glActiveTexture(GL_TEXTURE0 + 4);
			glBindTexture(GL_TEXTURE_2D, dummy_rgba);
			glActiveTexture(GL_TEXTURE0 + 5);
			glBindTexture(GL_TEXTURE_2D, dummy_rgba);
			glActiveTexture(GL_TEXTURE0);
			glEnable(GL_DEPTH_TEST);
			glDepthFunc(GL_LEQUAL);
			glDepthMask(GL_FALSE);
			glDisable(GL_BLEND);
			glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
			glUseProgram(s_gl.water_pipe.prog);
			if (s_gl.water_pipe.uChunkLayers >= 0)  glUniform3f(s_gl.water_pipe.uChunkLayers, 0.0f, 0.0f, 0.0f);
			if (s_gl.water_pipe.uViewport >= 0)     glUniform2f(s_gl.water_pipe.uViewport, 1.0f, 1.0f);
			if (s_gl.water_pipe.uSceneUvScale >= 0) glUniform2f(s_gl.water_pipe.uSceneUvScale, 1.0f, 1.0f);
			if (s_gl.water_pipe.uNearFar >= 0)      glUniform2f(s_gl.water_pipe.uNearFar, 2.0f, 10000.0f);
			if (s_gl.water_pipe.uProjScale >= 0)    glUniform2f(s_gl.water_pipe.uProjScale, 1.0f, 1.0f);
			if (s_gl.water_pipe.uWaterMode >= 0)    glUniform1i(s_gl.water_pipe.uWaterMode, 0);
			glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, 0);
		}
	} else {
		/* 3. Prewarm fullscreen volumetric cloud pipeline into cloud_q_fbo (RGBA16F 1x) */
		const gl_cloud_vol_pipe_t *cvp = &s_gl.cloud_vol_pipe;
		if (cvp->prog) {
			GLuint prewarm_fbo = s_gl.cloud_q_fbo ? s_gl.cloud_q_fbo : s_gl.cloud_hist_fbo[0];
			if (prewarm_fbo)
				glBindFramebuffer(GL_FRAMEBUFFER, prewarm_fbo);
			glActiveTexture(GL_TEXTURE0 + 5);
			glBindTexture(GL_TEXTURE_2D, dummy_rgba);
			glActiveTexture(GL_TEXTURE0 + 7);
			glBindTexture(GL_TEXTURE_2D, dummy_rgba);
			glActiveTexture(GL_TEXTURE0 + 8);
			glBindTexture(GL_TEXTURE_2D, dummy_rgba);
			glActiveTexture(GL_TEXTURE0 + 9);
			glBindTexture(GL_TEXTURE_2D, dummy_rgba);
			glActiveTexture(GL_TEXTURE0 + 13);
			glBindTexture(GL_TEXTURE_2D, s_gl.noise2d_tex ? s_gl.noise2d_tex : dummy_rgba);
			glActiveTexture(GL_TEXTURE0 + 15);
			glBindTexture(GL_TEXTURE_3D, s_gl.cloud_shape3d_tex);
			glActiveTexture(GL_TEXTURE0);
			glDisable(GL_DEPTH_TEST);
			glDepthMask(GL_FALSE);
			glDisable(GL_BLEND);
			glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
			glUseProgram(cvp->prog);
			if (cvp->uCamFwd >= 0)         glUniform3f(cvp->uCamFwd, 0.0f, 0.0f, -1.0f);
			if (cvp->uCamRight >= 0)       glUniform3f(cvp->uCamRight, 1.0f, 0.0f, 0.0f);
			if (cvp->uCamUp >= 0)          glUniform3f(cvp->uCamUp, 0.0f, 1.0f, 0.0f);
			if (cvp->uTanHalfAspect >= 0)  glUniform2f(cvp->uTanHalfAspect, 0.5f, 1.333f);
			if (cvp->uNearFar >= 0)        glUniform2f(cvp->uNearFar, 2.0f, 100000.0f);
			if (cvp->uInvTorusScale >= 0)  glUniform2f(cvp->uInvTorusScale, 1.0f, 1.0f);
			if (cvp->uWthNearWin >= 0)     glUniform3f(cvp->uWthNearWin, 0.0f, 0.0f, -1.0f);
			if (cvp->uWthFarWin >= 0)      glUniform3f(cvp->uWthFarWin, 0.0f, 0.0f, -1.0f);
			if (cvp->uWthGlobalValid >= 0) glUniform1f(cvp->uWthGlobalValid, 0.0f);
			if (cvp->uCloudWindDir >= 0)   glUniform2f(cvp->uCloudWindDir, 0.741f, -0.671f);
			nd_cloud_deck_t deck = nd_seven_gl_cloud_deck();
			if (cvp->uCloudParams >= 0)    glUniform4f(cvp->uCloudParams, deck.z_bot, deck.z_top, 6.0f, 2.0f);
			if (cvp->uSceneUvScale >= 0)   glUniform2f(cvp->uSceneUvScale, 1.0f, 1.0f);
			glDrawArrays(GL_TRIANGLES, 0, 3);
			glActiveTexture(GL_TEXTURE0 + 9);
			glBindTexture(GL_TEXTURE_2D, 0);
			glActiveTexture(GL_TEXTURE0 + 8);
			glBindTexture(GL_TEXTURE_2D, 0);
			glActiveTexture(GL_TEXTURE0 + 7);
			glBindTexture(GL_TEXTURE_2D, 0);
			glActiveTexture(GL_TEXTURE0 + 5);
			glBindTexture(GL_TEXTURE_2D, 0);
			glActiveTexture(GL_TEXTURE0);
		}
	}

	/* Restore clean GL state and rebind scene target before frame glClear */
	glDisable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glDepthMask(GL_TRUE);
	glEnable(GL_DEPTH_TEST);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	glActiveTexture(GL_TEXTURE2);
	glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
	glBindTexture(GL_TEXTURE_2D, 0);

	s_gl.prewarmed_mask |= (1u << idx);
	if (s_gl.tier_b_done) {
		uint32_t all_linked = 0u;
		for (uint8_t o = 0; o < total_steps; o++) {
			uint8_t s = warm_order[o];
			GLuint prog = (s < ND_TERR_VAR_COUNT) ? s_gl.terrain_pipes[s].prog
			            : ((s == ND_TERR_VAR_COUNT) ? s_gl.water_pipe.prog
			                                        : s_gl.cloud_vol_pipe.prog);
			if (prog)
				all_linked |= (1u << s);
		}
		if ((s_gl.prewarmed_mask & all_linked) == all_linked) {
			s_gl.pipelines_prewarmed = true;
			if (s_gl.prewarm_dummy_rgba) {
				glDeleteTexture(s_gl.prewarm_dummy_rgba);
				s_gl.prewarm_dummy_rgba = 0;
			}
		}
	}
	gl_bind_scene_target();
	return true;
}

