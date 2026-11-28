/*
** cd_sdl.c -- CD audio replacement for the SDL port (macOS and Linux).
**
** Instead of a physical CD, plays <gamedir>/music/trackNN.ogg (or NN.ogg)
** through SDL2_mixer.  Built without SDL2_mixer this becomes a no-op.
*/

#include "../client/client.h"
#include "../client/cdaudio.h"

#ifdef USE_SDL_MIXER

#include <SDL.h>
#include <SDL_mixer.h>

static qboolean	initialized;
static qboolean	enabled = true;
static Mix_Music	*music;
static int		playTrack;
static qboolean	playLooping;
static qboolean	paused;
static cvar_t	*cd_volume;
static cvar_t	*cd_nocd;
static float	cdvolume = -1;

static qboolean CD_TryLoad (const char *dir, int track)
{
	char	path[MAX_OSPATH];

	Com_sprintf(path, sizeof(path), "%s/music/track%02i.ogg", dir, track);
	music = Mix_LoadMUS(path);
	if (!music)
	{
		Com_sprintf(path, sizeof(path), "%s/music/%02i.ogg", dir, track);
		music = Mix_LoadMUS(path);
	}
	if (music)
		Com_DPrintf("CD: playing %s\n", path);
	return music != NULL;
}

void CDAudio_Stop (void)
{
	if (!initialized)
		return;
	if (music)
	{
		Mix_HaltMusic();
		Mix_FreeMusic(music);
		music = NULL;
	}
	paused = false;
	playTrack = 0;
}

void CDAudio_Play (int track, qboolean looping)
{
	if (!initialized || !enabled || cd_nocd->value)
		return;

	if (track == playTrack && music && playLooping == looping)
		return;	// already playing it

	CDAudio_Stop();

	if (track < 1)
		return;

	if (!CD_TryLoad(FS_Gamedir(), track) &&
		!CD_TryLoad("./" BASEDIRNAME, track))
	{
		Com_DPrintf("CD: no music file for track %i\n", track);
		return;
	}

	if (Mix_PlayMusic(music, looping ? -1 : 1) < 0)
	{
		Com_Printf("CD: Mix_PlayMusic failed: %s\n", Mix_GetError());
		Mix_FreeMusic(music);
		music = NULL;
		return;
	}
	playTrack = track;
	playLooping = looping;
	paused = false;
	Mix_VolumeMusic((int)(cd_volume->value * MIX_MAX_VOLUME));
}

static void CD_f (void)
{
	char	*command;

	if (Cmd_Argc() < 2)
		return;

	command = Cmd_Argv(1);

	if (!Q_strcasecmp(command, "on"))
		enabled = true;
	else if (!Q_strcasecmp(command, "off"))
	{
		CDAudio_Stop();
		enabled = false;
	}
	else if (!Q_strcasecmp(command, "play"))
		CDAudio_Play(atoi(Cmd_Argv(2)), false);
	else if (!Q_strcasecmp(command, "loop"))
		CDAudio_Play(atoi(Cmd_Argv(2)), true);
	else if (!Q_strcasecmp(command, "stop"))
		CDAudio_Stop();
	else if (!Q_strcasecmp(command, "pause"))
	{
		if (music) { Mix_PauseMusic(); paused = true; }
	}
	else if (!Q_strcasecmp(command, "resume"))
	{
		if (music) { Mix_ResumeMusic(); paused = false; }
	}
	else if (!Q_strcasecmp(command, "info"))
	{
		if (music)
			Com_Printf("%s track %i\n", playLooping ? "Looping" : "Playing", playTrack);
		else
			Com_Printf("No track playing\n");
		Com_Printf("Volume is %f\n", cd_volume->value);
	}
}

void CDAudio_Update (void)
{
	if (!initialized)
		return;

	if (cd_volume->value != cdvolume)
	{
		cdvolume = cd_volume->value;
		if (cdvolume < 0) cdvolume = 0;
		if (cdvolume > 1) cdvolume = 1;
		Mix_VolumeMusic((int)(cdvolume * MIX_MAX_VOLUME));
	}

	if (cd_nocd->value && music)
		CDAudio_Stop();
}

int CDAudio_Init (void)
{
	cvar_t	*cv;

	cv = Cvar_Get ("nocdaudio", "0", CVAR_NOSET);
	if (cv->value)
		return -1;

	cd_nocd = Cvar_Get ("cd_nocd", "0", CVAR_ARCHIVE);
	cd_volume = Cvar_Get ("cd_volume", "1", CVAR_ARCHIVE);

	if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) < 0)
	{
		Com_Printf("CDAudio_Init: SDL audio init failed: %s\n", SDL_GetError());
		return -1;
	}

	Mix_Init(MIX_INIT_OGG);
	if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) < 0)
	{
		Com_Printf("CDAudio_Init: Mix_OpenAudio failed: %s\n", Mix_GetError());
		return -1;
	}

	initialized = true;
	Cmd_AddCommand ("cd", CD_f);
	Com_Printf("CD Audio Initialized (ogg music via SDL_mixer)\n");
	return 0;
}

void CDAudio_Activate (qboolean active)
{
	if (!music)
		return;
	if (active && paused)
	{
		Mix_ResumeMusic();
		paused = false;
	}
	else if (!active && !paused)
	{
		Mix_PauseMusic();
		paused = true;
	}
}

void CDAudio_Shutdown (void)
{
	if (!initialized)
		return;
	CDAudio_Stop();
	Mix_CloseAudio();
	Mix_Quit();
	initialized = false;
}

#else	// !USE_SDL_MIXER

int		CDAudio_Init (void) { return 0; }
void	CDAudio_Shutdown (void) {}
void	CDAudio_Play (int track, qboolean looping) {}
void	CDAudio_Stop (void) {}
void	CDAudio_Update (void) {}
void	CDAudio_Activate (qboolean active) {}

#endif
