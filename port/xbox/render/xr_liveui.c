/*
XR_LIVEUI.C

Draws the keyboard of the console's SlopBox Live screen (port/xbox/src/
nx_liveui.c) over the game's frame: a gamertag's, or a text's the game asks
for. The screen's other pages are the game's own menus
(port/xbox/override/extra/guide_menu.cpp); they have no keyboard, so this one
is drawn to look like their dialogs: the band across the picture, their
colours and lettering. xr_game_frame_end calls xr_liveui_draw last thing
before the frame goes to the display. The frame counter's lines are lettered
here too (xr_liveui_print).

The lettering and the buttons' pictures are the game's own fonts, out of the
glyph cache its text is drawn from (xbox_game_glyph), so the screen keeps no
font of its own. Every size is in lines of a 480-line picture, scaled to the
frame buffer; the keys stay 4:3 and centred on a wide one.
*/

#include <string.h>
#include <stdio.h>

#include "xr_internal.h"
#include "../src/nx_liveui.h"

#include "xr_game_glyph.h"

void xr_liveui_draw(void);

/* (e_font_id, include/text/font_id_types.h: Conduit at 18 and 23 pixels) */
enum { BODY = 6, TITLE = 4 };
#define CAP_HEIGHT 15.0f     /* the body face's capitals */
#define BUTTON_GLYPHS 0xE100UL   /* A, B, X, Y (user_interface_text_character_types.h) */
#define START_GLYPH 0xE10CUL
#define LEFT_TRIGGER_GLYPH 0xE106UL
#define GLYPH_BATCH 64
#define LINE_CHARS 120

/* the keyboard, in lines of a 480-line picture */
#define WIDTH 520.0f
#define TOP 72.0f
#define HEIGHT 322.0f
#define KEYS 142.0f
#define KEY_ROW 34.0f

/* colours, 0xAARRGGBB: the game's menus' */
#define C_SHADE 0x80000000UL
#define C_BAND 0xE00B1420UL
#define C_LINE 0x60698CBCUL
#define C_KEY 0x80000000UL
#define C_BAR 0xFFE38B4FUL
#define C_TITLE 0xFFD1DAEFUL
#define C_TEXT 0xFFD8D8D8UL
#define C_DIM 0xFFAFBCEBUL

static struct
{
	float scale;                 /* frame buffer pixels a line */
	float canvas_width;          /* the picture's width in lines' units */
	float origin_x, origin_y;    /* what the drawing's coordinates are relative to, in pixels */
	float alpha;                 /* the fade */
	struct xr_2d_state plain, glyphs;
	struct xr_screen_vertex vertices[GLYPH_BATCH * 4];
	int count;
} ui = { 1.0f, 640.0f, 0.0f, 0.0f, 1.0f };

/* ---------- drawing in lines' units */

static float px(float x)
{
	return ui.origin_x + x * ui.scale;
}

static float py(float y)
{
	return ui.origin_y + y * ui.scale;
}

static float whole(float v)
{
	return (float)(long)(v + 0.5f);
}

static unsigned long faded(unsigned long color, float alpha)
{
	float a = (float)(color >> 24) * alpha * ui.alpha;

	if (a < 0.0f)
		a = 0.0f;
	if (a > 255.0f)
		a = 255.0f;
	return (color & 0x00FFFFFFUL) | ((unsigned long)(a + 0.5f) << 24);
}

static void rect(float left, float top, float right, float bottom, unsigned long color)
{
	if (right <= left || bottom <= top)
		return;
	xr_2d_rectangle(&ui.plain, px(left), py(top), px(right), py(bottom), 0.0f, 0.0f, 0.0f, 0.0f, faded(color, 1.0f));
}

/* ---------- text */

/* (the character's, until the next call; nothing to draw while the game has it not) */
static const struct xr_game_glyph *glyph(int face, unsigned long c)
{
	static struct xr_game_glyph g;

	if (!xbox_game_glyph(face, c < 32 || (c > 126 && c < BUTTON_GLYPHS) ? '?' : c, &g))
		memset(&g, 0, sizeof(g));
	return &g;
}

static void flush(void)
{
	if (ui.count)
		xr_2d_draw(&ui.glyphs, XR_QUADS, ui.vertices, (unsigned long)ui.count * 4);
	ui.count = 0;
}

/* a glyph's quad at the pen (pixels) */
static void quad(const struct xr_game_glyph *g, float pen_x, float pen_y, unsigned long color)
{
	struct xr_screen_vertex *v;
	float left, top, right, bottom, u0, v0, u1, v1;

	if (!g->w || !g->h)
		return;
	if (ui.count == GLYPH_BATCH)
		flush();
	v = &ui.vertices[ui.count * 4];
	left = whole(pen_x + g->left * ui.scale);
	top = whole(pen_y + g->top * ui.scale);
	right = left + g->w * ui.scale;
	bottom = top + g->h * ui.scale;
	u0 = (float)g->x / XR_GAME_GLYPHS_SIDE;
	v0 = (float)g->y / XR_GAME_GLYPHS_SIDE;
	u1 = (float)(g->x + g->w) / XR_GAME_GLYPHS_SIDE;
	v1 = (float)(g->y + g->h) / XR_GAME_GLYPHS_SIDE;
	v[0].x = left;
	v[0].y = top;
	v[0].u = u0;
	v[0].v = v0;
	v[1].x = right;
	v[1].y = top;
	v[1].u = u1;
	v[1].v = v0;
	v[2].x = right;
	v[2].y = bottom;
	v[2].u = u1;
	v[2].v = v1;
	v[3].x = left;
	v[3].y = bottom;
	v[3].u = u0;
	v[3].v = v1;
	v[0].color = v[1].color = v[2].color = v[3].color = color;
	ui.count++;
}

static float width_n(int face, const char *text, unsigned long n)
{
	float width = 0.0f;
	unsigned long i;

	for (i = 0; i < n && text[i]; i++)
		width += glyph(face, (unsigned char)text[i])->advance;
	return width;
}

static float width_of(int face, const char *text)
{
	return width_n(face, text, (unsigned long)-1);
}

/* the text from x on the baseline (lines' units); its width */
static float text_n(int face, float x, float baseline, unsigned long color, const char *text, unsigned long n)
{
	float pen = whole(px(x)), base = whole(py(baseline)), start = pen;
	unsigned long i;

	color = faded(color, 1.0f);
	for (i = 0; i < n && text[i]; i++)
	{
		const struct xr_game_glyph *g = glyph(face, (unsigned char)text[i]);

		quad(g, pen, base, color);
		pen += g->advance * ui.scale;
	}
	flush();
	return (pen - start) / ui.scale;
}

static float text(int face, float x, float baseline, unsigned long color, const char *s)
{
	return text_n(face, x, baseline, color, s, (unsigned long)-1);
}

static void text_right(int face, float right, float baseline, unsigned long color, const char *s)
{
	text(face, right - width_of(face, s), baseline, color, s);
}

static void text_centred(int face, float centre, float baseline, unsigned long color, const char *s)
{
	text(face, centre - width_of(face, s) * 0.5f, baseline, color, s);
}

/* the text cut to the width with "..." */
static void text_fit(int face, float x, float baseline, float width, unsigned long color, const char *s)
{
	unsigned long n = (unsigned long)strlen(s);
	float dots = width_of(face, "...");

	if (width_of(face, s) <= width)
	{
		text(face, x, baseline, color, s);
		return;
	}
	while (n && width_n(face, s, n) + dots > width)
		n--;
	x += text_n(face, x, baseline, color, s, n);
	text(face, x, baseline, color, "...");
}

/* a controller button's picture at x, on the text's line; its width */
static float button(int which, float x, float baseline)
{
	const struct xr_game_glyph *g = glyph(BODY, which <= NX_LIVEUI_BUTTON_Y ? BUTTON_GLYPHS + (unsigned long)which :
		which == NX_LIVEUI_BUTTON_START ? START_GLYPH : LEFT_TRIGGER_GLYPH);

	quad(g, whole(px(x)), whole(py(baseline)), faded(0xFFFFFFFFUL, 1.0f));   /* (its own colours) */
	flush();
	return g->advance;
}

/* ---------- the keyboard */

static void keyboard(const struct nx_liveui_view *view)
{
	const float pitch = (WIDTH + 4.0f) / NX_LIVEUI_KEY_COLUMNS;
	const char *entry = view->entry;
	float end, x;
	char label[16];
	int i;

	text_fit(TITLE, 0.0f, 32.0f, WIDTH, C_TITLE, view->title);
	/* what to type, or what is wrong with it */
	text_fit(BODY, 0.0f, 58.0f, WIDTH, view->notice_kind == NX_LIVEUI_NOTE_ERROR ? C_BAR : C_DIM,
		view->notice[0] ? view->notice : view->subtitle);
	/* the text so far: its end, if it is longer than the bar */
	snprintf(label, sizeof(label), "%d/%d", (int)strlen(entry), view->limit);
	text_right(BODY, WIDTH - 10.0f, 103.0f, C_DIM, label);
	while (*entry && width_of(TITLE, entry) > WIDTH - 40.0f - width_of(BODY, label))
		entry++;
	rect(0.0f, 76.0f, WIDTH, 116.0f, C_KEY);
	if (view->marked)
		rect(8.0f, 82.0f, 12.0f + width_of(TITLE, entry), 110.0f, C_BAR);
	end = 10.0f + (entry[0] ? text(TITLE, 10.0f, 105.0f, C_TEXT, entry) : 0.0f);
	if ((view->now_ms / 530) % 2 == 0)
		rect(end + 2.0f, 83.0f, end + 4.0f, 109.0f, C_TITLE);
	/* the keys */
	for (i = 0; i < NX_LIVEUI_KEY_COUNT; i++)
	{
		const struct nx_liveui_key *key = &nx_liveui_keys[i];
		const float left = key->column * pitch, top = KEYS + key->row * KEY_ROW;
		const float right = left + key->span * pitch - 4.0f;
		const int chosen = i == view->key;

		switch (key->code)
		{
		case NX_LIVEUI_KEY_SPACE: strcpy(label, "SPACE"); break;
		case NX_LIVEUI_KEY_DELETE: strcpy(label, "DELETE"); break;
		case NX_LIVEUI_KEY_CAPS: strcpy(label, view->caps ? "abc" : "ABC"); break;
		case NX_LIVEUI_KEY_CANCEL: strcpy(label, "CANCEL"); break;
		case NX_LIVEUI_KEY_DONE: strcpy(label, "DONE"); break;
		default:
			label[0] = key->code >= 'A' && key->code <= 'Z' && !view->caps ? (char)(key->code + 32) : key->code;
			label[1] = 0;
			break;
		}
		rect(left, top, right, top + KEY_ROW - 4.0f, chosen ? C_BAR : C_KEY);
		text_centred(BODY, (left + right) * 0.5f, top + 22.0f, chosen ? 0xFFFFFFFFUL : C_DIM, label);
	}
	/* the buttons */
	for (x = 0.0f, i = 0; i < view->hint_count; i++)
	{
		x += button(view->hints[i].button, x, HEIGHT + 26.0f) + 6.0f;
		x += text(BODY, x, HEIGHT + 26.0f, C_TEXT, view->hints[i].text) + 18.0f;
	}
}

/* ---------- the frame's drawing */

/* the drawing's states and scale; whether the game's fonts are there */
static int prepare(void)
{
	const void *font;
	float height;

	xr_reset_scissor();
	xr_2d_state_default(&ui.plain);
	ui.plain.space = XR_SPACE_PIXELS;
	ui.plain.texture = NULL;
	xr_2d_state_default(&ui.glyphs);
	ui.glyphs.space = XR_SPACE_PIXELS;
	font = glyph(BODY, 'H')->texture;
	ui.glyphs.texture = font ? xr_bitmap_texture(font) : NULL;
	ui.glyphs.filter = XR_FILTER_LINEAR;
	ui.count = 0;
	height = (float)xr_screen_height();
	ui.scale = height > 0.0f ? height / 480.0f : 1.0f;
	ui.canvas_width = (float)xr_screen_width() / ui.scale;
	return ui.glyphs.texture != NULL;
}

/* lines of text in the game's font over the game, with a shadow, the first one's baseline at y (lines' units); 0,
nothing drawn, while the game's fonts are not loaded */
int xr_liveui_print(float x, float y, unsigned long color, const char *lines)
{
	if (!xr_in_frame() || !prepare())
		return 0;
	ui.origin_x = ui.origin_y = 0.0f;
	ui.alpha = 1.0f;
	for (; *lines; y += 22.0f)
	{
		const char *end = strchr(lines, '\n');
		const unsigned long n = end ? (unsigned long)(end - lines) : (unsigned long)strlen(lines);

		text_n(BODY, x + 1.0f, y + 1.0f, 0xFF000000UL, lines, n);
		text_n(BODY, x, y, color, lines, n);
		lines += end ? n + 1 : n;
	}
	return 1;
}

void xr_liveui_draw(void)
{
	static struct nx_liveui_view view;

	if (!guide_showing() || !xr_in_frame() || !nx_liveui_view(&view) || view.page != NX_LIVEUI_PAGE_KEYBOARD ||
		!prepare())
		return;
	/* the picture darkened under the band, fading in */
	ui.alpha = view.shown_ms < 180 ? (float)view.shown_ms / 180.0f : 1.0f;
	ui.origin_x = ui.origin_y = 0.0f;
	rect(0.0f, 0.0f, ui.canvas_width, 480.0f, C_SHADE);
	rect(0.0f, TOP, ui.canvas_width, TOP + HEIGHT, C_BAND);
	rect(0.0f, TOP, ui.canvas_width, TOP + 1.0f, C_LINE);
	rect(0.0f, TOP + HEIGHT - 1.0f, ui.canvas_width, TOP + HEIGHT, C_LINE);
	ui.origin_x = whole((ui.canvas_width - WIDTH) * 0.5f * ui.scale);
	ui.origin_y = whole(TOP * ui.scale);
	keyboard(&view);
}
