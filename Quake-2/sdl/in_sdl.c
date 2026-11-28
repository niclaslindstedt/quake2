/*
** in_sdl.c -- SDL2 keyboard and mouse for the SDL port (macOS and Linux).
**
** Linked into both ref_gl and ref_soft.  Provides the KBD_* and RW_IN_*
** entry points that sdl/vid_so.c looks up with dlsym().  The renderer
** that owns the window publishes it in sdl_window.
*/

#include "../client/ref.h"
#include "../client/keys.h"
#include "../linux/rw_linux.h"
#include "sdl_ref.h"

extern refimport_t ri;

SDL_Window	*sdl_window;

/*****************************************************************************/
/* KEYBOARD                                                                  */
/*****************************************************************************/

static Key_Event_fp_t	Key_Event_fp;

static int MapKey (const SDL_Keysym *ks)
{
	SDL_Keycode	key = ks->sym;

	// the key below Esc is always the console key, whatever the layout
	if (ks->scancode == SDL_SCANCODE_GRAVE)
		return '`';

	switch (ks->scancode)
	{
	case SDL_SCANCODE_KP_7:			return K_KP_HOME;
	case SDL_SCANCODE_KP_8:			return K_KP_UPARROW;
	case SDL_SCANCODE_KP_9:			return K_KP_PGUP;
	case SDL_SCANCODE_KP_4:			return K_KP_LEFTARROW;
	case SDL_SCANCODE_KP_5:			return K_KP_5;
	case SDL_SCANCODE_KP_6:			return K_KP_RIGHTARROW;
	case SDL_SCANCODE_KP_1:			return K_KP_END;
	case SDL_SCANCODE_KP_2:			return K_KP_DOWNARROW;
	case SDL_SCANCODE_KP_3:			return K_KP_PGDN;
	case SDL_SCANCODE_KP_0:			return K_KP_INS;
	case SDL_SCANCODE_KP_PERIOD:	return K_KP_DEL;
	case SDL_SCANCODE_KP_ENTER:		return K_KP_ENTER;
	case SDL_SCANCODE_KP_DIVIDE:	return K_KP_SLASH;
	case SDL_SCANCODE_KP_MINUS:		return K_KP_MINUS;
	case SDL_SCANCODE_KP_PLUS:		return K_KP_PLUS;
	case SDL_SCANCODE_KP_MULTIPLY:	return '*';
	case SDL_SCANCODE_KP_EQUALS:	return '=';
	default:						break;
	}

	switch (key)
	{
	case SDLK_RETURN:		return K_ENTER;
	case SDLK_ESCAPE:		return K_ESCAPE;
	case SDLK_TAB:			return K_TAB;
	case SDLK_BACKSPACE:	return K_BACKSPACE;
	case SDLK_SPACE:		return K_SPACE;
	case SDLK_UP:			return K_UPARROW;
	case SDLK_DOWN:			return K_DOWNARROW;
	case SDLK_LEFT:			return K_LEFTARROW;
	case SDLK_RIGHT:		return K_RIGHTARROW;
	case SDLK_LALT:
	case SDLK_RALT:			return K_ALT;
	case SDLK_LCTRL:
	case SDLK_RCTRL:		return K_CTRL;
	case SDLK_LSHIFT:
	case SDLK_RSHIFT:		return K_SHIFT;
	case SDLK_F1:			return K_F1;
	case SDLK_F2:			return K_F2;
	case SDLK_F3:			return K_F3;
	case SDLK_F4:			return K_F4;
	case SDLK_F5:			return K_F5;
	case SDLK_F6:			return K_F6;
	case SDLK_F7:			return K_F7;
	case SDLK_F8:			return K_F8;
	case SDLK_F9:			return K_F9;
	case SDLK_F10:			return K_F10;
	case SDLK_F11:			return K_F11;
	case SDLK_F12:			return K_F12;
	case SDLK_INSERT:		return K_INS;
	case SDLK_DELETE:		return K_DEL;
	case SDLK_PAGEDOWN:		return K_PGDN;
	case SDLK_PAGEUP:		return K_PGUP;
	case SDLK_HOME:			return K_HOME;
	case SDLK_END:			return K_END;
	case SDLK_PAUSE:		return K_PAUSE;
	default:				break;
	}

	// printable ASCII (SDL keycodes are already lower case)
	if (key > 32 && key < 127)
		return key;

	return 0;
}

static void HandleMouseButton (int button, qboolean down)
{
	int key;

	switch (button)
	{
	case SDL_BUTTON_LEFT:	key = K_MOUSE1; break;
	case SDL_BUTTON_RIGHT:	key = K_MOUSE2; break;
	case SDL_BUTTON_MIDDLE:	key = K_MOUSE3; break;
	case SDL_BUTTON_X1:		key = K_AUX1; break;
	case SDL_BUTTON_X2:		key = K_AUX2; break;
	default:				return;
	}
	Key_Event_fp(key, down);
}

/*****************************************************************************/
/* MOUSE                                                                     */
/*****************************************************************************/

static qboolean	mouse_avail;
static qboolean	mouse_active;
static int		mx, my;
static int		old_mouse_x, old_mouse_y;

static cvar_t	*m_filter;
static cvar_t	*in_mouse;
static cvar_t	*freelook;
static cvar_t	*lookstrafe;
static cvar_t	*sensitivity;
static cvar_t	*m_pitch;
static cvar_t	*m_yaw;
static cvar_t	*m_forward;
static cvar_t	*m_side;

static qboolean	mlooking;

static in_state_t	*in_state;

static void Force_CenterView_f (void)
{
	in_state->viewangles[PITCH] = 0;
}

static void RW_IN_MLookDown (void)
{
	mlooking = true;
}

static void RW_IN_MLookUp (void)
{
	mlooking = false;
	in_state->IN_CenterView_fp ();
}

void RW_IN_Init (in_state_t *in_state_p)
{
	in_state = in_state_p;

	m_filter = ri.Cvar_Get ("m_filter", "0", 0);
	in_mouse = ri.Cvar_Get ("in_mouse", "1", CVAR_ARCHIVE);
	freelook = ri.Cvar_Get ("freelook", "1", CVAR_ARCHIVE);
	lookstrafe = ri.Cvar_Get ("lookstrafe", "0", 0);
	sensitivity = ri.Cvar_Get ("sensitivity", "3", 0);
	m_pitch = ri.Cvar_Get ("m_pitch", "0.022", 0);
	m_yaw = ri.Cvar_Get ("m_yaw", "0.022", 0);
	m_forward = ri.Cvar_Get ("m_forward", "1", 0);
	m_side = ri.Cvar_Get ("m_side", "0.8", 0);

	ri.Cmd_AddCommand ("+mlook", RW_IN_MLookDown);
	ri.Cmd_AddCommand ("-mlook", RW_IN_MLookUp);
	ri.Cmd_AddCommand ("force_centerview", Force_CenterView_f);

	mx = my = 0;
	mouse_avail = true;
}

void RW_IN_Shutdown (void)
{
	if (mouse_avail)
	{
		ri.Cmd_RemoveCommand ("+mlook");
		ri.Cmd_RemoveCommand ("-mlook");
		ri.Cmd_RemoveCommand ("force_centerview");
	}
	if (mouse_active)
		SDL_SetRelativeMouseMode(SDL_FALSE);
	mouse_active = false;
	mouse_avail = false;
}

void RW_IN_Commands (void)
{
	// buttons are delivered as key events from KBD_Update
}

void RW_IN_Move (usercmd_t *cmd)
{
	float	mouse_x, mouse_y;

	if (!mouse_avail || !mouse_active)
	{
		mx = my = 0;
		return;
	}

	if (m_filter->value)
	{
		mouse_x = (mx + old_mouse_x) * 0.5f;
		mouse_y = (my + old_mouse_y) * 0.5f;
	}
	else
	{
		mouse_x = mx;
		mouse_y = my;
	}

	old_mouse_x = mx;
	old_mouse_y = my;
	mx = my = 0;

	if (!mouse_x && !mouse_y)
		return;

	mouse_x *= sensitivity->value;
	mouse_y *= sensitivity->value;

	// add mouse X/Y movement to cmd
	if ( (*in_state->in_strafe_state & 1) || (lookstrafe->value && mlooking) )
		cmd->sidemove += m_side->value * mouse_x;
	else
		in_state->viewangles[YAW] -= m_yaw->value * mouse_x;

	if ( (mlooking || freelook->value) && !(*in_state->in_strafe_state & 1) )
		in_state->viewangles[PITCH] += m_pitch->value * mouse_y;
	else
		cmd->forwardmove -= m_forward->value * mouse_y;
}

void RW_IN_Frame (void)
{
}

/*
** Called every frame from the client with whether the mouse should be
** captured (playing) or free (menu / console in a window).
*/
void RW_IN_Activate (qboolean active)
{
	if (!mouse_avail || !sdl_window)
		return;

	if (!in_mouse->value)
		active = false;

	if (!(SDL_GetWindowFlags(sdl_window) & SDL_WINDOW_INPUT_FOCUS))
		active = false;

	if (active == mouse_active)
		return;

	mouse_active = active;
	SDL_SetRelativeMouseMode(active ? SDL_TRUE : SDL_FALSE);
	mx = my = 0;
}

/*****************************************************************************/

void KBD_Init (Key_Event_fp_t fp)
{
	Key_Event_fp = fp;
}

void KBD_Update (void)
{
	SDL_Event	ev;
	int			key;

	if (!Key_Event_fp)
		return;

	while (SDL_PollEvent(&ev))
	{
		switch (ev.type)
		{
		case SDL_KEYDOWN:
		case SDL_KEYUP:
			// Cmd-Q quits, Cmd-Enter / Alt-Enter toggles fullscreen
			if (ev.type == SDL_KEYDOWN && (ev.key.keysym.mod & KMOD_GUI) &&
				ev.key.keysym.sym == SDLK_q)
			{
				ri.Cmd_ExecuteText(EXEC_APPEND, "quit\n");
				break;
			}
			if (ev.type == SDL_KEYDOWN && !ev.key.repeat &&
				(ev.key.keysym.mod & (KMOD_GUI | KMOD_ALT)) &&
				ev.key.keysym.sym == SDLK_RETURN)
			{
				cvar_t *fs = ri.Cvar_Get("vid_fullscreen", "0", CVAR_ARCHIVE);
				ri.Cvar_SetValue("vid_fullscreen", !fs->value);
				break;
			}
			if (ev.key.keysym.mod & KMOD_GUI)
				break;	// leave Cmd-shortcuts to the OS
			key = MapKey(&ev.key.keysym);
			if (key)
				Key_Event_fp(key, ev.type == SDL_KEYDOWN);
			break;

		case SDL_MOUSEMOTION:
			if (mouse_active)
			{
				mx += ev.motion.xrel;
				my += ev.motion.yrel;
			}
			break;

		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
			HandleMouseButton(ev.button.button, ev.type == SDL_MOUSEBUTTONDOWN);
			break;

		case SDL_MOUSEWHEEL:
			if (ev.wheel.y > 0)
			{
				Key_Event_fp(K_MWHEELUP, true);
				Key_Event_fp(K_MWHEELUP, false);
			}
			else if (ev.wheel.y < 0)
			{
				Key_Event_fp(K_MWHEELDOWN, true);
				Key_Event_fp(K_MWHEELDOWN, false);
			}
			break;

		case SDL_WINDOWEVENT:
			if (ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST && mouse_active)
			{
				mouse_active = false;
				SDL_SetRelativeMouseMode(SDL_FALSE);
			}
			break;

		case SDL_QUIT:
			ri.Cmd_ExecuteText(EXEC_APPEND, "quit\n");
			break;
		}
	}
}

void KBD_Close (void)
{
	Key_Event_fp = NULL;
}
