/*
XBOX_FOV.C

The console's field of view setting: the FIELD OF VIEW row of the start menu's
Settings > Game Controls (tu/interfacelibxbox/start_menu_settings_controls.cpp's
override), which the player's cameras follow (tu/blamlibxbox/director.cpp's
override). A horizontal field of view in degrees, 60 to 110 in steps of 5; 70
is the game's own (g_observer_default_field_of_view).

It changes only how this console draws its own players' views. The cameras
are the client's: nothing the game simulates or sends depends on them, so a
game shared with the PC port sees no difference.

Kept per profile, in the data folder beside the profile's other files
(profiles/<offline XUID>/field_of_view.txt: the degrees as text, replaced
atomically by port_storage_data_write), and read again whenever a
controller's sign-in changes. A guest's choice lasts while it is signed in
(the port saves nothing for guests); with nobody signed in a controller
keeps it in memory. A profile that never chose one has the console's
default, HALO3_XBOX_FOV (xbox_runtime.c, 70).
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nx.h"
#include "../../sdk/runtime/port_abi.h"
#include "../../sdk/kernel/storage.h"
#include "../../sdk/xam/xam_profile.h"

char *port_xbox_getenv(const char *name);   /* xbox_runtime.c */

#define FOV_CONTROLLERS 4
#define FOV_USERS 4
/* the values the setting offers, and the game's own */
#define FOV_MINIMUM 60
#define FOV_MAXIMUM 110
#define FOV_STEP 5
#define FOV_GAME 70

static struct
{
	int known;                   /* the entry is for the sign-in below */
	int kind;                    /* PORT_SIGNIN_* */
	unsigned long serial;        /* port_profile_user_info.serial when it was read */
	unsigned long long xuid;
	int degrees;
} chosen[FOV_CONTROLLERS];

/* the tangent scale each user's view was last given (director.cpp), for the
first person weapon's view (render_player_view.cpp, first_person_weapons.cpp) */
static float view_scale[FOV_USERS] = { 1.0f, 1.0f, 1.0f, 1.0f };

static int fov_valid(long degrees)
{
	return degrees >= FOV_MINIMUM && degrees <= FOV_MAXIMUM &&
		(degrees - FOV_MINIMUM) % FOV_STEP == 0;
}

/* to the nearest value the setting offers */
static int fov_snap(long degrees)
{
	if (degrees < FOV_MINIMUM)
		degrees = FOV_MINIMUM;
	if (degrees > FOV_MAXIMUM)
		degrees = FOV_MAXIMUM;
	degrees = FOV_MINIMUM +
		(degrees - FOV_MINIMUM + FOV_STEP / 2) / FOV_STEP * FOV_STEP;
	return (int)degrees;
}

/* the setting's values in order, from 0 (-1 past the last), and the game's own */
int port_xbox_fov_choice(long index)
{
	return index >= 0 && index <= (FOV_MAXIMUM - FOV_MINIMUM) / FOV_STEP ? FOV_MINIMUM + (int)index * FOV_STEP : -1;
}

int port_xbox_fov_game_default(void)
{
	return FOV_GAME;
}

int port_xbox_fov_console_default(void)
{
	static int value = -1;

	if (value < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_FOV");

		value = text && *text ? fov_snap(atol(text)) : FOV_GAME;
	}
	return value;
}

static void file_name(unsigned long long xuid, char name[64])
{
	snprintf(name, 64, "profiles/%08lX%08lX/field_of_view.txt", (unsigned long)(xuid >> 32),
		(unsigned long)(xuid & 0xFFFFFFFFUL));
}

static int read_choice(unsigned long long xuid)
{
	char name[64], text[16];
	unsigned int size = 0;
	unsigned int result;
	long degrees;

	file_name(xuid, name);
	result = port_storage_data_read(name, text, sizeof(text) - 1, &size);
	if (result != 0)
		return port_xbox_fov_console_default();
	text[size] = 0;
	degrees = atol(text);
	if (!fov_valid(degrees))
	{
		char line[128];

		snprintf(line, sizeof(line), "halo3-xbox: field of view: %s holds no value it can use; the default is taken\n", name);
		nx_log_quiet(line);
		return port_xbox_fov_console_default();
	}
	return (int)degrees;
}

/* the controller's entry, read again when its sign-in changed */
static int *entry(long controller)
{
	port_profile_user_info info;

	if (controller < 0 || controller >= FOV_CONTROLLERS)
		return NULL;
	port_profile_user((unsigned long)controller, &info);
	if (!chosen[controller].known || chosen[controller].kind != info.kind || chosen[controller].serial != info.serial ||
		chosen[controller].xuid != info.xuid)
	{
		chosen[controller].known = 1;
		chosen[controller].kind = info.kind;
		chosen[controller].serial = info.serial;
		chosen[controller].xuid = info.xuid;
		chosen[controller].degrees = info.kind == PORT_SIGNIN_PROFILE ? read_choice(info.xuid) :
			port_xbox_fov_console_default();
		if (info.kind != PORT_SIGNIN_NONE)
		{
			char line[128];

			snprintf(line, sizeof(line), "halo3-xbox: field of view: controller %ld (%s): %d degrees\n", controller,
				info.name, chosen[controller].degrees);
			nx_log_quiet(line);
		}
	}
	return &chosen[controller].degrees;
}

int port_xbox_fov_degrees(long controller)
{
	int *degrees = entry(controller);

	return degrees ? *degrees : port_xbox_fov_console_default();
}

int port_xbox_fov_set_degrees(long controller, long degrees)
{
	int *value = entry(controller);
	char line[160];

	if (!value)
		return port_xbox_fov_console_default();
	*value = fov_snap(degrees);
	if (chosen[controller].kind == PORT_SIGNIN_PROFILE)
	{
		char name[64], text[16];
		unsigned int result;
		int length;

		file_name(chosen[controller].xuid, name);
		length = snprintf(text, sizeof(text), "%d\n", *value);
		result = port_storage_data_write(name, text, (unsigned int)length);
		if (result == 0)
			snprintf(line, sizeof(line), "halo3-xbox: field of view: controller %ld chose %d degrees (%s)\n", controller,
				*value, name);
		else
			snprintf(line, sizeof(line), "halo3-xbox: field of view: controller %ld chose %d degrees; %s could not be "
				"written (error %u)\n", controller, *value, name, result);
	}
	else
	{
		snprintf(line, sizeof(line), "halo3-xbox: field of view: controller %ld chose %d degrees (not a profile: kept "
			"until it signs out)\n", controller, *value);
	}
	nx_log_quiet(line);
	return *value;
}

void port_xbox_fov_note_view_scale(long user, float scale)
{
	if (user >= 0 && user < FOV_USERS && view_scale[user] != scale)
	{
		char line[128];

		view_scale[user] = scale;
		/* (the tangent of the half angle against the game's own, in thousandths: the console's printf has no %f) */
		snprintf(line, sizeof(line), "halo3-xbox: field of view: user %ld's view at %ld/1000 of the game's tangent\n", user,
			(long)(scale * 1000.0f + 0.5f));
		nx_log_quiet(line);
	}
}

float port_xbox_fov_view_scale(long user)
{
	return user >= 0 && user < FOV_USERS ? view_scale[user] : 1.0f;
}
