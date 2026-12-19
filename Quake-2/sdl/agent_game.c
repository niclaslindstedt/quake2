/*
** agent_game.c -- read-only view of the game module's edicts for the agent
** commands "agent_ents" and "agent_at" (sdl/agent.c).
** NOT part of id's Quake 2; a debugging aid for scripted runs.
**
** The server only knows the public head of edict_t (game/game.h).  This file
** is compiled with the game's own g_local.h, so it sees the whole struct the
** unmodified game module was built with (same source tree, same compiler
** flags), and reads the edicts the game handed the server (ge->edicts,
** ge->edict_size).  The level time is read from the game module's exported
** global "level" (dlsym through Sys_GameSymbol in sys_sdl.c).  Nothing here
** writes game state.
**
** Engine headers can't be mixed with g_local.h, so the few engine calls used
** are declared by hand below.
*/

#ifdef AGENT_IN_GAME
/*
** Built into a game module other than baseq2's (the mission packs: Makefile.sdl
** compiles this file once more with -DAGENT_IN_GAME -I<pack>), so the edicts are
** read with that module's own g_local.h.  The engine finds these two functions
** with Sys_GameSymbol and prefers them to its own (sdl/agent.c).
*/
#include "g_local.h"
#define Agent_Game_LevelTime	Agent_Module_LevelTime
#define Agent_Game_WriteEnts	Agent_Module_WriteEnts
#define Com_Printf				gi.dprintf
#define Sys_GameSymbol(name)	((void *)&level)
#else
#include "../game/g_local.h"
#endif

#include <stdio.h>
#include <string.h>

#ifndef AGENT_IN_GAME
void	Com_Printf (char *fmt, ...);
void	*Sys_GameSymbol (const char *name);		// sys_sdl.c
#endif

/* the game's level time in seconds, or -1 when no game module is loaded */
float Agent_Game_LevelTime (void)
{
	level_locals_t	*lv = Sys_GameSymbol ("level");

	return lv ? lv->time : -1;
}

static void Agent_Game_String (FILE *f, const char *s)
{
	if (!s)
	{
		fputs ("null", f);
		return;
	}
	fputc ('"', f);
	for ( ; *s ; s++)
	{
		unsigned char c = *s & 0x7f;
		if (c == '"' || c == '\\') fprintf (f, "\\%c", c);
		else if (c == '\n') fputs ("\\n", f);
		else if (c < 32) fprintf (f, "\\u%04x", c);
		else fputc (c, f);
	}
	fputc ('"', f);
}

static void Agent_Game_Vec (FILE *f, const char *name, const vec3_t v)
{
	// %.9g round-trips a float exactly
	fprintf (f, ",\"%s\":[%.9g,%.9g,%.9g]", name, v[0], v[1], v[2]);
}

static int Agent_Game_Num (edict_t *base, edict_t *e, int num_edicts)
{
	int n;

	if (!e)
		return -1;
	n = (int)(e - base);
	return (n >= 0 && n < num_edicts) ? n : -1;
}

/* sizeof(edict_t) in the game this file was built with */
int Agent_Game_EdictSize (void)
{
	return (int)sizeof(edict_t);
}

/*
** Writes the JSON document; returns the number of entities written, or -1 if
** the edict layout doesn't match this build of the game.
*/
int Agent_Game_WriteEnts (FILE *f, void *edicts, int edict_size, int num_edicts,
	const char *map, float skill, const char *prefix)
{
	edict_t	*base = edicts;
	int		i, count = 0, plen = prefix ? (int)strlen (prefix) : 0;

	if (edict_size != (int)sizeof(edict_t))
	{
		Com_Printf ("agent_ents: game edict size %i != %i in this build; rebuild with make\n",
			edict_size, (int)sizeof(edict_t));
		return -1;
	}

	fputs ("{\"map\":", f);
	Agent_Game_String (f, map);
	fprintf (f, ",\"skill\":%g,\"time\":%.9g,\"source\":\"game\",\"entities\":[", skill, Agent_Game_LevelTime ());
	for (i = 0 ; i < num_edicts ; i++)
	{
		edict_t	*e = &base[i];

		if (!e->inuse)
			continue;
		if (plen && (!e->classname || strncmp (e->classname, prefix, plen)))
			continue;
		fprintf (f, "%s\n{\"num\":%i,\"classname\":", count ? "," : "", i);
		Agent_Game_String (f, e->classname);
		fputs (",\"targetname\":", f);
		Agent_Game_String (f, e->targetname);
		fputs (",\"target\":", f);
		Agent_Game_String (f, e->target);
		fputs (",\"model\":", f);
		Agent_Game_String (f, e->model);
		Agent_Game_Vec (f, "origin", e->s.origin);
		Agent_Game_Vec (f, "angles", e->s.angles);
		Agent_Game_Vec (f, "mins", e->mins);
		Agent_Game_Vec (f, "maxs", e->maxs);
		Agent_Game_Vec (f, "velocity", e->velocity);
		fprintf (f, ",\"health\":%i,\"max_health\":%i,\"takedamage\":%i,\"deadflag\":%i"
			",\"movetype\":%i,\"solid\":%i,\"flags\":%i,\"onground\":%s,\"groundentity\":%i"
			",\"waterlevel\":%i,\"frame\":%i,\"nextthink\":%.9g,\"enemy\":%i,\"spawnflags\":%i}",
			e->health, e->max_health, e->takedamage, e->deadflag,
			(int)e->movetype, (int)e->solid, e->flags, e->groundentity ? "true" : "false",
			Agent_Game_Num (base, e->groundentity, num_edicts),
			e->waterlevel, e->s.frame, e->nextthink,
			Agent_Game_Num (base, e->enemy, num_edicts), e->spawnflags);
		count++;
	}
	fputs ("\n]}\n", f);
	return count;
}
