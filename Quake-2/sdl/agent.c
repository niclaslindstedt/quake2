/*
** agent.c -- automation / debug commands for driving the game from scripts
** (SDL port addition, NOT part of id's Quake 2).  Same interface as the
** Quake 1 port (quake/Quake/WinQuake/sdl/agent.c) and tools/agentshot.py.
**
** Commands
**   setpos x y z [pitch yaw roll]   teleport the local player (needs a local server)
**   getpos                          print "setpos ..." for the current position
**   agent_when_ready <cmds>         run <cmds> once fully in game, console retracted,
**                                   + agent_settle frames
**   agent_sleep <frames> <cmds>     run <cmds> after <frames> presented frames
**   agent_capture <file.png> [state.json]  save the next finished frame (PNG; .bmp also works)
**   agent_bench <frames> <file>     measure frames, write JSON stats (+ state)
**   agent_info [file]               print / write JSON with the current state
**   agent_quit                      exit immediately (no config.cfg write)
**   agent_hud 0|1                   hide / restore the status bar (Quake 2 has no
**                                   vanilla way; the layout string is cleared locally)
**   agent_ents <file.json> [prefix] write the game's in-use edicts as JSON (only those
**                                   whose classname starts with prefix, if given)
**   agent_at <seconds> <cmds>       run <cmds> once the game's level time reaches <seconds>
**
** Quote multi-command text: agent_sleep 10 "give Railgun; use Railgun"
**
** Pieces elsewhere (all in sdl/):
**   agent_sv.c     server half of setpos/getpos (server.h and client.h can't be mixed)
**   agent_game.c   reads the game module's edicts and level time (built with g_local.h)
**   vid_so.c       wraps the renderer's BeginFrame/RenderFrame/EndFrame to time
**                  render and present (Agent_Ref* below), and supports vid_hidden
**   agent_ref.c    in the renderers: writes captures (cvar agent_capture_path)
**                  and publishes counters (cvar agent_rstats while agent_stats 1)
**   sys_sdl.c    calls Agent_Init at startup and Agent_Frame after every frame
**
** This program is free software; you can redistribute it and/or modify it
** under the terms of the GNU General Public License version 2 or later.
*/

#include "../client/client.h"

#include <time.h>
#include <unistd.h>

qboolean Agent_SV_SetPos (vec3_t pos, vec3_t angles);	// agent_sv.c
qboolean Agent_SV_GetPos (vec3_t pos);
qboolean Agent_SV_GameEdicts (void **edicts, int *edict_size, int *num_edicts, const char **map);
float	Agent_Game_LevelTime (void);						// agent_game.c
int		Agent_Game_WriteEnts (FILE *f, void *edicts, int edict_size, int num_edicts,
			const char *map, float skill, const char *prefix);
int		Agent_Game_EdictSize (void);
int		Agent_SV_WriteSharedEnts (FILE *f, float time, float skill, const char *prefix);	// agent_sv.c
float	Agent_SV_LevelTime (void);
void	*Sys_GameSymbol (const char *name);					// sys_sdl.c

/*
** A game module built with its own copy of agent_game.c (a mission pack's,
** Makefile.sdl) exports these; its edicts and level differ from baseq2's, so
** they are read through the module's copy when it has one.
*/
typedef float	(*agent_leveltime_t) (void);
typedef int		(*agent_writeents_t) (FILE *f, void *edicts, int edict_size, int num_edicts,
			const char *map, float skill, const char *prefix);

extern cvar_t	*vid_ref;
extern cvar_t	*cl_maxfps;

#define MAX_PENDING		64
#define MAX_RSTAT_KEYS	24
#define AGENT_PATH		1024

typedef struct
{
	int		frames;			// frames left; -1 = waiting for "ready"
	int		settle;			// frames counted while ready
	char	text[1024];
} pending_t;

static pending_t	pending[MAX_PENDING];
static int			numpending;

// agent_at: commands waiting for a level time, fired in the order they were queued
#define MAX_TIMED		32
typedef struct
{
	float	time;
	char	text[1024];
} timed_t;

static timed_t	timed[MAX_TIMED];
static int		numtimed;

static cvar_t	*agent_settle;
static cvar_t	*agent_capture_path;
static cvar_t	*agent_stats;
static cvar_t	*agent_rstats;

static int		last_framecount;
static int		capture_wait;

static char		saved_statusbar[MAX_QPATH * 32];	// CS_STATUSBAR spans several configstrings
static qboolean	hud_hidden;

/* filled by the renderer wrappers in vid_so.c */
static double	t_begin, t_endstart;
static double	frame_render_ms, frame_present_ms;
static qboolean	frame_rendered3d;

typedef struct
{
	int		frames_left, frames_total;
	char	path[AGENT_PATH];
	double	last_time;
	double	frame_ms_sum, frame_ms_min, frame_ms_max;
	double	render_ms_sum, render_ms_min, render_ms_max;
	double	present_ms_sum;
	int		samples, frame_samples, frames_3d;
	double	entities, dlights, particles;
	int		nkeys;
	char	keys[MAX_RSTAT_KEYS][32];
	double	sums[MAX_RSTAT_KEYS];
	double	maxs[MAX_RSTAT_KEYS];
} bench_t;

static bench_t	bench;

/*
=============================================================================
helpers
=============================================================================
*/

static double Agent_Now (void)
{
#ifdef __APPLE__
	return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9;
#else
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
#endif
}

/* renderer wrappers (vid_so.c) */
void Agent_RefBeginFrame (void)
{
	t_begin = Agent_Now();
	frame_rendered3d = false;
}

void Agent_RefRenderFrame (void)
{
	frame_rendered3d = true;
}

void Agent_RefEndFrameStart (void)
{
	t_endstart = Agent_Now();
	frame_render_ms = t_begin > 0 ? (t_endstart - t_begin) * 1000.0 : 0;
}

void Agent_RefEndFrameDone (void)
{
	frame_present_ms = (Agent_Now() - t_endstart) * 1000.0;
}

// text after the first <skip> tokens of the command line, unquoted if it is
// a single quoted string
static char *Agent_ArgsAfter (int skip)
{
	static char	buf[1024];
	char		*s = Cmd_Args ();
	int			i, len;

	if (!s)
		return "";
	for (i = 0 ; i < skip ; i++)
	{
		while (*s == ' ' || *s == '\t') s++;
		if (*s == '"')
		{
			s++;
			while (*s && *s != '"') s++;
			if (*s) s++;
		}
		else
			while (*s && *s != ' ' && *s != '\t') s++;
	}
	while (*s == ' ' || *s == '\t') s++;
	strlcpy (buf, s, sizeof(buf));
	len = strlen (buf);
	while (len > 0 && (buf[len-1] == ' ' || buf[len-1] == '\n' || buf[len-1] == '\r'))
		buf[--len] = 0;
	if (len >= 2 && buf[0] == '"' && buf[len-1] == '"')
	{
		buf[len-1] = 0;
		return buf + 1;
	}
	return buf;
}

static void Agent_Queue (int frames, char *text)
{
	if (numpending == MAX_PENDING)
	{
		Com_Printf ("agent: too many pending commands\n");
		return;
	}
	pending[numpending].frames = frames;
	pending[numpending].settle = 0;
	strlcpy (pending[numpending].text, text, sizeof(pending[0].text));
	numpending++;
}

static qboolean Agent_InGame (void)
{
	return cls.state == ca_active && cl.refresh_prepped && !cls.disable_screen
		&& !cl.cinematictime;
}

// in game, and the console has finished sliding away (unless it was opened)
static qboolean Agent_Ready (void)
{
	return Agent_InGame () && (scr_con_current <= 0 || cls.key_dest == key_console);
}

/* gun model -> item name */
static const char *Agent_WeaponName (const char *model)
{
	static const struct { const char *dir, *name; } names[] = {
		{ "v_blast", "Blaster" },			{ "v_shotg2", "Super Shotgun" },
		{ "v_shotg", "Shotgun" },			{ "v_machn", "Machinegun" },
		{ "v_chain", "Chaingun" },			{ "v_handgr", "Grenades" },
		{ "v_launch", "Grenade Launcher" },	{ "v_rocket", "Rocket Launcher" },
		{ "v_hyperb", "HyperBlaster" },		{ "v_rail", "Railgun" },
		{ "v_bfg", "BFG10K" },
		{ NULL, NULL }
	};
	int i;

	if (!model || !model[0])
		return "none";
	for (i = 0; names[i].dir; i++)
	{
		char pat[64];
		Com_sprintf (pat, sizeof(pat), "/%s/", names[i].dir);
		if (strstr (model, pat))
			return names[i].name;
	}
	return model;
}

// the player's origin: the server's entity when we run the server, else the
// last playerstate received
static void Agent_GetPosition (vec3_t origin, vec3_t angles)
{
	int i;

	if (!Agent_SV_GetPos (origin))
		for (i = 0 ; i < 3 ; i++)
			origin[i] = cl.frame.playerstate.pmove.origin[i] * 0.125f;
	VectorCopy (cl.refdef.viewangles, angles);
}

static void Agent_WriteJSONString (FILE *f, const char *s)
{
	fputc ('"', f);
	for ( ; s && *s ; s++)
	{
		unsigned char c = *s & 0x7f;
		if (c == '"' || c == '\\') fprintf (f, "\\%c", c);
		else if (c == '\n') fputs ("\\n", f);
		else if (c < 32) fprintf (f, "\\u%04x", c);
		else fputc (c, f);
	}
	fputc ('"', f);
}

static void Agent_WriteState (FILE *f)
{
	player_state_t	*ps = &cl.frame.playerstate;
	vec3_t			origin, angles;
	const char		*gunmodel = "";
	char			map[MAX_QPATH], *slash, *ext;
	int				leaf = -1, cluster = -1, area = -1, contents = 0;

	Agent_GetPosition (origin, angles);
	if (ps->gunindex > 0 && ps->gunindex < MAX_MODELS)
		gunmodel = cl.configstrings[CS_MODELS + ps->gunindex];
	if (cl.refresh_prepped && cl.configstrings[CS_MODELS + 1][0])
	{
		leaf = CM_PointLeafnum (cl.refdef.vieworg);
		cluster = CM_LeafCluster (leaf);
		area = CM_LeafArea (leaf);
		contents = CM_PointContents (cl.refdef.vieworg, 0);
	}
	// "maps/base1.bsp" -> "base1"
	slash = strrchr (cl.configstrings[CS_MODELS + 1], '/');
	strlcpy (map, slash ? slash + 1 : cl.configstrings[CS_MODELS + 1], sizeof(map));
	if ((ext = strstr (map, ".bsp")) != NULL)
		*ext = 0;

	fprintf (f, "  \"state\": {\n");
	fprintf (f, "    \"game\": \"quake2\",\n");
	fprintf (f, "    \"map\": ");
	Agent_WriteJSONString (f, map);
	fprintf (f, ",\n    \"levelname\": ");
	Agent_WriteJSONString (f, cl.configstrings[CS_NAME]);
	fprintf (f, ",\n    \"in_game\": %s,\n", Agent_InGame () ? "true" : "false");
	fprintf (f, "    \"origin\": [%.3f, %.3f, %.3f],\n", origin[0], origin[1], origin[2]);
	fprintf (f, "    \"eye\": [%.3f, %.3f, %.3f],\n", cl.refdef.vieworg[0], cl.refdef.vieworg[1], cl.refdef.vieworg[2]);
	fprintf (f, "    \"angles\": [%.3f, %.3f, %.3f],\n", angles[0], angles[1], angles[2]);
	fprintf (f, "    \"setpos\": \"setpos %.1f %.1f %.1f %.1f %.1f %.1f\",\n",
		origin[0], origin[1], origin[2], angles[0], angles[1], angles[2]);
	fprintf (f, "    \"weapon\": ");
	Agent_WriteJSONString (f, Agent_WeaponName (gunmodel));
	fprintf (f, ",\n    \"weapon_model\": ");
	Agent_WriteJSONString (f, gunmodel);
	fprintf (f, ",\n    \"health\": %d,\n", ps->stats[STAT_HEALTH]);
	fprintf (f, "    \"armor\": %d,\n", ps->stats[STAT_ARMOR]);
	fprintf (f, "    \"ammo\": {\"current\": %d},\n", ps->stats[STAT_AMMO]);
	fprintf (f, "    \"frags\": %d,\n", ps->stats[STAT_FRAGS]);
	fprintf (f, "    \"skill\": %d,\n", (int)Cvar_VariableValue ("skill"));
	fprintf (f, "    \"time\": %.3f,\n", cl.time / 1000.0);
	fprintf (f, "    \"paused\": %s,\n", Cvar_VariableValue ("paused") ? "true" : "false");
	fprintf (f, "    \"view_leaf\": %d,\n", leaf);
	fprintf (f, "    \"view_cluster\": %d,\n", cluster);
	fprintf (f, "    \"view_area\": %d,\n", area);
	fprintf (f, "    \"view_contents\": %d,\n", contents);
	fprintf (f, "    \"resolution\": [%d, %d],\n", viddef.width, viddef.height);
	fprintf (f, "    \"refdef\": [%d, %d, %d, %d],\n", cl.refdef.x, cl.refdef.y, cl.refdef.width, cl.refdef.height);
	fprintf (f, "    \"fov\": %.1f,\n", cl.refdef.fov_x);
	fprintf (f, "    \"viewsize\": %.0f,\n", scr_viewsize ? scr_viewsize->value : 0);
	fprintf (f, "    \"hud\": %s,\n", hud_hidden ? "false" : "true");
	fprintf (f, "    \"renderer\": ");
	Agent_WriteJSONString (f, vid_ref ? vid_ref->string : "");
	fprintf (f, "\n  }");
}

/*
=============================================================================
commands
=============================================================================
*/

static void Agent_SetPos_f (void)
{
	vec3_t	origin, angles;
	int		i;

	if (Cmd_Argc () != 4 && Cmd_Argc () != 7)
	{
		Com_Printf ("usage: setpos x y z [pitch yaw roll]\n");
		return;
	}
	for (i = 0 ; i < 3 ; i++)
		origin[i] = atof (Cmd_Argv (1 + i));
	if (Cmd_Argc () == 7)
		for (i = 0 ; i < 3 ; i++)
			angles[i] = atof (Cmd_Argv (4 + i));
	else
		VectorCopy (cl.refdef.viewangles, angles);

	if (!Agent_SV_SetPos (origin, angles))
		return;

	// the server zeroed delta_angles, so the command angles are the view angles
	VectorCopy (angles, cl.viewangles);
	Com_Printf ("setpos %.1f %.1f %.1f %.1f %.1f %.1f\n",
		origin[0], origin[1], origin[2], angles[0], angles[1], angles[2]);
}

static void Agent_GetPos_f (void)
{
	vec3_t	origin, angles;

	Agent_GetPosition (origin, angles);
	Com_Printf ("setpos %.1f %.1f %.1f %.1f %.1f %.1f\n",
		origin[0], origin[1], origin[2], angles[0], angles[1], angles[2]);
}

static void Agent_WhenReady_f (void)
{
	if (Cmd_Argc () < 2)
	{
		Com_Printf ("usage: agent_when_ready <commands>\n");
		return;
	}
	Agent_Queue (-1, Agent_ArgsAfter (0));
}

static void Agent_Sleep_f (void)
{
	if (Cmd_Argc () < 3)
	{
		Com_Printf ("usage: agent_sleep <frames> <commands>\n");
		return;
	}
	Agent_Queue (atoi (Cmd_Argv (1)), Agent_ArgsAfter (1));
}

static void Agent_At_f (void)
{
	if (Cmd_Argc () < 3)
	{
		Com_Printf ("usage: agent_at <seconds> <commands>  (level time, as agent_ents reports it)\n");
		return;
	}
	if (numtimed == MAX_TIMED)
	{
		Com_Printf ("agent_at: %i commands already pending; wait for one to run\n", MAX_TIMED);
		return;
	}
	timed[numtimed].time = atof (Cmd_Argv (1));
	strlcpy (timed[numtimed].text, Agent_ArgsAfter (1), sizeof(timed[0].text));
	numtimed++;
}

/* level time of the running local game, or -1 */
static float Agent_LevelTime (void)
{
	void		*edicts;
	int			size, num;
	const char	*map;

	if (!Agent_SV_GameEdicts (&edicts, &size, &num, &map))
		return -1;
	{
		agent_leveltime_t	own = (agent_leveltime_t)Sys_GameSymbol ("Agent_Module_LevelTime");
		if (own)
			return own ();
		// a mod's own library without the global "level": the server's frame count
		return Sys_GameSymbol ("level") ? Agent_Game_LevelTime () : Agent_SV_LevelTime ();
	}
}

static void Agent_TimedFrame (void)
{
	float	now = Agent_LevelTime ();
	int		i, j;

	if (now < 0)
		return;
	for (i = 0 ; i < numtimed ; )
	{
		if (now + 0.0001f >= timed[i].time)
		{
			Cbuf_AddText (timed[i].text);
			Cbuf_AddText ("\n");
			for (j = i + 1 ; j < numtimed ; j++)
				timed[j - 1] = timed[j];
			numtimed--;
			continue;
		}
		i++;
	}
}

static void Agent_Ents_f (void)
{
	void		*edicts;
	int			size, num, count;
	const char	*map, *prefix;
	FILE		*f;

	if (Cmd_Argc () < 2)
	{
		Com_Printf ("usage: agent_ents <file.json> [classname-prefix]\n");
		return;
	}
	if (!Agent_SV_GameEdicts (&edicts, &size, &num, &map))
	{
		Com_Printf ("agent_ents: no local game running; load a map first (map base1)\n");
		return;
	}
	f = fopen (Cmd_Argv (1), "w");
	if (!f)
	{
		Com_Printf ("agent_ents: can't write %s; check the directory exists\n", Cmd_Argv (1));
		return;
	}
	prefix = Cmd_Argc () > 2 ? Cmd_Argv (2) : NULL;
	{
		agent_writeents_t	own = (agent_writeents_t)Sys_GameSymbol ("Agent_Module_WriteEnts");
		const char			*game = Cvar_VariableString ("game");

		if (own)
			count = own (f, edicts, size, num, map, Cvar_VariableValue ("skill"), prefix);
		else if ((!game[0] || !strcmp (game, BASEDIRNAME)) && size == Agent_Game_EdictSize ())
			count = Agent_Game_WriteEnts (f, edicts, size, num, map, Cvar_VariableValue ("skill"), prefix);
		else
		{
			// a mod's own game library: its edict_t past the shared head is its own layout
			Com_Printf ("agent_ents: the game module has no agent code (only baseq2's and the mission packs' have it); writing the fields the server shares with any game\n");
			count = Agent_SV_WriteSharedEnts (f, Agent_LevelTime (), Cvar_VariableValue ("skill"), prefix);
		}
	}
	fclose (f);
	if (count >= 0)
		Com_Printf ("agent_ents: %i entities -> %s\n", count, Cmd_Argv (1));
}

// agent_capture <file.png> [state.json]: with a second path, the state JSON of the same frame
static char	capture_state[MAX_OSPATH];

static void Agent_Capture_f (void)
{
	if (Cmd_Argc () < 2)
	{
		Com_Printf ("usage: agent_capture <file.png> [state.json]\n");
		return;
	}
	// written by the renderer at the end of the next frame (agent_ref.c)
	if (Cmd_Argc () == 3)
	{
		Cvar_Set ("agent_capture_path", Cmd_Argv (1));
		strlcpy (capture_state, Cmd_Argv (2), sizeof(capture_state));
	}
	else
	{
		Cvar_Set ("agent_capture_path", Agent_ArgsAfter (0));
		capture_state[0] = 0;
	}
	capture_wait = 0;
}

static void Agent_Bench_f (void)
{
	if (Cmd_Argc () < 3)
	{
		Com_Printf ("usage: agent_bench <frames> <file.json>\n");
		return;
	}
	memset (&bench, 0, sizeof(bench));
	bench.frames_total = bench.frames_left = atoi (Cmd_Argv (1));
	if (bench.frames_total <= 0)
		bench.frames_total = bench.frames_left = 60;
	strlcpy (bench.path, Agent_ArgsAfter (1), sizeof(bench.path));
	bench.frame_ms_min = bench.render_ms_min = 1e9;
	Cvar_Set ("agent_rstats", "");
	Cvar_Set ("agent_stats", "1");		// renderers publish counters while set
}

static void Agent_Info_f (void)
{
	FILE	*f;

	if (Cmd_Argc () >= 2)
	{
		f = fopen (Agent_ArgsAfter (0), "w");
		if (!f)
		{
			Com_Printf ("agent_info: can't write %s\n", Agent_ArgsAfter (0));
			return;
		}
	}
	else
		f = stdout;
	fprintf (f, "{\n");
	Agent_WriteState (f);
	fprintf (f, "\n}\n");
	if (f != stdout)
		fclose (f);
	else
		fflush (stdout);
	Agent_GetPos_f ();
}

int Key_StringToKeynum (char *str);	// keys.c

// agent_key <key>: press and release a key, as if typed (key names as for bind)
static void Agent_Key_f (void)
{
	int key;

	if (Cmd_Argc () != 2)
	{
		Com_Printf ("usage: agent_key <key>\n");
		return;
	}
	key = Key_StringToKeynum (Cmd_Argv (1));
	if (key < 0)
	{
		Com_Printf ("agent_key: unknown key %s\n", Cmd_Argv (1));
		return;
	}
	Key_Event (key, true, Sys_Milliseconds ());
	Key_Event (key, false, Sys_Milliseconds ());
}

static void Agent_Quit_f (void)
{
	fflush (stdout);
	_exit (0);		// skip CL_Shutdown: no config.cfg write
}

/*
** The status bar is a layout program the server sends in CS_STATUSBAR
** (game/g_spawn.c:single_statusbar, drawn by cl_scrn.c:SCR_DrawStats).
** Clearing the client's copy hides it until the next map load.
*/
static void Agent_Hud_f (void)
{
	int		show = Cmd_Argc () < 2 ? 1 : atoi (Cmd_Argv (1));
	char	*cs = cl.configstrings[CS_STATUSBAR];
	size_t	space = sizeof(cl.configstrings[0]) * (CS_AIRACCEL - CS_STATUSBAR);
	size_t	n = sizeof(saved_statusbar) < space ? sizeof(saved_statusbar) : space;

	if (!show && !hud_hidden)
	{
		memcpy (saved_statusbar, cs, n);
		cs[0] = 0;
		hud_hidden = true;
	}
	else if (show && hud_hidden)
	{
		memcpy (cs, saved_statusbar, n);
		hud_hidden = false;
	}
}

/*
=============================================================================
frame hook (sys_sdl.c, after every Qcommon_Frame)
=============================================================================
*/

static void Agent_AccumulateRStats (void)
{
	char	buf[1024], *tok, *eq, *save;
	int		k;

	strlcpy (buf, agent_rstats->string, sizeof(buf));
	for (tok = strtok_r (buf, " ", &save); tok; tok = strtok_r (NULL, " ", &save))
	{
		double v;

		if (!(eq = strchr (tok, '=')))
			continue;
		*eq = 0;
		v = atof (eq + 1);
		for (k = 0; k < bench.nkeys; k++)
			if (!strcmp (bench.keys[k], tok))
				break;
		if (k == bench.nkeys)
		{
			if (bench.nkeys == MAX_RSTAT_KEYS)
				continue;
			strlcpy (bench.keys[k], tok, sizeof(bench.keys[k]));
			bench.nkeys++;
		}
		bench.sums[k] += v;
		if (v > bench.maxs[k])
			bench.maxs[k] = v;
	}
}

static void Agent_BenchFinish (void)
{
	FILE	*f;
	int		n = bench.samples ? bench.samples : 1;
	int		fn = bench.frame_samples ? bench.frame_samples : 1;
	double	avg_frame = bench.frame_ms_sum / fn;
	double	avg_render = bench.render_ms_sum / n;
	double	avg_present = bench.present_ms_sum / n;
	qboolean gl = vid_ref && !strcmp (vid_ref->string, "gl");
	int		k;

	Cvar_Set ("agent_stats", "0");

	f = fopen (bench.path, "w");
	if (!f)
	{
		Com_Printf ("agent_bench: can't write %s\n", bench.path);
		return;
	}
	fprintf (f, "{\n");
	fprintf (f, "  \"bench\": {\n");
	fprintf (f, "    \"frames\": %d,\n", bench.samples);
	fprintf (f, "    \"frames_3d\": %d,\n", bench.frames_3d);
	fprintf (f, "    \"fps\": %.2f,\n", avg_frame > 0 ? 1000.0 / avg_frame : 0);
	fprintf (f, "    \"fps_note\": \"fps is capped by cl_maxfps (%g; vanilla default 90) in cl_main.c:CL_Frame%s; fps_uncapped = 1000/(render_ms+present_ms)\",\n",
		cl_maxfps ? cl_maxfps->value : 0,
		(gl && Cvar_VariableValue ("gl_swapinterval")) ? " and by vsync (gl_swapinterval 1)" : "");
	fprintf (f, "    \"fps_uncapped\": %.2f,\n", (avg_render + avg_present) > 0 ? 1000.0 / (avg_render + avg_present) : 0);
	fprintf (f, "    \"frame_ms\": {\"avg\": %.3f, \"min\": %.3f, \"max\": %.3f},\n", avg_frame, bench.frame_ms_min < 1e9 ? bench.frame_ms_min : 0, bench.frame_ms_max);
	fprintf (f, "    \"render_ms\": {\"avg\": %.3f, \"min\": %.3f, \"max\": %.3f, \"note\": \"%s\"},\n",
		avg_render, bench.render_ms_min < 1e9 ? bench.render_ms_min : 0, bench.render_ms_max,
		gl ? "re.BeginFrame to re.EndFrame: 3D view + 2D; CPU time to issue GL commands (the GPU finishes inside present_ms)"
		   : "re.BeginFrame to re.EndFrame: 3D view + 2D drawn into the 8-bit buffer");
	fprintf (f, "    \"present_ms\": {\"avg\": %.3f, \"note\": \"%s\"},\n", avg_present,
		gl ? "re.EndFrame: SDL_GL_SwapWindow (waits for the GPU)" : "re.EndFrame: 8-bit to ARGB conversion + SDL present");
	fprintf (f, "    \"per_frame_avg\": {\n");
	fprintf (f, "      \"visible_entities\": %.1f,\n", bench.entities / n);
	fprintf (f, "      \"dlights\": %.1f,\n", bench.dlights / n);
	fprintf (f, "      \"particles\": %.1f", bench.particles / n);
	for (k = 0; k < bench.nkeys; k++)
		fprintf (f, ",\n      \"%s\": %.1f", bench.keys[k], bench.sums[k] / n);
	fprintf (f, "\n    },\n");
	fprintf (f, "    \"per_frame_max\": {");
	for (k = 0; k < bench.nkeys; k++)
		fprintf (f, "%s\n      \"%s\": %.0f", k ? "," : "", bench.keys[k], bench.maxs[k]);
	fprintf (f, "%s},\n", bench.nkeys ? "\n    " : "");
	fprintf (f, "    \"cl_maxfps\": %g,\n", cl_maxfps ? cl_maxfps->value : 0);
	fprintf (f, "    \"gl_swapinterval\": %g\n", Cvar_VariableValue ("gl_swapinterval"));
	fprintf (f, "  },\n");
	Agent_WriteState (f);
	fprintf (f, "\n}\n");
	fclose (f);

	Com_Printf ("agent_bench: %d frames, %.1f fps (uncapped %.1f), render %.2f ms -> %s\n",
		bench.samples, avg_frame > 0 ? 1000.0 / avg_frame : 0,
		(avg_render + avg_present) > 0 ? 1000.0 / (avg_render + avg_present) : 0,
		avg_render, bench.path);
}

static void Agent_BenchFrame (void)
{
	double now = Agent_Now ();

	if (bench.last_time > 0)
	{
		double frame_ms = (now - bench.last_time) * 1000.0;
		bench.frame_ms_sum += frame_ms;
		if (frame_ms < bench.frame_ms_min) bench.frame_ms_min = frame_ms;
		if (frame_ms > bench.frame_ms_max) bench.frame_ms_max = frame_ms;
		bench.frame_samples++;
	}
	bench.last_time = now;

	bench.render_ms_sum += frame_render_ms;
	if (frame_render_ms < bench.render_ms_min) bench.render_ms_min = frame_render_ms;
	if (frame_render_ms > bench.render_ms_max) bench.render_ms_max = frame_render_ms;
	bench.present_ms_sum += frame_present_ms;
	if (frame_rendered3d)
	{
		bench.frames_3d++;
		bench.entities += cl.refdef.num_entities;
		bench.dlights += cl.refdef.num_dlights;
		bench.particles += cl.refdef.num_particles;
		Agent_AccumulateRStats ();
	}
	bench.samples++;

	if (--bench.frames_left == 0)
		Agent_BenchFinish ();
}

/*
=============================================================================
GE timing addition: a map's load by stage (agent_loadtimes)
=============================================================================
*/

static cvar_t	*agent_loadtimes;

#define MAX_LOADSTAGES	32
static struct { char name[32]; double ms; int count; } loadstages[MAX_LOADSTAGES];
static int		numloadstages;
static qboolean	loading;
static double	load_start, load_last;

static void Agent_LoadAdd (char *stage, double now)
{
	int		i;

	for (i = 0 ; i < numloadstages ; i++)
		if (!strcmp (loadstages[i].name, stage))
			break;
	if (i == numloadstages)
	{
		if (numloadstages == MAX_LOADSTAGES)
			return;
		strncpy (loadstages[i].name, stage, sizeof(loadstages[i].name) - 1);
		loadstages[i].ms = 0;
		loadstages[i].count = 0;
		numloadstages++;
	}
	loadstages[i].ms += (now - load_last) * 1000.0;
	loadstages[i].count++;
	load_last = now;
}

// GE timing addition: called at the end of each load stage; reads the clock only
void Agent_LoadStage (char *stage)
{
	double	now;

	if (!agent_loadtimes || !agent_loadtimes->value)
		return;
	now = Agent_Now ();
	// the server's start begins a load; the server's data begins one when none runs (a demo)
	if (!strcmp (stage, "sv.start") || (!loading && !strcmp (stage, "cl.serverdata")))
	{
		loading = true;
		numloadstages = 0;
		load_start = load_last = now;
	}
	if (!loading)
		return;
	Agent_LoadAdd (stage, now);
}

static void Agent_LoadFinish (void)
{
	int		i;
	double	now = Agent_Now ();

	Agent_LoadAdd ("frame.first", now);
	Com_Printf ("\n");
	for (i = 0 ; i < numloadstages ; i++)
		Com_Printf ("load: %s %.1f ms %ix\n", loadstages[i].name, loadstages[i].ms, loadstages[i].count);
	Com_Printf ("load: total %.1f ms\n", (now - load_start) * 1000.0);
	loading = false;
}

void Agent_Frame (void)
{
	int		i;

	// level-time commands are checked after every engine frame, presented or not
	if (numtimed)
		Agent_TimedFrame ();

	if (cls.framecount == last_framecount)
		return;		// no frame was presented this time around
	last_framecount = cls.framecount;

	if (loading && frame_rendered3d && Agent_InGame ())
		Agent_LoadFinish ();	// GE timing addition

	if (bench.frames_left > 0)
		Agent_BenchFrame ();

	// a capture is written by the renderer, which clears the cvar
	if (capture_state[0] && !agent_capture_path->string[0])
	{
		FILE *f = fopen (capture_state, "w");	// the frame just captured
		if (f)
		{
			fprintf (f, "{\n");
			Agent_WriteState (f);
			fprintf (f, "\n}\n");
			fclose (f);
		}
		else
			Com_Printf ("agent_capture: can't write %s\n", capture_state);
		capture_state[0] = 0;
	}
	if (agent_capture_path->string[0] && ++capture_wait > 100)
	{
		Com_Printf ("agent_capture: %s was not written (no renderer frame)\n", agent_capture_path->string);
		Cvar_Set ("agent_capture_path", "");
		capture_state[0] = 0;
	}

	// delayed commands
	for (i = 0 ; i < numpending ; )
	{
		pending_t *p = &pending[i];
		qboolean fire = false;

		if (p->frames < 0)
		{
			if (Agent_Ready () && frame_rendered3d)
				fire = (++p->settle >= (int)agent_settle->value);
		}
		else if (--p->frames <= 0)
			fire = true;

		if (fire)
		{
			Cbuf_AddText (p->text);
			Cbuf_AddText ("\n");
			pending[i] = pending[--numpending];
			continue;
		}
		i++;
	}
}

void Agent_Init (void)
{
	agent_settle = Cvar_Get ("agent_settle", "10", 0);
	agent_capture_path = Cvar_Get ("agent_capture_path", "", 0);
	agent_stats = Cvar_Get ("agent_stats", "0", 0);
	agent_rstats = Cvar_Get ("agent_rstats", "", 0);
	agent_loadtimes = Cvar_Get ("agent_loadtimes", "0", 0);	// GE timing addition

	Cmd_AddCommand ("setpos", Agent_SetPos_f);
	Cmd_AddCommand ("getpos", Agent_GetPos_f);
	Cmd_AddCommand ("agent_when_ready", Agent_WhenReady_f);
	Cmd_AddCommand ("agent_sleep", Agent_Sleep_f);
	Cmd_AddCommand ("agent_capture", Agent_Capture_f);
	Cmd_AddCommand ("agent_bench", Agent_Bench_f);
	Cmd_AddCommand ("agent_info", Agent_Info_f);
	Cmd_AddCommand ("agent_quit", Agent_Quit_f);
	Cmd_AddCommand ("agent_key", Agent_Key_f);
	Cmd_AddCommand ("agent_hud", Agent_Hud_f);
	Cmd_AddCommand ("agent_ents", Agent_Ents_f);
	Cmd_AddCommand ("agent_at", Agent_At_f);
}
