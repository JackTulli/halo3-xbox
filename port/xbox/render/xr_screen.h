/*
XR_SCREEN.H

(build 110) The game's second camera, for a screen in the scene: Lord Hood and Truth on the big one of Crow's Nest's
briefing, the monitors beside it. The Xbox 360 drew that camera's view into a texture of its own before the player's view.
Here it is drawn into a corner of the frame buffer before anything else of the frame, copied from there into a picture in the
texture cache, and the frame is cleared again; the screens' materials (render_mesh.cpp: a map the game fills itself, the
camera's) then take the picture. No fog, no shadows and no lamps in it. Included by xr_game.c.

HALO3_XBOX_SCREENS=0: none (the screens are dim and plain, as before).
*/

/* the picture's sides (none of them a power of two: a linear texture, which the GPU can draw into) */
/* (64 MB: 243 KB, where the 128 MB console's 448 by 336 are 588) */
#define SCREEN_WIDTH 288UL
#define SCREEN_HEIGHT 216UL

static struct
{
	struct xr_texture *picture;
	int drawing, ready;
	unsigned long begun, refused;   /* frames */
} screen_camera;

/* the screens glow in one light, the picture times this (128 is one; by level: xr_grade.h) */
static unsigned char screen_tint[3] = { 90, 160, 240 };
static int screen_dark;         /* nothing behind the people on it (the laptop in Halo's cutscenes) */

/* its view begins; 0: there is none to be drawn */
int xr_game_screen_begin(void)
{
	static int enabled = -1;
	const unsigned long frame = xr_frame_count();

	if (enabled < 0)
	{
		const char *text = port_xbox_getenv("HALO3_XBOX_SCREENS");

		enabled = !(text && text[0] == '0');
	}
	if (!enabled || !xr_in_frame() || xr_scissor_empty())
		return 0;
	if (!screen_camera.picture)
	{
		if (screen_camera.refused && frame - screen_camera.refused < 300)
			return 0;
		/* (one that may go, in the cache of what is in view: the texture cache proper has 512 KB on a campaign level, for
		the text and the player's display. Drawn into or with, it stays that frame) */
		screen_camera.picture = xr_texture_create_evictable(SCREEN_WIDTH, SCREEN_HEIGHT, 1, XR_FORMAT_A8R8G8B8, &screen_camera.picture);
		if (!screen_camera.picture)
		{
			screen_camera.refused = frame ? frame : 1;
			xr_log("screens: no room for the second camera's picture (%lu KB)", SCREEN_WIDTH * SCREEN_HEIGHT * 4 / 1024);
			return 0;
		}
		xr_log("screens: the second camera's picture, %lu by %lu", SCREEN_WIDTH, SCREEN_HEIGHT);
	}
	xr_texture_touch(screen_camera.picture);
	screen_camera.drawing = 1;
	screen_camera.begun = frame;
	xr_set_viewport(0, 0, (long)SCREEN_WIDTH, (long)SCREEN_HEIGHT, 0.0f, 1.0f);
	xr_set_scissor(0, 0, (long)SCREEN_WIDTH, (long)SCREEN_HEIGHT);
	return 1;
}

void xr_game_screen_end(void)
{
	struct xr_texture frame;
	struct xr_2d_state state;
	unsigned long width, height, pitch;

	if (!screen_camera.drawing)
		return;
	screen_camera.drawing = 0;
	xr_screen_size(&width, &height, &pitch);
	xr_texture_over(&frame, nx_gpu_back_buffer(), width, height, pitch);
	xr_state_render_target(screen_camera.picture->physical, SCREEN_WIDTH, SCREEN_HEIGHT, screen_camera.picture->pitch);
	xr_2d_state_default(&state);
	state.texture = &frame;
	state.blend = XR_BLEND_OPAQUE;
	state.combine = XR_COMBINE_MODULATE;
	state.filter = XR_FILTER_POINT;
	if (screen_dark)
	{
		/* (the laptop shows light and dark in one colour: the three channels' shares of it, doubled) */
		static const float shares[3] = { 0.36f, 0.52f, 0.16f };
		float colors[3][3];
		int part, channel;

		for (part = 0; part < 3; part++)
			for (channel = 0; channel < 3; channel++)
				colors[part][channel] = shares[part] * (float)screen_tint[channel] / 255.0f;
		xr_state_combine(XR_COMBINE_THREE_CHANNEL, 1);
		xr_state_combine_channels(colors);
		state.combine = XR_COMBINE_AS_SET;
	}
	xr_2d_rectangle(&state, 0.0f, 0.0f, (float)SCREEN_WIDTH, (float)SCREEN_HEIGHT, 0.0f, 0.0f, (float)SCREEN_WIDTH / (float)width,
		(float)SCREEN_HEIGHT / (float)height, 0xFF000000UL | (unsigned long)screen_tint[0] << 16 | (unsigned long)screen_tint[1] << 8 | screen_tint[2]);
	/* (once more on top: twice as bright at most) */
	state.blend = XR_BLEND_ADDITIVE;
	if (!screen_dark)
		xr_2d_rectangle(&state, 0.0f, 0.0f, (float)SCREEN_WIDTH, (float)SCREEN_HEIGHT, 0.0f, 0.0f, (float)SCREEN_WIDTH / (float)width,
			(float)SCREEN_HEIGHT / (float)height, 0xFF000000UL | (unsigned long)screen_tint[0] << 16 | (unsigned long)screen_tint[1] << 8 | screen_tint[2]);
	xr_state_render_target(0, 0, 0, 0);
	xr_texture_touch(screen_camera.picture);
	xr_reset_scissor();
	xr_set_viewport(0, 0, (long)width, (long)height, 0.0f, 1.0f);
	xr_clear(XR_CLEAR_COLOR | XR_CLEAR_DEPTH | XR_CLEAR_STENCIL, 0xFF000000UL, 1.0f, 0);
	screen_camera.ready = 1;
}

/* whether the screens have a picture; one that has not been drawn for some seconds gives its memory back */
int xr_game_screen_ready(void)
{
	return screen_camera.ready && screen_camera.picture != NULL && xr_frame_count() - screen_camera.begun < 3;
}

static void screen_frame_begin(void)
{
	if (screen_camera.picture && xr_frame_count() - screen_camera.begun > 200)
	{
		xr_fence_wait(xr_fence_after_draws());
		xr_texture_destroy(screen_camera.picture);
		screen_camera.picture = NULL;
		screen_camera.ready = 0;
	}
}
