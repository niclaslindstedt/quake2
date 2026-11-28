/*
** rw_sdl.c -- SWimp_* for ref_soft (macOS and Linux).
**
** The software renderer draws 8-bit paletted pixels into vid.buffer; each
** frame we expand them through the palette into a streaming SDL texture
** and let SDL_Renderer scale it to the window.
*/

#include "../ref_soft/r_local.h"
#include "sdl_ref.h"
#include "agent_ref.h"

static SDL_Renderer	*sdl_renderer;
static SDL_Texture	*sdl_texture;
static byte			*sw_buffer;
static Uint32		sw_palette[256];

int SWimp_Init (void *hInstance, void *wndProc)
{
	AgentRef_Init();

	if (!SDL_WasInit(SDL_INIT_VIDEO))
	{
		if (SDL_InitSubSystem(SDL_INIT_VIDEO) < 0)
		{
			ri.Con_Printf(PRINT_ALL, "SWimp_Init: SDL video init failed: %s\n", SDL_GetError());
			return false;
		}
	}
	return true;
}

void SWimp_Shutdown (void)
{
	if (sdl_texture)
	{
		SDL_DestroyTexture(sdl_texture);
		sdl_texture = NULL;
	}
	if (sdl_renderer)
	{
		SDL_DestroyRenderer(sdl_renderer);
		sdl_renderer = NULL;
	}
	if (sdl_window)
	{
		SDL_DestroyWindow(sdl_window);
		sdl_window = NULL;
	}
	free(sw_buffer);
	sw_buffer = NULL;
	vid.buffer = NULL;
}

static qboolean SWimp_InitGraphics (qboolean fullscreen)
{
	Uint32	flags;

	SWimp_Shutdown();

	// let the sound and input subsystems know about the new window
	ri.Vid_NewWindow(vid.width, vid.height);

	flags = 0;
	// vid_hidden 1: no visible window, for scripted runs (tools/agentshot.py)
	if (ri.Cvar_Get("vid_hidden", "0", 0)->value)
		flags |= SDL_WINDOW_HIDDEN;
	if (fullscreen)
		flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;

	sdl_window = SDL_CreateWindow("Quake 2", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
		vid.width, vid.height, flags);
	if (!sdl_window)
	{
		ri.Con_Printf(PRINT_ALL, "SDL_CreateWindow failed: %s\n", SDL_GetError());
		return false;
	}

	/*
	** The original blits immediately (XPutImage) without waiting for
	** vblank.  SDL's Metal backend always paces presents to the display, so
	** prefer its OpenGL backend with vsync off.
	*/
	SDL_SetHint(SDL_HINT_RENDER_VSYNC, "0");
	SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "opengl", SDL_HINT_DEFAULT);
	sdl_renderer = SDL_CreateRenderer(sdl_window, -1, SDL_RENDERER_ACCELERATED);
	if (!sdl_renderer)
		sdl_renderer = SDL_CreateRenderer(sdl_window, -1, 0);
	if (!sdl_renderer)
	{
		ri.Con_Printf(PRINT_ALL, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
		return false;
	}
	SDL_RenderSetLogicalSize(sdl_renderer, vid.width, vid.height);

	sdl_texture = SDL_CreateTexture(sdl_renderer, SDL_PIXELFORMAT_ARGB8888,
		SDL_TEXTUREACCESS_STREAMING, vid.width, vid.height);
	if (!sdl_texture)
	{
		ri.Con_Printf(PRINT_ALL, "SDL_CreateTexture failed: %s\n", SDL_GetError());
		return false;
	}

	sw_buffer = calloc(1, (size_t)vid.width * vid.height);
	if (!sw_buffer)
		return false;

	vid.buffer = sw_buffer;
	vid.rowbytes = vid.width;

	return true;
}

void SWimp_BeginFrame (float camera_separation)
{
}

/*
** Agent debug hooks (sdl/agent.c; not id code): publish this frame's
** counters and capture the 8-bit frame through the current palette, at the
** renderer's own resolution (SDL scales it to the window afterwards).
*/
extern edge_t	*r_edges, *edge_p;
extern surf_t	*surfaces, *surface_p;

static void SWimp_AgentHooks (void)
{
	static int	last_c_surf;

	if (AgentRef_StatsWanted())
	{
		char	buf[512];

		Com_sprintf(buf, sizeof(buf),
			"polys=%d drawn_polys=%d whole_polys=%d faceclip=%d alias_models=%d "
			"edges=%d surfaces=%d surfcache_builds=%d out_of_surfaces=%d out_of_edges=%d",
			r_polycount, r_drawnpolycount, r_wholepolycount, c_faceclip, r_amodels_drawn,
			r_edges ? (int)(edge_p - r_edges) : 0,
			surfaces ? (int)(surface_p - surfaces) : 0,
			c_surf - last_c_surf, r_outofsurfaces, r_outofedges);
		AgentRef_PublishStats(buf);
	}
	last_c_surf = c_surf;

	if (AgentRef_CaptureWanted())
	{
		byte	*rgb = malloc((size_t)vid.width * vid.height * 3);
		int		x, y;

		if (rgb)
		{
			for (y = 0; y < vid.height; y++)
			{
				const byte	*src = vid.buffer + y * vid.rowbytes;
				byte		*dst = rgb + (size_t)y * vid.width * 3;

				for (x = 0; x < vid.width; x++)
				{
					Uint32 c = sw_palette[src[x]];
					dst[x*3+0] = (c >> 16) & 0xff;
					dst[x*3+1] = (c >> 8) & 0xff;
					dst[x*3+2] = c & 0xff;
				}
			}
			AgentRef_WriteCapture(rgb, vid.width, vid.height);
			free(rgb);
		}
	}
}

void SWimp_EndFrame (void)
{
	void	*pixels;
	int		pitch, x, y;
	byte	*src;
	Uint32	*dst;

	if (!sdl_texture || !vid.buffer)
		return;

	if (SDL_LockTexture(sdl_texture, NULL, &pixels, &pitch) == 0)
	{
		for (y = 0; y < vid.height; y++)
		{
			src = vid.buffer + y * vid.rowbytes;
			dst = (Uint32 *)((byte *)pixels + y * pitch);
			for (x = 0; x < vid.width; x++)
				dst[x] = sw_palette[src[x]];
		}
		SDL_UnlockTexture(sdl_texture);
	}

	SWimp_AgentHooks();

	SDL_RenderClear(sdl_renderer);
	SDL_RenderCopy(sdl_renderer, sdl_texture, NULL, NULL);
	SDL_RenderPresent(sdl_renderer);
}

rserr_t SWimp_SetMode (int *pwidth, int *pheight, int mode, qboolean fullscreen)
{
	ri.Con_Printf(PRINT_ALL, "setting mode %d:", mode);

	if (!ri.Vid_GetModeInfo(pwidth, pheight, mode))
	{
		ri.Con_Printf(PRINT_ALL, " invalid mode\n");
		return rserr_invalid_mode;
	}

	ri.Con_Printf(PRINT_ALL, " %d %d\n", *pwidth, *pheight);

	if (*pwidth > MAXWIDTH || *pheight > MAXHEIGHT)
	{
		ri.Con_Printf(PRINT_ALL, "mode larger than %dx%d is not supported\n", MAXWIDTH, MAXHEIGHT);
		return rserr_invalid_mode;
	}

	// R_SetMode has already stored the size in vid.width / vid.height
	vid.width = *pwidth;
	vid.height = *pheight;

	if (!SWimp_InitGraphics(fullscreen))
		return rserr_invalid_mode;

	R_GammaCorrectAndSetPalette((const unsigned char *)d_8to24table);

	return rserr_ok;
}

/*
** The palette is in padded 4-byte RGBx format.  NULL means reuse the
** current palette.
*/
void SWimp_SetPalette (const unsigned char *palette)
{
	int		i;

	if (!palette)
		palette = (const unsigned char *)sw_state.currentpalette;

	for (i = 0; i < 256; i++)
		sw_palette[i] = 0xff000000u | ((Uint32)palette[i*4] << 16) |
			((Uint32)palette[i*4+1] << 8) | (Uint32)palette[i*4+2];
}

void SWimp_AppActivate (qboolean active)
{
}

void Sys_MakeCodeWriteable (unsigned long startaddr, unsigned long length)
{
	// only needed by the self-modifying x86 assembly, which is not built
}
