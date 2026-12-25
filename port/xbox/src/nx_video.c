/*
NX_VIDEO.C

The display mode from the dashboard's video settings, as retail games
chose theirs: the console's EEPROM says whether the player enabled 480p,
720p and 1080i and whether the television is widescreen
(XVideoGetEncoderSettings; nxdk's names for the XC_VIDEO_FLAGS_* bits).

- 480p: with the HDTV pack and 480p enabled (NTSC), nxdk's XVideoSetMode
  takes the progressive 640x480 by itself (its mode list skips the
  interlaced 480-line modes then), so the start-up's 640x480
  (nx_startup_screen) is already 480p there. nx_video_configure asks the
  kernel which mode it set (AV_OPTION_QUERY_MODE), for the log.
- Widescreen (Halo 3): the game draws 16:9, 854x480 (HALO3_RESOLUTION
  "auto", xbox_runtime.c), and the renderer squeezes its 854 columns into
  the same 640x480 frame buffer (it scales every window the game gives to
  the buffer: port/xbox/render/xr_game.c, xr_game_set_window), as retail
  games drew 16:9 anamorphic; the encoder is told the picture is 16:9
  (AV_OPTION_WIDESCREEN, the WSS signal), so the television stretches it
  back. The game's own 16:9 code does the rest: Hor+ views, the HUD
  between 16:9 title-safe bounds, the menus' 1152x640 layouts scaled to
  fill. No buffer grows: the 720-column mode would cost memory the
  console does not have.
- 720p (HALO3_XBOX_720P=1, nx_video_upgrade_hd; the 128 MB game on a console
  with 128 MB): the game draws 854x480, as on a widescreen display, and the
  renderer scales it by 1.5 into pbkit's 1280x720 buffers. Two frame buffers
  instead of three, and nxdk's text screen is the depth buffer
  (nx_gpu_depth_buffer): 4.7 MB more than 480 lines take, out of the pool's
  contiguous part (nx_kernel.c, HD_PICTURE_MORE). 1080i is not offered.

nx_video_configure runs at start-up (nx_startup_screen); nx_video_upgrade_hd
right after it, before the game's pool is laid out and before pbkit starts
(it sizes its buffers from the mode); the widescreen option after pbkit
starts.
*/

#include <hal/video.h>
#include <xboxkrnl/xboxkrnl.h>

#include <stdio.h>
#include <string.h>

#include "nx.h"

/* nxdk's, not in its header: sets the mode with this code from its table */
void XVideoInit(DWORD dwMode, int width, int height, int bpp);

enum
{
	/* AvSendTVEncoderOption's options (the XDK's av.h): the ones nxdk uses
	are 6 (the settings), 9 (blank), 11 (flicker filter), 14 (soften).
	Widescreen is 19: 18 is AV_OPTION_CGMS, the copy generation management
	signal, which the Halo CE port's copy of this file sent instead. */
	AV_OPTION_QUERY_MODE = 13,
	AV_OPTION_WIDESCREEN = 19,
	/* nxdk's video mode table: 640x480 and 720x480 progressive, NTSC, on
	the HDTV pack */
	VIDEO_MODE_640x480P_NTSCM = 0x88070701,
	VIDEO_MODE_720x480P_NTSCM = 0x88080801,
	/* and 1280x720 progressive (NTSC-M and NTSC-J alike) */
	VIDEO_MODE_1280x720P_NTSCM = 0x880B0A02,
	/* the columns the game draws on a widescreen display: 480 lines' worth
	of 16:9 */
	WIDESCREEN_LOGICAL_WIDTH = 854,
	WIDESCREEN_PHYSICAL_WIDTH = 720,
	VIDEO_REGION_NTSCM = 0x00000100,
	VIDEO_REGION_NTSCJ = 0x00000200,
};

static unsigned long settings;
static int widescreen;
static int progressive;
static unsigned long physical_width;
static int high_definition;
static int low_memory_hd;
static char notice[160];

unsigned long nx_video_flags(void)
{
	return XVideoGetEncoderSettings();
}

/* The mode stays the plain 640x480 nx_startup_screen set (480p where the
dashboard allows it: above), widescreen or not: a widescreen picture is the
game's 854 columns squeezed into those 640. What the dashboard asked for and
what the kernel set, for the log (nx_video_apply_widescreen prints it again
once the log's ring holds lines: this first one only reaches the screen). */
static char summary[224];

void nx_video_configure(void)
{
	static int configured;
	unsigned long pack, standard;
	ULONG mode = 0;
	VIDEO_MODE current;

	if (configured)
		return;
	configured = 1;
	settings = XVideoGetEncoderSettings();
	pack = settings & VIDEO_ADAPTER_MASK;
	standard = settings & VIDEO_STANDARD_MASK;
	widescreen = (settings & VIDEO_WIDESCREEN) != 0;
	current = XVideoGetMode();
	physical_width = current.width > 0 ? (unsigned long)current.width : 640;
	/* the mode the kernel has set: in nxdk's table bit 31 marks the HDTV
	pack's progressive modes (480p at 480 lines); where the kernel does not
	say, nxdk's own rule */
	AvSendTVEncoderOption((PVOID)VIDEO_BASE, AV_OPTION_QUERY_MODE, 0, &mode);
	if (mode)
		progressive = (mode & 0x80000000UL) != 0;
	else
		progressive = pack == AV_PACK_HDTV && (settings & VIDEO_MODE_480P) &&
			(standard == VIDEO_REGION_NTSCM || standard == VIDEO_REGION_NTSCJ);
	snprintf(summary, sizeof(summary), "halo3-xbox: video: dashboard flags %08lx (pack %lu, standard %lx): %lux480 %s "
		"(mode %08lx), %s\n", settings, pack, standard >> 8, physical_width, progressive ? "progressive (480p)" : "interlaced",
		(unsigned long)mode, widescreen ? "widescreen: the game draws 854x480 (16:9) into these columns" : "4:3");
	nx_print(summary);
}

/* 720p (HALO3_XBOX_720P=1), where everything it needs is there: the component cable, 720p on in the dashboard's
settings, an NTSC console, and one of 128 MB (nx_kernel.c nx_hd_room). Asked at the very start, before the game's pool is
laid out: the pool is smaller by what the larger picture takes, and the two frame buffers are set aside then. The game
goes on drawing 854x480 positions, which the renderer scales to the buffer (xr_game.c xr_game_set_window). Refused, the
picture stays at 480 and the reason is on the start-up's screen and in the log. */
int nx_video_upgrade_hd(int wanted)
{
	static int asked;
	unsigned long pack, standard;
	const char *refusal = NULL;
	char text[256];

	if (asked || !wanted)
		return high_definition;
	asked = 1;
	nx_video_configure();
	pack = settings & VIDEO_ADAPTER_MASK;
	standard = settings & VIDEO_STANDARD_MASK;
	if (nx_gpu_started())
		refusal = "the GPU had already started";
	else if (!nx_hd_room())
		refusal = "it needs a console with 128 MB and the 128 MB game";
	else if (pack != AV_PACK_HDTV)
		refusal = "it needs the component (HDTV) cable";
	else if (!(settings & VIDEO_MODE_720P))
		refusal = "720p is off in the dashboard's video settings";
	else if (standard != VIDEO_REGION_NTSCM && standard != VIDEO_REGION_NTSCJ)
		refusal = "the console's video region is not NTSC";
	/* through the mode table, not XVideoInit: only XVideoSetMode records the mode XVideoGetMode reports, which pbkit
	sizes its frame buffers from. It gives the text screen the mode's size as well (3.6 MB): the depth buffer later
	(nx_gpu.c nx_gpu_depth_buffer). */
	if (!refusal && !XVideoSetMode(1280, 720, 32, REFRESH_DEFAULT))
		refusal = "the video mode table refused it";
	/* (the depth buffer to be: the GPU's surfaces stay below 64 MB, as everything the renderer gives it) */
	if (!refusal && nx_physical_address(XVideoGetFB()) >= 0x04000000UL)
		refusal = "its text screen came from above 64 MB";
	if (!refusal && !nx_hd_frames_reserve())
		refusal = "there was no room for its two frame buffers below 64 MB";
	if (refusal)
	{
		if (XVideoGetMode().height != 480)
			XVideoSetMode(640, 480, 32, REFRESH_DEFAULT);
		snprintf(text, sizeof(text), "halo3-xbox: video: 720P IS ASKED FOR (HALO3_XBOX_720P) BUT %s: staying at 480 lines "
			"(dashboard flags %08lx)\n", refusal, settings);
		nx_print(text);
		snprintf(notice, sizeof(notice), "480: no 720p, %s", refusal);
		return 0;
	}
	high_definition = 1;
	low_memory_hd = 1;
	physical_width = 1280;
	progressive = 1;
	snprintf(notice, sizeof(notice), "720p");
	snprintf(summary, sizeof(summary), "halo3-xbox: video: dashboard flags %08lx: 1280x720 progressive (720p), 16:9; the game's "
		"854x480 positions are drawn at 1.5 times; two frame buffers, the text screen is the depth buffer\n", settings);
	nx_print(summary);
	return 1;
}

int nx_video_low_memory_hd(void)
{
	return low_memory_hd;
}

/* more for the screen's line (where the sound cache landed) */
void nx_video_append_notice(const char *text)
{
	size_t length = strlen(notice);

	snprintf(notice + length, sizeof(notice) - length, "%s", text);
}

/* the display mode's line for the screen when 720p was asked for (under
the frame rate): "720p", or why not; empty otherwise */
const char *nx_video_notice(void)
{
	return notice;
}

unsigned long nx_video_physical_width(void)
{
	return physical_width ? physical_width : 640;
}

unsigned long nx_video_physical_height(void)
{
	return high_definition ? 720 : 480;
}

/* the columns the game draws: 854 (16:9) on a widescreen display, into
whatever buffer the mode has (640 here), 640 otherwise */
unsigned long nx_video_logical_width(void)
{
	nx_video_configure();
	if (high_definition)
		return WIDESCREEN_LOGICAL_WIDTH;
	return widescreen ? WIDESCREEN_LOGICAL_WIDTH : 640;
}

void nx_video_apply_widescreen(void)
{
	nx_video_configure();
	nx_print(summary);
	/* (720p is 16:9 by definition: the signal is for 480-line modes) */
	if (widescreen && !high_definition)
	{
		AvSendTVEncoderOption((PVOID)VIDEO_BASE, AV_OPTION_WIDESCREEN, TRUE, NULL);
		nx_print("halo3-xbox: video: the encoder signals 16:9 (AV_OPTION_WIDESCREEN): the picture is anamorphic\n");
	}
}

int nx_video_widescreen(void)
{
	return widescreen;
}
