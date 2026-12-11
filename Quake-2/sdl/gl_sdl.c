/*
** gl_sdl.c -- GLimp_* for ref_gl (macOS and Linux), using an SDL2 window and a
** legacy (2.1 compatibility) OpenGL context.
*/

#include "../ref_gl/gl_local.h"
#include "sdl_ref.h"
#include "agent_ref.h"

static SDL_GLContext	gl_context;

/* The state linux/qgl_linux.c keeps (the library handle and the gl_log file);
   same layout as linux/glw_linux.h, which is X11-only. */
typedef struct
{
	void *OpenGLLib;
	FILE *log_fp;
} glwstate_t;

glwstate_t glw_state;

/* Id's linux/gl_glx.c:Fake_glColorTableEXT, which gl_rmain.c's R_Init installs
   on Linux when the driver has 3DFX_set_global_palette (never on modern GL). */
void Fake_glColorTableEXT( GLenum target, GLenum internalformat,
                             GLsizei width, GLenum format, GLenum type,
                             const GLvoid *table )
{
	byte temptable[256][4];
	byte *intbl;
	int i;

	for (intbl = (byte *)table, i = 0; i < 256; i++) {
		temptable[i][2] = *intbl++;
		temptable[i][1] = *intbl++;
		temptable[i][0] = *intbl++;
		temptable[i][3] = 255;
	}
	qgl3DfxSetPaletteEXT((GLuint *)temptable);
}

int GLimp_Init (void *hinstance, void *wndproc)
{
	AgentRef_Init();

	if (!SDL_WasInit(SDL_INIT_VIDEO))
	{
		if (SDL_InitSubSystem(SDL_INIT_VIDEO) < 0)
		{
			ri.Con_Printf(PRINT_ALL, "GLimp_Init: SDL video init failed: %s\n", SDL_GetError());
			return false;
		}
	}
	return true;
}

static void GLimp_DestroyWindow (void)
{
	if (gl_context)
	{
		SDL_GL_MakeCurrent(sdl_window, NULL);
		SDL_GL_DeleteContext(gl_context);
		gl_context = NULL;
	}
	if (sdl_window)
	{
		SDL_DestroyWindow(sdl_window);
		sdl_window = NULL;
	}
}

int GLimp_SetMode (int *pwidth, int *pheight, int mode, qboolean fullscreen)
{
	int		width, height;
	Uint32	flags;

	ri.Con_Printf(PRINT_ALL, "Initializing OpenGL display\n");
	ri.Con_Printf(PRINT_ALL, "...setting mode %d:", mode);

	if (!ri.Vid_GetModeInfo(&width, &height, mode))
	{
		ri.Con_Printf(PRINT_ALL, " invalid mode\n");
		return rserr_invalid_mode;
	}
	ri.Con_Printf(PRINT_ALL, " %d %d %s\n", width, height, fullscreen ? "FS" : "W");

	GLimp_DestroyWindow();

	SDL_GL_ResetAttributes();
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
	SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

	flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE;
	// vid_hidden 1: no visible window, for scripted runs (tools/agentshot.py)
	if (ri.Cvar_Get("vid_hidden", "0", 0)->value)
		flags |= SDL_WINDOW_HIDDEN;
	if (fullscreen)
		flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;

	sdl_window = SDL_CreateWindow("Quake 2", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
		width, height, flags);
	if (!sdl_window)
	{
		ri.Con_Printf(PRINT_ALL, "SDL_CreateWindow failed: %s\n", SDL_GetError());
		return fullscreen ? rserr_invalid_fullscreen : rserr_invalid_mode;
	}

	gl_context = SDL_GL_CreateContext(sdl_window);
	if (!gl_context)
	{
		ri.Con_Printf(PRINT_ALL, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
		GLimp_DestroyWindow();
		return rserr_invalid_mode;
	}
	SDL_GL_MakeCurrent(sdl_window, gl_context);

	// desktop fullscreen keeps the desktop resolution; render at that size
	SDL_GL_GetDrawableSize(sdl_window, &width, &height);
	ri.Con_Printf(PRINT_ALL, "...drawable size %dx%d\n", width, height);

	SDL_GL_SetSwapInterval(gl_swapinterval->value ? 1 : 0);
	gl_swapinterval->modified = false;

	gl_state.fullscreen = fullscreen;

	*pwidth = width;
	*pheight = height;

	// let the sound and input subsystems know about the new window
	ri.Vid_NewWindow(width, height);

	return rserr_ok;
}

void GLimp_Shutdown (void)
{
	GLimp_DestroyWindow();
}

void GLimp_BeginFrame (float camera_separation)
{
	int		w, h;

	/*
	** Entering desktop fullscreen (or the user resizing/zooming the
	** window) changes the drawable size asynchronously; follow it so the
	** 3D view and 2D overlays always cover the whole window.
	*/
	if (sdl_window)
	{
		SDL_GL_GetDrawableSize(sdl_window, &w, &h);
		if (w > 0 && h > 0 && (w != vid.width || h != vid.height))
		{
			vid.width = w;
			vid.height = h;
			ri.Vid_NewWindow(w, h);
			ri.Con_Printf(PRINT_DEVELOPER, "...drawable resized to %dx%d\n", w, h);
		}
	}

	if (gl_swapinterval->modified)
	{
		gl_swapinterval->modified = false;
		SDL_GL_SetSwapInterval(gl_swapinterval->value ? 1 : 0);
	}
}

/*
** Agent debug hooks (sdl/agent.c; not id code): capture the back buffer
** just before it is presented, and publish this frame's counters.
*/
static void GLimp_AgentHooks (void)
{
	if (AgentRef_StatsWanted())
	{
		char	buf[256];

		Com_sprintf(buf, sizeof(buf),
			"brush_polys=%d alias_polys=%d visible_textures=%d visible_lightmaps=%d",
			c_brush_polys, c_alias_polys, c_visible_textures, c_visible_lightmaps);
		AgentRef_PublishStats(buf);
	}

	if (AgentRef_CaptureWanted())
	{
		int		w, h, y;
		byte	*buf, *flipped;

		SDL_GL_GetDrawableSize(sdl_window, &w, &h);
		buf = malloc((size_t)w * h * 3);
		flipped = malloc((size_t)w * h * 3);
		if (buf && flipped)
		{
			qglFinish();
			qglReadBuffer(GL_BACK);
			qglPixelStorei(GL_PACK_ALIGNMENT, 1);
			qglReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, buf);
			for (y = 0; y < h; y++)		// GL is bottom-up
				memcpy(flipped + (size_t)y * w * 3, buf + (size_t)(h - 1 - y) * w * 3, (size_t)w * 3);
			AgentRef_WriteCapture(flipped, w, h);
		}
		free(buf);
		free(flipped);
	}
}

void GLimp_EndFrame (void)
{
	if (sdl_window)
	{
		GLimp_AgentHooks();
		SDL_GL_SwapWindow(sdl_window);
	}
}

void GLimp_AppActivate (qboolean active)
{
}
