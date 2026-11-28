/*
** snd_sdl.c -- SDL2 audio backend for the Quake 2 DMA mixer (SDL port, macOS and Linux)
**
** The engine mixes into a circular "DMA" buffer and asks where the
** hardware read position is.  We emulate that with an SDL audio callback
** that consumes the ring buffer and advances the read position.
*/

#include "../client/client.h"
#include "../client/snd_loc.h"

#include <SDL.h>

static SDL_AudioDeviceID	audio_dev;
static int					snd_inited;
static int					dma_pos;		// in bytes
static int					dma_size;		// in bytes

static void SNDDMA_Callback (void *userdata, Uint8 *stream, int len)
{
	int		chunk;

	if (!snd_inited || !dma.buffer)
	{
		memset(stream, 0, len);
		return;
	}

	while (len > 0)
	{
		chunk = dma_size - dma_pos;
		if (chunk > len)
			chunk = len;
		memcpy(stream, dma.buffer + dma_pos, chunk);
		dma_pos += chunk;
		if (dma_pos >= dma_size)
			dma_pos = 0;
		stream += chunk;
		len -= chunk;
	}
}

qboolean SNDDMA_Init (void)
{
	SDL_AudioSpec	desired, obtained;
	cvar_t			*sndbits, *sndspeed, *sndchannels;
	int				speed, samples;

	if (snd_inited)
		return true;

	if (!SDL_WasInit(SDL_INIT_AUDIO))
	{
		if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0)
		{
			Com_Printf("SDL audio init failed: %s\n", SDL_GetError());
			return false;
		}
	}

	sndbits = Cvar_Get("sndbits", "16", CVAR_ARCHIVE);
	sndspeed = Cvar_Get("sndspeed", "0", CVAR_ARCHIVE);
	sndchannels = Cvar_Get("sndchannels", "2", CVAR_ARCHIVE);

	speed = (int)sndspeed->value;
	if (!speed)
	{
		if (s_khz->value >= 44)
			speed = 44100;
		else if (s_khz->value >= 22)
			speed = 22050;
		else
			speed = 11025;
	}

	memset(&desired, 0, sizeof(desired));
	desired.freq = speed;
	desired.format = (sndbits->value == 8) ? AUDIO_U8 : AUDIO_S16SYS;
	desired.channels = (sndchannels->value == 1) ? 1 : 2;
	desired.samples = (speed >= 44100) ? 1024 : (speed >= 22050 ? 512 : 256);
	desired.callback = SNDDMA_Callback;

	audio_dev = SDL_OpenAudioDevice(NULL, 0, &desired, &obtained,
		SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
	if (!audio_dev)
	{
		Com_Printf("SDL_OpenAudioDevice failed: %s\n", SDL_GetError());
		return false;
	}

	if (obtained.format != AUDIO_U8 && obtained.format != AUDIO_S16SYS)
	{
		Com_Printf("SDL audio: unsupported sample format 0x%x\n", obtained.format);
		SDL_CloseAudioDevice(audio_dev);
		audio_dev = 0;
		return false;
	}

	dma.samplebits = (obtained.format == AUDIO_U8) ? 8 : 16;
	dma.speed = obtained.freq;
	dma.channels = obtained.channels;

	// ring buffer of about half a second, rounded to a power of two
	samples = 1;
	while (samples < (dma.speed * dma.channels) / 2)
		samples <<= 1;
	dma.samples = samples;
	dma.submission_chunk = 1;
	dma.samplepos = 0;

	dma_size = dma.samples * (dma.samplebits / 8);
	dma.buffer = calloc(1, dma_size);
	if (!dma.buffer)
	{
		SDL_CloseAudioDevice(audio_dev);
		audio_dev = 0;
		return false;
	}
	if (dma.samplebits == 8)
		memset(dma.buffer, 0x80, dma_size);
	dma_pos = 0;

	snd_inited = 1;
	SDL_PauseAudioDevice(audio_dev, 0);

	Com_Printf("SDL audio: %d Hz, %d bit, %d channel(s)\n",
		dma.speed, dma.samplebits, dma.channels);
	return true;
}

int SNDDMA_GetDMAPos (void)
{
	if (!snd_inited)
		return 0;

	SDL_LockAudioDevice(audio_dev);
	dma.samplepos = dma_pos / (dma.samplebits / 8);
	SDL_UnlockAudioDevice(audio_dev);

	return dma.samplepos;
}

void SNDDMA_Shutdown (void)
{
	if (!snd_inited)
		return;

	snd_inited = 0;
	SDL_CloseAudioDevice(audio_dev);
	audio_dev = 0;
	free(dma.buffer);
	dma.buffer = NULL;
	dma_pos = dma_size = 0;
}

/*
** The mixer writes directly into dma.buffer; hold the device lock while it
** does so the callback never sees a half-written region.
*/
void SNDDMA_BeginPainting (void)
{
	if (snd_inited)
		SDL_LockAudioDevice(audio_dev);
}

void SNDDMA_Submit (void)
{
	if (snd_inited)
		SDL_UnlockAudioDevice(audio_dev);
}
