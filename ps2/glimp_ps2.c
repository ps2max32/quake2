/* glimp_ps2.c: the GLimp_* functions of ref_gl on libgl
   (libs/libgl): the mode of vid_ps2mode ("auto": the system's, MXOS's
   video.mode; or one of the modes MXOS allows, by name: "480p", "1080i",
   ...), drawn as the system draws (beam racing, colour depth: libgl's
   MXGL_SYSTEM); in the 720 and 1080 line modes the game's window 960 x 540
   (its 2D, in pixels, twice as large on the screen). The mode is set as the
   refresh starts (vid_ps2.c restarts it when vid_ps2mode changes). */

#include <mxgl.h>

#include "../ref_gl/gl_local.h"

int GLimp_Init(void *hinstance, void *hWnd) {
	mxgl_init();
	/* gl_ps2texquality: -1 (the default) the textures' top levels left out
	   only while GS memory overflows or the swap file is read
	   (MXGL_TEX_AUTO); 0, 1, 2: that many always */
	mxgl_texture_quality((int)ri.Cvar_Get("gl_ps2texquality", "-1", CVAR_ARCHIVE)->value);
	/* its limits (mxgl_texture_limits): GS memory high and low (% of the
	   room), swap-ins a second */
	int hi = 120, lo = 80, sw = 30;
	sscanf(ri.Cvar_Get("gl_ps2texlimits", "120 80 30", CVAR_ARCHIVE)->string, "%d%*c%d%*c%d", &hi, &lo, &sw);
	mxgl_texture_limits(hi, lo, sw);
	return true;
}

/* the mode (vid_ps2mode), and the window of it: 960 x 540 in the 720 and
   1080 line modes */
int GLimp_SetMode(int *pwidth, int *pheight, int mode, qboolean fullscreen) {
	const char *want = ri.Cvar_Get("vid_ps2mode", "auto", CVAR_ARCHIVE)->string;
	if (mxgl_set_mode(mxgl_mode_by_label(want) | MXGL_SYSTEM) < 0)
		ri.Con_Printf(PRINT_ALL, "beam racing: not enough memory\n");
	ri.Con_Printf(PRINT_ALL, "video: %s (%s)%s%s\n", mxgl_mode_name(), want,
	              mxgl_mode_flags() & MXGL_BEAM ? ", beam racing" : "",
	              mxgl_mode_flags() & MXGL_RGB24 ? ", 24-bit colour" : "");
	/* coloured light: the lightmaps' products a channel at a time
	   (gl_rsurf.c keeps them in 8 bits a channel); not in 1080i with beam
	   racing: the passes do not fit their time then (demo1: 620 of 12030 late,
	   against 44), in the TV's mode they do (no pass late, 5% of the frames) */
	int w, h;
	mxgl_screen(&w, &h);
	int big = h > 576;
	mxgl_color_light(ri.Cvar_Get("gl_ps2colorlight", "1", CVAR_ARCHIVE)->value != 0 &&
	                 !(big && (mxgl_mode_flags() & MXGL_BEAM)));
	if (big)
		w = 960, h = 540;
	mxgl_window(w, h);
	*pwidth = w;
	*pheight = h;
	ri.Vid_NewWindow(w, h);
	return rserr_ok;
}

void GLimp_Shutdown(void) {}
void GLimp_BeginFrame(float camera_separation) {}

void GLimp_EndFrame(void) {
	mxgl_end_frame();
	mxgl_frame_done();
}

void GLimp_AppActivate(qboolean active) {}
void GLimp_EnableLogging(qboolean enable) {}
void GLimp_LogNewFrame(void) {}

/* Q_ftol: x86 assembly on the PC (linux/math.s), a cast here (q_shared.h) */
