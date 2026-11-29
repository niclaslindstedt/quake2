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
