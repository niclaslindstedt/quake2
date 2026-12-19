/*
** agent_sv.c -- server half of the agent "setpos" command (sdl/agent.c).
** NOT part of id's Quake 2; a debugging aid for scripted runs.
*/

#include "../server/server.h"

/*
** Moves the local player's entity on the local server.  Only public game
** API fields are touched (edict_t.s, gclient_t.ps), so it works with the
** unmodified game module.  The game's private ent->velocity is not reset;
** like g_misc.c:teleporter_touch we set PMF_TIME_TELEPORT so the player is
** held in place briefly.  delta_angles is zeroed so the client's command
** angles become the view angles (the caller sets cl.viewangles).
*/
qboolean Agent_SV_SetPos (vec3_t pos, vec3_t angles)
{
	client_t	*cl;
	edict_t		*ent;
	int			i;

	if (sv.state != ss_game || !svs.clients)
	{
		Com_Printf("setpos: no local game running\n");
		return false;
	}
	cl = &svs.clients[0];
	ent = cl->edict;
	if (cl->state != cs_spawned || !ent || !ent->client)
	{
		Com_Printf("setpos: player not spawned\n");
		return false;
	}

	VectorCopy(pos, ent->s.origin);
	VectorCopy(pos, ent->s.old_origin);
	ent->s.angles[PITCH] = 0;
	ent->s.angles[YAW] = angles[YAW];
	ent->s.angles[ROLL] = 0;

	for (i = 0; i < 3; i++)
	{
		ent->client->ps.pmove.origin[i] = (short)(pos[i] * 8);
		ent->client->ps.pmove.velocity[i] = 0;
		ent->client->ps.pmove.delta_angles[i] = 0;
		ent->client->ps.viewangles[i] = angles[i];
	}
	ent->client->ps.pmove.pm_time = 160 >> 3;
	ent->client->ps.pmove.pm_flags |= PMF_TIME_TELEPORT;

	SV_LinkEdict(ent);
	return true;
}

/* origin of the local player's entity, if we are running the server */
qboolean Agent_SV_GetPos (vec3_t pos)
{
	edict_t	*ent;

	if (sv.state != ss_game || !svs.clients || svs.clients[0].state != cs_spawned)
		return false;
	ent = svs.clients[0].edict;
	if (!ent)
		return false;
	VectorCopy (ent->s.origin, pos);
	return true;
}

/*
** The game's edicts as the game handed them to the server (agent_ents,
** sdl/agent_game.c reads them).  False while no level is running.
*/
qboolean Agent_SV_GameEdicts (void **edicts, int *edict_size, int *num_edicts, const char **map)
{
	if (sv.state != ss_game || !ge || !ge->edicts)
		return false;
	*edicts = ge->edicts;
	*edict_size = ge->edict_size;
	*num_edicts = ge->num_edicts;
	*map = sv.name;
	return true;
}

/*
** The level time for a game library that doesn't export "level": the game's
** level.framenum is the server's frame count plus the two frames
** SV_SpawnServer runs while the map loads (sv_init.c), 0.1 s each.
*/
float Agent_SV_LevelTime (void)
{
	return (sv.framenum + 2) * 0.1f;
}

/*
** agent_ents for a game module without the agent code (a mod's own game
** library, built from another tree): only what the server shares with any
** game (game/game.h: edict_t's head up to "owner", gclient_t's player_state_t,
** the client slots, a brush model's "*N" configstring).  The rest of edict_t
** is the mod's own layout, so the fields only it holds are null: other models,
** classname (except
** clients: "player", as every game names them in p_client.c:PutClientInServer),
** targetname, target, health and max_health of other entities, takedamage,
** deadflag, movetype, flags, waterlevel, nextthink, enemy, spawnflags, and
** onground/groundentity/velocity of other entities.  "source" is "engine".
** A prefix filter can only match "player".  Returns the number written.
*/
int Agent_SV_WriteSharedEnts (FILE *f, float time, float skill, const char *prefix)
{
	int		i, count = 0, plen = prefix ? (int)strlen (prefix) : 0;

	fputs ("{\"map\":\"", f);
	fputs (sv.name, f);
	fprintf (f, "\",\"skill\":%g,\"time\":%.9g,\"source\":\"engine\",\"entities\":[", skill, time);
	for (i = 0 ; i < ge->num_edicts ; i++)
	{
		edict_t		*e = EDICT_NUM(i);
		gclient_t	*cl = (i >= 1 && i <= maxclients->value) ? e->client : NULL;
		const char	*model = NULL;

		if (!e->inuse)
			continue;
		if (plen && (!cl || strncmp ("player", prefix, plen)))
			continue;
		// a brush model's "*N" is the game's own model key; other model strings are the game's alone
		if (e->s.modelindex > 1 && e->s.modelindex < MAX_MODELS && sv.configstrings[CS_MODELS + e->s.modelindex][0] == '*')
			model = sv.configstrings[CS_MODELS + e->s.modelindex];
		fprintf (f, "%s\n{\"num\":%i,\"classname\":%s,\"targetname\":null,\"target\":null,\"model\":%s%s%s"
			",\"origin\":[%.9g,%.9g,%.9g],\"angles\":[%.9g,%.9g,%.9g],\"mins\":[%.9g,%.9g,%.9g],\"maxs\":[%.9g,%.9g,%.9g]",
			count ? "," : "", i, cl ? "\"player\"" : "null", model ? "\"" : "", model ? model : "null", model ? "\"" : "",
			e->s.origin[0], e->s.origin[1], e->s.origin[2], e->s.angles[0], e->s.angles[1], e->s.angles[2],
			e->mins[0], e->mins[1], e->mins[2], e->maxs[0], e->maxs[1], e->maxs[2]);
		if (cl)
			fprintf (f, ",\"velocity\":[%.9g,%.9g,%.9g],\"health\":%i",
				cl->ps.pmove.velocity[0] * 0.125f, cl->ps.pmove.velocity[1] * 0.125f,
				cl->ps.pmove.velocity[2] * 0.125f, cl->ps.stats[STAT_HEALTH]);
		else
			fputs (",\"velocity\":null,\"health\":null", f);
		fprintf (f, ",\"max_health\":null,\"takedamage\":null,\"deadflag\":null,\"movetype\":null,\"solid\":%i"
			",\"flags\":null,\"onground\":%s,\"groundentity\":null,\"waterlevel\":null,\"frame\":%i"
			",\"nextthink\":null,\"enemy\":null,\"spawnflags\":null}",
			(int)e->solid, cl ? ((cl->ps.pmove.pm_flags & PMF_ON_GROUND) ? "true" : "false") : "null",
			e->s.frame);
		count++;
	}
	fputs ("\n]}\n", f);
	return count;
}
