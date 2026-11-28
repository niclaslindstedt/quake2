/*
** agent_ref.c -- renderer side of the agent debug commands (macos/agent.c).
**
** NOT part of id's Quake 2.  Linked into ref_gl and ref_soft.  The video
** backends (gl_sdl.c / rw_sdl.c) call AgentRef_EndFrame() right before
** presenting a frame; it writes a requested capture and publishes renderer
** counters while the engine benchmarks.  Without agent commands it only
** looks at two cvars per frame.
*/

#include <zlib.h>

#include "../client/ref.h"
#include "agent_ref.h"

extern refimport_t ri;

static cvar_t	*agent_capture_path;
static cvar_t	*agent_stats;

void AgentRef_Init (void)
{
	agent_capture_path = ri.Cvar_Get("agent_capture_path", "", 0);
	agent_stats = ri.Cvar_Get("agent_stats", "0", 0);
}

qboolean AgentRef_CaptureWanted (void)
{
	return agent_capture_path && agent_capture_path->string[0];
}

qboolean AgentRef_StatsWanted (void)
{
	return agent_stats && agent_stats->value;
}

void AgentRef_PublishStats (const char *stats)
{
	ri.Cvar_Set("agent_rstats", (char *)stats);
}

/* ---------------------------------------------------------------------- */

static void put32be (FILE *f, unsigned v)
{
	fputc(v >> 24, f); fputc(v >> 16, f); fputc(v >> 8, f); fputc(v, f);
}

static void png_chunk (FILE *f, const char *type, const byte *data, unsigned len)
{
	uLong crc = crc32(0, (const Bytef *)type, 4);

	if (len)
		crc = crc32(crc, data, len);
	put32be(f, len);
	fwrite(type, 1, 4, f);
	if (len)
		fwrite(data, 1, len, f);
	put32be(f, (unsigned)crc);
}

static qboolean WritePNG (const char *path, const byte *rgb, int w, int h)
{
	static const byte sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
	byte	ihdr[13];
	byte	*raw, *z;
	uLongf	zlen;
	size_t	rawlen = (size_t)(w * 3 + 1) * h;
	int		y;
	FILE	*f;

	raw = malloc(rawlen);
	zlen = compressBound(rawlen);
	z = malloc(zlen);
	if (!raw || !z)
	{
		free(raw); free(z);
		return false;
	}
	for (y = 0; y < h; y++)
	{
		raw[y * (w * 3 + 1)] = 0;	// filter: none
		memcpy(raw + y * (w * 3 + 1) + 1, rgb + (size_t)y * w * 3, w * 3);
	}
	if (compress2(z, &zlen, raw, rawlen, 6) != Z_OK)
	{
		free(raw); free(z);
		return false;
	}

	f = fopen(path, "wb");
	if (!f)
	{
		free(raw); free(z);
		return false;
	}
	ihdr[0] = w >> 24; ihdr[1] = w >> 16; ihdr[2] = w >> 8; ihdr[3] = w;
	ihdr[4] = h >> 24; ihdr[5] = h >> 16; ihdr[6] = h >> 8; ihdr[7] = h;
	ihdr[8] = 8;	// bit depth
	ihdr[9] = 2;	// RGB
	ihdr[10] = ihdr[11] = ihdr[12] = 0;
	fwrite(sig, 1, 8, f);
	png_chunk(f, "IHDR", ihdr, 13);
	png_chunk(f, "IDAT", z, (unsigned)zlen);
	png_chunk(f, "IEND", NULL, 0);
	fclose(f);
	free(raw); free(z);
	return true;
}

static void put32le (FILE *f, unsigned v)
{
	fputc(v, f); fputc(v >> 8, f); fputc(v >> 16, f); fputc(v >> 24, f);
}

static qboolean WriteBMP (const char *path, const byte *rgb, int w, int h)
{
	int		pad = (4 - (w * 3) % 4) % 4;
	int		x, y;
	FILE	*f = fopen(path, "wb");

	if (!f)
		return false;
	fputc('B', f); fputc('M', f);
	put32le(f, 54 + (w * 3 + pad) * h);
	put32le(f, 0);
	put32le(f, 54);
	put32le(f, 40);
	put32le(f, w);
	put32le(f, h);
	fputc(1, f); fputc(0, f);		// planes
	fputc(24, f); fputc(0, f);		// bpp
	put32le(f, 0);
	put32le(f, (w * 3 + pad) * h);
	put32le(f, 2835); put32le(f, 2835);
	put32le(f, 0); put32le(f, 0);
	for (y = h - 1; y >= 0; y--)	// bottom-up
	{
		const byte *row = rgb + (size_t)y * w * 3;
		for (x = 0; x < w; x++)
		{
			fputc(row[x*3+2], f); fputc(row[x*3+1], f); fputc(row[x*3+0], f);
		}
		for (x = 0; x < pad; x++)
			fputc(0, f);
	}
	fclose(f);
	return true;
}

/*
** rgb: top-down, tightly packed 24-bit RGB.  Writes the requested capture
** and clears agent_capture_path so the engine continues its script.
*/
void AgentRef_WriteCapture (const byte *rgb, int w, int h)
{
	char		path[1024];
	const char	*ext;
	qboolean	ok;

	strlcpy(path, agent_capture_path->string, sizeof(path));
	ext = strrchr(path, '.');
	if (ext && !Q_stricmp((char *)ext, ".bmp"))
		ok = WriteBMP(path, rgb, w, h);
	else
		ok = WritePNG(path, rgb, w, h);

	if (ok)
		ri.Con_Printf(PRINT_ALL, "agent: captured %dx%d frame to %s\n", w, h, path);
	else
		ri.Con_Printf(PRINT_ALL, "agent: failed to write %s\n", path);
	ri.Cvar_Set("agent_capture_path", "");
}
