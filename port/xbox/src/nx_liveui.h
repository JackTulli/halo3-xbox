/*
NX_LIVEUI.H

The console's SlopBox Live screen (nx_liveui.c works it, the renderer's
xr_liveui.c draws it): signing in, creating an account, adding one from a
PC, signing out, for each controller; the friends list and the players met
lately, finding a player by name, adding one to the friends, inviting one to
the party the player is in, and joining theirs by an invite. The
console has no Guide, so this is its sign-in screen: a controller opens it by holding BACK and pressing START,
and the game opens it when it asks a player to sign in to Xbox Live
(XShowSigninUI). Its keyboard is also the game's own (XShowKeyboardUI): a
service tag, a map's or a film's name. While it shows, the game sees idle controllers (XAM's
dialog rule: port/sdk/xam/xam_ui.h).

The renderer reads it through a view: a copy of what to draw, taken under
the screen's lock once a frame.
*/

#ifndef NX_LIVEUI_H
#define NX_LIVEUI_H

#ifdef __cplusplus
extern "C" {
#endif

/* the pages */
enum
{
	NX_LIVEUI_PAGE_HOME,       /* the player's status and what they can do */
	NX_LIVEUI_PAGE_ACCOUNTS,   /* the accounts this console keeps */
	NX_LIVEUI_PAGE_KEYBOARD,   /* typing a new gamertag, or a text the game asks for */
	NX_LIVEUI_PAGE_CONFIRM,    /* creating that account: yes or no */
	NX_LIVEUI_PAGE_WORKING,    /* waiting for the server */
	NX_LIVEUI_PAGE_IMPORT,     /* account files copied from a PC */
	NX_LIVEUI_PAGE_REMOVE,     /* forgetting an account: yes or no */
	NX_LIVEUI_PAGE_FRIENDS,    /* the friends, to invite one to the party */
	NX_LIVEUI_PAGE_RECENT,     /* the players met lately, for the same and to add one to the friends */
	NX_LIVEUI_PAGE_FOUND,      /* the players of a name, for the same */
	NX_LIVEUI_PAGE_MESSAGE     /* a result with one button */
};

/* the player's state on SlopBox Live */
enum
{
	NX_LIVEUI_STATUS_OFF,        /* SlopBox Live is turned off on this console */
	NX_LIVEUI_STATUS_SIGNED_OUT,
	NX_LIVEUI_STATUS_CONNECTING,
	NX_LIVEUI_STATUS_SIGNED_IN
};

/* a notice's colour */
enum
{
	NX_LIVEUI_NOTE_NONE,
	NX_LIVEUI_NOTE_INFO,
	NX_LIVEUI_NOTE_GOOD,
	NX_LIVEUI_NOTE_ERROR
};

/* an item's look */
enum
{
	NX_LIVEUI_ITEM_ACTION,       /* a plain choice */
	NX_LIVEUI_ITEM_ACCOUNT,      /* an account: its gamertag, a picture beside it */
	NX_LIVEUI_ITEM_DANGER,       /* sign out, remove */
	NX_LIVEUI_ITEM_PRIMARY       /* the page's main choice */
};

/* The on-screen keyboard: five rows of ten columns, a key one or more columns
wide. Letters and digits are themselves; the rest are these codes. */
#define NX_LIVEUI_KEY_ROWS 5
#define NX_LIVEUI_KEY_COLUMNS 10
#define NX_LIVEUI_KEY_SPACE ' '
#define NX_LIVEUI_KEY_DELETE 1
#define NX_LIVEUI_KEY_CAPS 2
#define NX_LIVEUI_KEY_CANCEL 3
#define NX_LIVEUI_KEY_DONE 4

struct nx_liveui_key
{
	unsigned char row, column, span;
	char code;                   /* the letter (upper case), digit, space, or an NX_LIVEUI_KEY_ code */
};

/* (the same table for the screen and the renderer) */
static const struct nx_liveui_key nx_liveui_keys[] =
{
	{ 0, 0, 1, 'A' }, { 0, 1, 1, 'B' }, { 0, 2, 1, 'C' }, { 0, 3, 1, 'D' }, { 0, 4, 1, 'E' },
	{ 0, 5, 1, 'F' }, { 0, 6, 1, 'G' }, { 0, 7, 1, 'H' }, { 0, 8, 1, 'I' }, { 0, 9, 1, 'J' },
	{ 1, 0, 1, 'K' }, { 1, 1, 1, 'L' }, { 1, 2, 1, 'M' }, { 1, 3, 1, 'N' }, { 1, 4, 1, 'O' },
	{ 1, 5, 1, 'P' }, { 1, 6, 1, 'Q' }, { 1, 7, 1, 'R' }, { 1, 8, 1, 'S' }, { 1, 9, 1, 'T' },
	{ 2, 0, 1, 'U' }, { 2, 1, 1, 'V' }, { 2, 2, 1, 'W' }, { 2, 3, 1, 'X' }, { 2, 4, 1, 'Y' },
	{ 2, 5, 1, 'Z' }, { 2, 6, 2, NX_LIVEUI_KEY_SPACE }, { 2, 8, 2, NX_LIVEUI_KEY_DELETE },
	{ 3, 0, 1, '1' }, { 3, 1, 1, '2' }, { 3, 2, 1, '3' }, { 3, 3, 1, '4' }, { 3, 4, 1, '5' },
	{ 3, 5, 1, '6' }, { 3, 6, 1, '7' }, { 3, 7, 1, '8' }, { 3, 8, 1, '9' }, { 3, 9, 1, '0' },
	{ 4, 0, 3, NX_LIVEUI_KEY_CAPS }, { 4, 3, 3, NX_LIVEUI_KEY_CANCEL }, { 4, 6, 4, NX_LIVEUI_KEY_DONE },
};
#define NX_LIVEUI_KEY_COUNT ((int)(sizeof(nx_liveui_keys) / sizeof(nx_liveui_keys[0])))

/* the longest gamertag (XUSER_MAX_NAME_LENGTH) */
#define NX_LIVEUI_GAMERTAG_MAX 15
/* and the longest text of the game's (a film's description) */
#define NX_LIVEUI_TEXT_MAX 127
/* the most items a page shows at once (more scroll) */
#define NX_LIVEUI_ITEMS 6
/* the buttons a hint names */
enum { NX_LIVEUI_BUTTON_A, NX_LIVEUI_BUTTON_B, NX_LIVEUI_BUTTON_X, NX_LIVEUI_BUTTON_Y, NX_LIVEUI_BUTTON_START,
	NX_LIVEUI_BUTTON_LT };

struct nx_liveui_item
{
	char text[40];
	char value[40];              /* drawn at the right: "signed in", "E:\", "3 saved" */
	unsigned char kind;          /* NX_LIVEUI_ITEM_ */
	unsigned char enabled;
};

struct nx_liveui_hint
{
	unsigned char button;        /* NX_LIVEUI_BUTTON_ */
	char text[20];
};

struct nx_liveui_view
{
	int showing;                 /* the screen is up */
	unsigned long shown_ms;      /* since it opened (it fades in) */
	unsigned long page_ms;       /* since the page changed (its contents slide in) */
	unsigned long now_ms;
	unsigned long player;        /* 1 to 4 */
	int page;
	char title[48];
	char subtitle[96];
	int status;                  /* NX_LIVEUI_STATUS_ */
	char gamertag[32];           /* signed in or signing in as */
	char server[48];
	char notice[200];
	int notice_kind;             /* NX_LIVEUI_NOTE_ */
	int item_count, selection, first_item;
	struct nx_liveui_item items[NX_LIVEUI_ITEMS];
	int more_above, more_below;
	/* the keyboard */
	char entry[NX_LIVEUI_TEXT_MAX + 1];
	int limit;                   /* the most characters it may have */
	int asked;                   /* the game asks for it: no gamertag */
	int marked;                  /* the whole text is marked: the next character takes its place */
	int caps;
	int key;                     /* the chosen key: its index in nx_liveui_keys */
	/* waiting */
	char working[96];
	int hint_count;
	struct nx_liveui_hint hints[5];
	/* a note in the corner while the screen is not up ("Signed in to SlopBox Live as ...") */
	char toast[96];
	int toast_kind;
	unsigned long toast_ms;      /* since it came */
};

/* the view to draw now; 1 when something shows (the screen or a note) */
int nx_liveui_view(struct nx_liveui_view *view);

/* XShowSigninUI asked for an Xbox Live sign-in (only Live profiles): the
screen opens for that controller. 1 when it opened. */
int nx_liveui_open_for_signin(unsigned long controller);
/* a controller's player has just signed in to a profile on the console: their
SlopBox Live account resumes, if they chose one before */
void nx_liveui_player_signed_in(unsigned long controller);
/* the console's last network or secure-connection problem, for the screen's
message when a sign-in cannot reach the server (strength: 1 a general
failure, 2 a precise one, which a general one does not replace for a few
seconds) */
void xbox_live_problem(const char *text, int strength);

#ifdef __cplusplus
}
#endif

#endif
