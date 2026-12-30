/*
NX_LIVEUI.C

The console's SlopBox Live screen (nx_liveui.h): a controller's player signs
in, creates an account, adds one copied from a PC, switches, signs out or
removes one, all with the controller. The game's own menus show its pages
(port/xbox/override/extra/guide_menu.cpp), the renderer its keyboard
(xr_liveui.c).

Why it exists: upstream's PC port signs players in through its Guide, which
the console does not build (port/xbox/build/xbox.cmake), so the console's
only sign-in was the automatic one under the profile's name. Every console's
first profile is "Player 1": the server answers that name with "taken", a
sign-in that is never retried, and nothing on the console let a player pick
another name. Now no account is ever made on its own: the player types a
gamertag and confirms, the screen asks the server (port/sdk/online/live.c's
own sign-in, on its worker thread), keeps the account on the hard disk
(T:\sbl_acct_<n>.json, the PC's file format) and remembers it for that
controller (T:\sbl_user_<n>.txt), so it signs in by itself at the next
start (live.c live_configure, PORT_XBOX).

A party on Xbox LIVE is made by invites alone: nothing else tells another
console of it. The friends page sends one for the lobby the player is in, the
invites received head the first page, and joining one is what accepting it in
the Xbox 360's Guide is (port/sdk/online/invite.c): the game then joins the
party's host. The server knows the console by player 1's account.

The recent players are the Xbox 360 Guide's: whoever was in a lobby with this
console's players, the last one first, to be invited without being a friend.
The game names them (port/probe/extra/invite_lobby.cpp, port_recent_player);
they are kept on the hard disk (T:\sbl_recent.txt). Any other player is found
by name, through the search of the server's website.

It is XAM's Guide as far as the game is concerned: guide_button (BACK and
START together: xbox_runtime.c makes them the Guide button the console's
controllers lack), guide_showing, guide_controller and
guide_controller_lost are called by port/sdk/xam/xam.c XamInputGetState,
which also hides the controllers from the game while the keyboard shows; that
coming and going posts XN_SYS_UI (port_xam_guide_begin / _end), sign-ins
XN_SYS_SIGNINCHANGED. The pages are screens of the game's, which hands on
what the player does there (nx_liveui_press), so the game must not take them
for the Guide. The keyboard is the guide's too: XShowKeyboardUI, by which the
game asks for a service tag or a name.

Threads: the main loop (the controllers, the game's menus), the Live worker (the server's
answers: connect_done, the friends and invites), the render thread (the keyboard's view, once a frame). One lock
over all of it, a kernel critical section (it waits asleep, so a thread of
another priority holding it never starves the one waiting).
*/

#include <xboxkrnl/xboxkrnl.h>
#include <windows.h>

#include <stdio.h>
#include <string.h>

#include "nx.h"
#include "nx_liveui.h"
#include "../../sdk/input/port_input.h"
#include "../../sdk/online/invite.h"
#include "../../sdk/online/live.h"
#include "../../sdk/xam/xam_profile.h"
#include "../../sdk/xam/xam_ui.h"

/* (port/sdk/online/live.c, PORT_XBOX: the screen's calls into the Live client) */
void port_live_xbox_data_file(const char *name, char *out, unsigned int capacity);
void port_live_xbox_profile_file(const char *profile, char *out, unsigned int capacity);
int port_live_xbox_account_info(const char *path, char *gamertag, unsigned int capacity);
int port_live_xbox_account_copy(const char *from, const char *to);
int port_live_xbox_connect(unsigned int user_index, const char *profile, const char *gamertag, const char *path,
	unsigned int *generation, void (*done)(unsigned int user_index, unsigned int generation, void *context),
	void *context);
/* (nx_live.c) */
int live_host_read_file(const char *path, char *buffer, unsigned int capacity);
int live_host_write_file(const char *path, const char *data, unsigned int size);
int live_host_delete_file(const char *path);
const char *lan_host_getenv(const char *name);
void lan_host_log(const char *text);
/* (xbox_runtime.c) signs a controller's player in to a profile on the console; the players signed in */
unsigned long xbox_signin_controller(unsigned long controller);

#define PLAYERS 4
#define ACCOUNT_SLOTS 8                 /* the accounts the screen keeps: T:\sbl_acct_0.json to _7 */
#define ACCOUNTS_LISTED 12              /* and older builds' files: one a built-in profile, upstream's default */
#define IMPORTS_LISTED 8
#define FRIENDS_LISTED 32               /* those online come first; the recent players kept too */
#define HERE_US 5000000ULL              /* a player the game named this lately is in the lobby */
#define MET_AGAIN_US 600000000ULL       /* ... and after this long is met again (a map's load is no parting) */
#define PATH_SIZE 128
#define STICK_PRESS 20000               /* a stick this far over is a press of that direction */
#define STICK_RELEASE 12000
/* a held direction, as in the game's menus (the shared interface globals' hold_delay, repeat_delay, repeat_interval) */
#define REPEAT_HOLD_US 325000ULL
#define REPEAT_DELAY_US 500000ULL
#define REPEAT_INTERVAL_US 100000ULL
#define CLOSE_AFTER_SIGNIN_US 1600000ULL

/* what an item does */
enum
{
	ACT_NONE,
	ACT_CLOSE,
	ACT_ACCOUNTS,          /* the accounts page */
	ACT_CREATE,            /* the keyboard */
	ACT_IMPORT,            /* the files from a PC */
	ACT_SIGN_OUT,
	ACT_SIGN_IN,           /* arg: the account */
	ACT_IMPORT_FILE,       /* arg: the file */
	ACT_LOOK_AGAIN,
	ACT_CONFIRM_CREATE,
	ACT_CHANGE_NAME,
	ACT_CONFIRM_REMOVE,
	ACT_KEEP,
	ACT_OK,                /* a message's button */
	ACT_FRIENDS,           /* arg: the friends page or the recent players', the list read again */
	ACT_INVITE,            /* arg: the friend */
	ACT_FIND,              /* the keyboard, for a player's name */
	ACT_JOIN               /* arg: the invite, counted from the oldest */
};

enum { DIR_NONE, DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT };

/* the Xbox 360's XOVERLAPPED */
struct xoverlapped
{
	volatile unsigned long result;     /* ERROR_IO_PENDING until it is done */
	unsigned long high, context;
	HANDLE event;
	void *routine;                      /* (the game gives none) */
	unsigned long routine_context, extended_error;
};

struct account
{
	char gamertag[32];
	char path[PATH_SIZE];
	char where[40];        /* an import's place: "E:\live_account.json" */
	int slot;              /* 0 to ACCOUNT_SLOTS - 1; -1 a file of an older build */
	int used_by;           /* the player signed in with it, -1 none */
	int chosen_by;         /* a bit for each player who resumes it at start-up */
};

static struct
{
	volatile LONG lock_state;          /* 0 not made, 1 being made, 2 ready */
	RTL_CRITICAL_SECTION lock;

	int showing;
	int holding;                        /* the controllers are kept from the game: the keyboard is up */
	unsigned long user;                 /* the controller it is for */
	int for_signin;                     /* opened by the game's XShowSigninUI */
	unsigned long long page_us, close_at_us;

	int page;
	int selection;
	int item_count;
	struct nx_liveui_item items[NX_LIVEUI_ITEMS];
	int actions[NX_LIVEUI_ITEMS], args[NX_LIVEUI_ITEMS];
	int selected_action, selected_arg;  /* kept over a page's rebuild */
	int home_action, home_arg;          /* the first page's, chosen last: where B comes back to */
	char notice[200];
	int notice_kind;
	int message_back;                   /* a message's OK: the page it returns to */

	/* the keyboard */
	char entry[NX_LIVEUI_TEXT_MAX + 1];
	int limit, caps, key, goal_column;
	int finding;                        /* the entry is a player to find, not a new gamertag */
	/* the game's question (XShowKeyboardUI): where its answer goes; no overlapped: the entry is a gamertag */
	struct xoverlapped *asked;
	unsigned short *asked_result;
	unsigned long asked_capacity;
	int asked_tag, marked;              /* a service tag; the text is marked, and typing replaces it */
	char asked_title[48], asked_text[96];

	/* waiting for the server */
	char working[96];
	int pending;                        /* a sign-in of the screen's is under way */
	int pending_create;                 /* ... that makes an account */
	unsigned long pending_user;
	unsigned long attempts;             /* the screen's sign-ins counted: an answer is the screen's when it carries the last */
	char pending_name[32], pending_path[PATH_SIZE];

	struct account accounts[ACCOUNTS_LISTED];
	int account_count;
	struct account imports[IMPORTS_LISTED];
	int import_count;
	int remove_index;
	port_live_friend friends[FRIENDS_LISTED];  /* the page's: friends, recent players or those found (online: -1 not known;
	                                              reserved: invited from here) */
	int friend_count, friends_reading;
	port_invite invites[PORT_INVITE_INBOX];    /* newest first, as of build_items */
	int invite_count;
	struct { unsigned long long xuid, seen_us; char gamertag[16]; } recent[FRIENDS_LISTED];    /* the last met first */
	int recent_count, recent_loaded;

	/* the controller */
	unsigned short last_buttons;
	unsigned char last_trigger;
	int held_dir;
	unsigned long long dir_us, dir_next_us;
	int sound;                          /* the keyboard's next, plus 1 */

	char toast[96];                     /* a note for the game to show */
	int watched[PLAYERS];               /* what the view saw last: 0 out, 1 connecting, 2 in */
	int quiet[PLAYERS];                 /* the screen itself signs this player in: no note */

	char problem[160];
	unsigned long long problem_us;
	int problem_strength;
} ui;

/* ---------- the lock */

static void lock(void)
{
	if (ui.lock_state != 2)
	{
		if (InterlockedCompareExchange(&ui.lock_state, 1, 0) == 0)
		{
			RtlInitializeCriticalSection(&ui.lock);
			InterlockedExchange(&ui.lock_state, 2);
		}
		else
		{
			while (ui.lock_state != 2)
				Sleep(1);
		}
	}
	RtlEnterCriticalSection(&ui.lock);
}

/* the controllers are the keyboard's while it is up, the game's otherwise */
static void hold_input(void)
{
	const int hold = ui.showing && ui.page == NX_LIVEUI_PAGE_KEYBOARD;

	if (hold == ui.holding)
		return;
	if (!hold)
		port_xam_guide_end();
	else if (!port_xam_guide_begin())
		return;
	ui.holding = hold;
}

static void unlock(void)
{
	hold_input();
	RtlLeaveCriticalSection(&ui.lock);
}

/* ---------- small helpers */

static unsigned long long now_us(void)
{
	return nx_microseconds();
}

static void copy(char *to, unsigned long size, const char *from)
{
	if (size)
		snprintf(to, size, "%s", from ? from : "");
}

static void narrow(char *to, unsigned long size, const unsigned short *from)
{
	unsigned long i = 0;

	for (; from && from[i] && i + 1 < size; i++)
		to[i] = from[i] >= ' ' && from[i] < 127 ? (char)from[i] : from[i] < ' ' ? ' ' : '?';
	to[i] = 0;
}

static int same_name(const char *a, const char *b)
{
	for (; *a && *b; a++, b++)
	{
		char x = *a, y = *b;

		if (x >= 'a' && x <= 'z')
			x -= 32;
		if (y >= 'a' && y <= 'z')
			y -= 32;
		if (x != y)
			return 0;
	}
	return *a == *b;
}

static void log_line(const char *text)
{
	char line[256];

	snprintf(line, sizeof(line), "liveui: %s", text);
	lan_host_log(line);
}

static void data_file(const char *name, char *out)
{
	port_live_xbox_data_file(name, out, PATH_SIZE);
}

static void slot_path(int slot, char *out)
{
	char name[32];

	snprintf(name, sizeof(name), "sbl_acct_%d.json", slot);
	data_file(name, out);
}

static void choice_path(unsigned long user, char *out)
{
	char name[32];

	snprintf(name, sizeof(name), "sbl_user_%lu.txt", user);
	data_file(name, out);
}

/* the account a player resumes at start-up (its path), or "" */
static void read_choice(unsigned long user, char *out)
{
	char file[PATH_SIZE], text[PATH_SIZE];
	int got, i;

	out[0] = 0;
	choice_path(user, file);
	if (!file[0] || (got = live_host_read_file(file, text, sizeof(text))) <= 0)
		return;
	for (i = 0; i < got && text[i] != '\r' && text[i] != '\n'; i++)
		;
	text[i] = 0;
	copy(out, PATH_SIZE, text);
}

static void write_choice(unsigned long user, const char *path)
{
	char file[PATH_SIZE], text[PATH_SIZE + 2];

	choice_path(user, file);
	if (!file[0])
		return;
	if (!path || !path[0])
	{
		live_host_delete_file(file);
		return;
	}
	snprintf(text, sizeof(text), "%s\n", path);
	live_host_write_file(file, text, (unsigned int)strlen(text));
}

static const char *server_name(void)
{
	static char name[48];
	const char *server = lan_host_getenv("HALO3_LIVE_SERVER");
	const char *p;

	if (!server || !*server)
		return "";
	p = strstr(server, "://");
	copy(name, sizeof(name), p ? p + 3 : server);
	if ((p = strchr(name, '/')) != NULL)
		*(char *)p = 0;
	return name;
}

/* ---------- the accounts on the hard disk (no lock: files; the main loop's thread) */

static int list_add(struct account *list, int *count, int limit, const char *path, int slot)
{
	char gamertag[32];
	int i;

	if (!path[0] || *count >= limit || !port_live_xbox_account_info(path, gamertag, sizeof(gamertag)))
		return 0;
	for (i = 0; i < *count; i++)
	{
		if (same_name(list[i].path, path))
			return 0;
	}
	memset(&list[*count], 0, sizeof(list[*count]));
	copy(list[*count].gamertag, sizeof(list[*count].gamertag), gamertag);
	copy(list[*count].path, sizeof(list[*count].path), path);
	list[*count].slot = slot;
	list[*count].used_by = -1;
	(*count)++;
	return 1;
}

static void scan_accounts(struct account *list, int *count)
{
	char path[PATH_SIZE], choice[PATH_SIZE], profile[16];
	unsigned long user;
	int slot, i;

	*count = 0;
	for (slot = 0; slot < ACCOUNT_SLOTS; slot++)
	{
		slot_path(slot, path);
		list_add(list, count, ACCOUNTS_LISTED, path, slot);
	}
	/* older builds' accounts: made on their own under a built-in profile's name, or upstream's one default file */
	for (user = 0; user < PLAYERS; user++)
	{
		snprintf(profile, sizeof(profile), "Player %lu", user + 1);
		port_live_xbox_profile_file(profile, path, sizeof(path));
		list_add(list, count, ACCOUNTS_LISTED, path, -1);
	}
	data_file("live_account.json", path);
	list_add(list, count, ACCOUNTS_LISTED, path, -1);
	for (user = 0; user < PLAYERS; user++)
	{
		read_choice(user, choice);
		for (i = 0; i < *count; i++)
		{
			if (choice[0] && same_name(choice, list[i].path))
				list[i].chosen_by |= 1 << user;
			if (port_live_user_signed_in((unsigned int)user) &&
				same_name(port_live_user_gamertag((unsigned int)user), list[i].gamertag))
				list[i].used_by = (int)user;
		}
	}
}

static int free_slot(char *path)
{
	int slot;

	for (slot = 0; slot < ACCOUNT_SLOTS; slot++)
	{
		char gamertag[32], text[8];

		slot_path(slot, path);
		if (path[0] && !port_live_xbox_account_info(path, gamertag, sizeof(gamertag)) &&
			live_host_read_file(path, text, sizeof(text)) < 0)
			return slot;
	}
	path[0] = 0;
	return -1;
}

/* account files copied from a PC: *.json at the top of E:\ and of the game's folder (D:\ on a hard disk copy) */
static void scan_imports(struct account *list, int *count)
{
	static const char *const places[] = { "E:\\", "D:\\" };
	unsigned long place;

	*count = 0;
	for (place = 0; place < sizeof(places) / sizeof(places[0]); place++)
	{
		WIN32_FIND_DATAA entry;
		char pattern[16];
		HANDLE find;

		snprintf(pattern, sizeof(pattern), "%s*.json", places[place]);
		find = FindFirstFileA(pattern, &entry);
		if (find == INVALID_HANDLE_VALUE)
			continue;
		do
		{
			char path[PATH_SIZE];

			if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
				continue;
			snprintf(path, sizeof(path), "%s%s", places[place], entry.cFileName);
			if (list_add(list, count, IMPORTS_LISTED, path, -1))
				snprintf(list[*count - 1].where, sizeof(list[*count - 1].where), "%s", path);
		} while (*count < IMPORTS_LISTED && FindNextFileA(find, &entry));
		FindClose(find);
	}
}

/* ---------- the pages (under the lock) */

static void hint_set(struct nx_liveui_view *view, int button, const char *text)
{
	if (view->hint_count < (int)(sizeof(view->hints) / sizeof(view->hints[0])))
	{
		view->hints[view->hint_count].button = (unsigned char)button;
		copy(view->hints[view->hint_count].text, sizeof(view->hints[0].text), text);
		view->hint_count++;
	}
}

static void item_add(const char *text, const char *value, int enabled, int action, int arg)
{
	int n = ui.item_count;

	if (n >= (int)(sizeof(ui.items) / sizeof(ui.items[0])))
		return;
	copy(ui.items[n].text, sizeof(ui.items[n].text), text);
	copy(ui.items[n].value, sizeof(ui.items[n].value), value);
	ui.items[n].enabled = (unsigned char)enabled;
	ui.actions[n] = action;
	ui.args[n] = arg;
	ui.item_count++;
}

static int player_status(unsigned long user)
{
	if (!port_live_enabled())
		return NX_LIVEUI_STATUS_OFF;
	if (port_live_user_signed_in((unsigned int)user))
		return NX_LIVEUI_STATUS_SIGNED_IN;
	if (port_live_user_connecting((unsigned int)user) || (ui.pending && ui.pending_user == user))
		return NX_LIVEUI_STATUS_CONNECTING;
	return NX_LIVEUI_STATUS_SIGNED_OUT;
}

/* friends and invites are there: Player 1, whose account asks the server for them, is on SlopBox Live, and so is the
screen's player */
static int has_friends(void)
{
	return port_live_signed_in() && player_status(ui.user) == NX_LIVEUI_STATUS_SIGNED_IN;
}

static int in_lobby(unsigned long long xuid)
{
	int i;

	for (i = 0; i < ui.recent_count; i++)
	{
		if (ui.recent[i].xuid == xuid)
			return ui.recent[i].seen_us && now_us() - ui.recent[i].seen_us < HERE_US;
	}
	return 0;
}

/* the page's items again (the status changes under it), the chosen one kept */
static void build_items(void)
{
	int status = player_status(ui.user), i, saved = 0;
	char value[40];

	ui.item_count = 0;
	switch (ui.page)
	{
	case NX_LIVEUI_PAGE_HOME:
		for (i = 0; i < ui.account_count; i++)
			saved += ui.accounts[i].used_by < 0 || ui.accounts[i].used_by == (int)ui.user;
		if (status == NX_LIVEUI_STATUS_OFF)
		{
			item_add("Close", "", 1, ACT_CLOSE, 0);
			break;
		}
		if (status == NX_LIVEUI_STATUS_SIGNED_IN)
		{
			if (has_friends())
			{
				ui.invite_count = (int)port_invite_inbox(ui.invites, PORT_INVITE_INBOX);
				for (i = 0; i < ui.invite_count; i++)
				{
					snprintf(value, sizeof(value), "Join %s's party", ui.invites[i].inviter[0] ? ui.invites[i].inviter :
						"a friend");
					/* (counted from the oldest: another that comes in does not take this one's place) */
					item_add(value, "", 1, ACT_JOIN, ui.invite_count - 1 - i);
				}
				item_add("Friends", "", 1, ACT_FRIENDS, NX_LIVEUI_PAGE_FRIENDS);
				item_add("Recent Players", "", 1, ACT_FRIENDS, NX_LIVEUI_PAGE_RECENT);
				item_add("Find a Player", "", 1, ACT_FIND, 0);
			}
			item_add("Switch Account", "", saved > 1, ACT_ACCOUNTS, 0);
			item_add("Create a New Account", "", 1, ACT_CREATE, 0);
			item_add("Sign Out", "", 1, ACT_SIGN_OUT, 0);
		}
		else if (status == NX_LIVEUI_STATUS_CONNECTING)
		{
			item_add("Stop Signing In", "", !ui.pending, ACT_SIGN_OUT, 0);
		}
		else
		{
			item_add("Sign In", "", saved > 0, ACT_ACCOUNTS, 0);
			item_add("Create a New Account", "", 1, ACT_CREATE, 0);
			item_add("Add an Account from a PC", "", 1, ACT_IMPORT, 0);
		}
		break;
	case NX_LIVEUI_PAGE_ACCOUNTS:
		for (i = 0; i < ui.account_count; i++)
		{
			const struct account *account = &ui.accounts[i];
			int mine = account->used_by == (int)ui.user;

			if (mine)
				copy(value, sizeof(value), "signed in");
			else if (account->used_by >= 0)
				snprintf(value, sizeof(value), "Player %d has it", account->used_by + 1);
			else if (account->slot < 0)
				copy(value, sizeof(value), "from an older build");
			else
				value[0] = 0;
			item_add(account->gamertag, value, account->used_by < 0, ACT_SIGN_IN, i);
		}
		item_add("Create a New Account", "", 1, ACT_CREATE, 0);
		break;
	case NX_LIVEUI_PAGE_CONFIRM:
		snprintf(value, sizeof(value), "Create %s", ui.entry);
		item_add(value, "", 1, ACT_CONFIRM_CREATE, 0);
		item_add("Change the Name", "", 1, ACT_CHANGE_NAME, 0);
		break;
	case NX_LIVEUI_PAGE_IMPORT:
		for (i = 0; i < ui.import_count; i++)
			item_add(ui.imports[i].gamertag, ui.imports[i].where, 1, ACT_IMPORT_FILE, i);
		item_add("Look Again", "", 1, ACT_LOOK_AGAIN, 0);
		break;
	case NX_LIVEUI_PAGE_REMOVE:
		if (ui.remove_index >= 0 && ui.remove_index < ui.account_count)
		{
			snprintf(value, sizeof(value), "Remove %s", ui.accounts[ui.remove_index].gamertag);
			item_add(value, "", 1, ACT_CONFIRM_REMOVE, ui.remove_index);
		}
		item_add("Keep It", "", 1, ACT_KEEP, 0);
		break;
	case NX_LIVEUI_PAGE_MESSAGE:
		item_add("OK", "", 1, ACT_OK, 0);
		break;
	case NX_LIVEUI_PAGE_FRIENDS:
	case NX_LIVEUI_PAGE_RECENT:
	case NX_LIVEUI_PAGE_FOUND:
		for (i = 0; i < ui.friend_count; i++)
		{
			const port_live_friend *f = &ui.friends[i];
			const int here = in_lobby(f->xuid);

			item_add(f->gamertag, here ? "in your party" : f->reserved ? "invited" : f->online > 0 ? "online" :
				f->online ? "" : "offline", ui.page != NX_LIVEUI_PAGE_FRIENDS ||
				(!here && f->online && port_invite_current_lobby(NULL, NULL)), ACT_INVITE, i);
		}
		if (ui.page == NX_LIVEUI_PAGE_FOUND)
			item_add("Find Another Player", "", 1, ACT_FIND, 0);
		else
			item_add("Look Again", "", !ui.friends_reading, ACT_FRIENDS, ui.page);
		break;
	default:
		break;
	}
	/* the chosen item again (one that cannot be used just now too), else the nearest: on the first page, whose menu passes
	over what cannot be used, the nearest that can */
	for (i = 0; i < ui.item_count; i++)
	{
		if (ui.actions[i] == ui.selected_action && ui.args[i] == ui.selected_arg)
		{
			ui.selection = i;
			break;
		}
	}
	if (i == ui.item_count)
	{
		if (ui.selection >= ui.item_count)
			ui.selection = ui.item_count - 1;
		if (ui.selection < 0)
			ui.selection = 0;
		for (i = 0; ui.page == NX_LIVEUI_PAGE_HOME && i < ui.item_count && !ui.items[ui.selection].enabled; i++)
			ui.selection = (ui.selection + 1) % ui.item_count;
	}
	if (ui.item_count)
	{
		ui.selected_action = ui.actions[ui.selection];
		ui.selected_arg = ui.args[ui.selection];
	}
}

static void go(int page)
{
	ui.page = page;
	ui.page_us = now_us();
	ui.selection = 0;
	ui.selected_action = page == NX_LIVEUI_PAGE_HOME ? ui.home_action : ACT_NONE;
	ui.selected_arg = page == NX_LIVEUI_PAGE_HOME ? ui.home_arg : 0;
	build_items();
}

static void notice(int kind, const char *text)
{
	ui.notice_kind = kind;
	copy(ui.notice, sizeof(ui.notice), text);
}

static void message(int kind, const char *text, int back)
{
	notice(kind, text);
	ui.message_back = back;
	go(NX_LIVEUI_PAGE_MESSAGE);
}

/* ---------- opening and closing */

static void show_locked(unsigned long user)
{
	ui.showing = 1;
	ui.user = user;
	ui.for_signin = 0;
	ui.close_at_us = 0;
	ui.home_action = ACT_NONE;
	ui.last_buttons = 0xFFFF;           /* what is held now (the BACK and START that opened it) is not a press */
	ui.last_trigger = 0xFF;
	ui.held_dir = DIR_NONE;
}

/* closes the screen; a question of the game's is answered: with the text typed, or that there is none */
static void close_with(int accepted)
{
	struct xoverlapped *asked = ui.asked;
	const int signin = ui.for_signin;

	if (!ui.showing)
		return;
	ui.showing = 0;
	ui.for_signin = 0;
	ui.close_at_us = 0;
	ui.asked = NULL;
	if (asked && accepted)
	{
		unsigned long i;

		for (i = 0; i + 1 < ui.asked_capacity && ui.entry[i]; i++)
			ui.asked_result[i] = (unsigned char)ui.entry[i];
		ui.asked_result[i] = 0;
	}
	hold_input();
	/* (the game waits for the Guide it asked for to come and go: only now, or it asks again over the screen) */
	if (signin)
		port_xam_guide_pulse();
	if (asked)
	{
		/* (its event first read: the game may take the XOVERLAPPED back as soon as the result is there) */
		const HANDLE event = asked->event;
		char text[NX_LIVEUI_TEXT_MAX + 64];

		snprintf(text, sizeof(text), "the game's question: %s%s", accepted ? "answered with " : "cancelled",
			accepted ? ui.entry : "");
		asked->high = 0;
		asked->extended_error = accepted ? 0 : 0x800704C7UL;
		__atomic_store_n(&asked->result, accepted ? 0UL : (unsigned long)ERROR_CANCELLED, __ATOMIC_RELEASE);
		if (event)
			SetEvent(event);
		log_line(text);
	}
	else
		log_line("closed");
}

static void close_locked(void)
{
	close_with(0);
}

/* (no lock: reads the accounts' files) */
static int open_screen(unsigned long user, int for_signin)
{
	struct account list[ACCOUNTS_LISTED];
	int count, opened = 0;

	if (user >= PLAYERS)
		return 0;
	/* (the game's start menu, where the screen is, belongs to a player with a profile) */
	if (!port_profile_signed_in(user) && xbox_signin_controller(user))
		nx_liveui_player_signed_in(user);
	scan_accounts(list, &count);
	lock();
	if (!ui.showing)
	{
		char text[96];

		opened = 1;
		show_locked(user);
		ui.for_signin = for_signin;
		memcpy(ui.accounts, list, sizeof(list));
		ui.account_count = count;
		ui.notice[0] = 0;
		ui.notice_kind = NX_LIVEUI_NOTE_NONE;
		if (for_signin && player_status(user) == NX_LIVEUI_STATUS_SIGNED_OUT)
			notice(NX_LIVEUI_NOTE_INFO, count ? "Sign in to SlopBox Live to play online." :
				"Create a SlopBox Live account to play online. It takes a moment.");
		go(NX_LIVEUI_PAGE_HOME);
		snprintf(text, sizeof(text), "opened for player %lu%s (%d accounts kept)", user + 1,
			for_signin ? " by the game's sign-in request" : "", count);
		log_line(text);
	}
	unlock();
	return opened;
}

int nx_liveui_open_for_signin(unsigned long controller)
{
	return open_screen(controller, 1);
}

/* ---------- XAM's Guide hooks (port/sdk/xam/guide.h; xam.c XamInputGetState) */

int guide_button(unsigned long user)
{
	int closed = 0;

	/* (BACK and START, held now, are not the game's) */
	if (port_xam_guide_begin())
		port_xam_guide_end();
	lock();
	if (ui.showing && ui.user == user)
	{
		close_locked();
		closed = 1;
	}
	unlock();
	return closed || open_screen(user, 0);
}

int guide_showing(void)
{
	return ui.holding;
}

void guide_controller_lost(unsigned long user)
{
	if (!ui.showing)
		return;
	lock();
	if (ui.showing && ui.user == user)
		close_locked();
	unlock();
}

/* ---------- signing in (the server's answer comes on the Live worker) */

static const char *failure_text(const port_live_auth_result *result, const char *name, char *out, unsigned long size)
{
	char problem[160] = "";

	if (ui.problem[0] && now_us() - ui.problem_us < 60000000ULL)
		copy(problem, sizeof(problem), ui.problem);
	switch (result->status)
	{
	case PORT_LIVE_AUTH_GAMERTAG_TAKEN:
		snprintf(out, size, "%s is already taken on SlopBox Live. Choose another gamertag.", name);
		break;
	case PORT_LIVE_AUTH_INVALID_GAMERTAG:
		snprintf(out, size, "The server did not take %s as a gamertag (%s). Use 1 to 15 letters, digits or spaces.",
			name, result->detail);
		break;
	case PORT_LIVE_AUTH_TOKEN_REJECTED:
		snprintf(out, size, "SlopBox Live no longer accepts this console's key for %s (%s). If you made it on a PC, "
			"add it again from the PC's file.", name, result->detail);
		break;
	case PORT_LIVE_AUTH_RATE_LIMITED:
		snprintf(out, size, "SlopBox Live is busy (too many requests). Wait a minute and try again.");
		break;
	case PORT_LIVE_AUTH_UNREACHABLE:
		if (problem[0])
			snprintf(out, size, "Could not reach SlopBox Live: %s. Try again, or check the console's network "
				"settings.", problem);
		else
			snprintf(out, size, "Could not reach SlopBox Live. Check the network cable and the console's network "
				"settings, then try again.");
		break;
	case PORT_LIVE_AUTH_UPGRADE_REQUIRED:
		snprintf(out, size, "SlopBox Live wants a newer game: %s", result->detail);
		break;
	case PORT_LIVE_AUTH_STORAGE_ERROR:
		snprintf(out, size, "The account could not be saved on the hard disk: %s", result->detail);
		break;
	case PORT_LIVE_AUTH_PROFILE_HAS_ACCOUNT:
	case PORT_LIVE_AUTH_SERVER_ERROR:
	default:
		snprintf(out, size, "SlopBox Live could not sign you in: %s", result->detail[0] ? result->detail :
			"no reason given.");
		break;
	}
	return out;
}

static void toast_locked(const char *text)
{
	copy(ui.toast, sizeof(ui.toast), text);
}

/* ---------- the recent players (T:\sbl_recent.txt: the server, then a line each: XUID, space, gamertag) */

static void recent_load(void)
{
	char file[PATH_SIZE], text[FRIENDS_LISTED * 40 + 64], *line, *next;
	const char *server = server_name();
	int got, n = 0;

	if (ui.recent_loaded)
		return;
	ui.recent_loaded = 1;
	data_file("sbl_recent.txt", file);
	if (!file[0] || (got = live_host_read_file(file, text, sizeof(text) - 1)) <= 0)
		return;
	text[got] = 0;
	for (line = text; line && *line && n < FRIENDS_LISTED; line = next)
	{
		unsigned long long xuid = 0;
		char *p = line;

		if ((next = strchr(line, '\n')) != NULL)
			*next++ = 0;
		if (line == text)
		{
			if (strcmp(line, server) != 0)
				return;                 /* (another server's accounts) */
			continue;
		}
		for (; (*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'F'); p++)
			xuid = xuid << 4 | (unsigned long long)(*p <= '9' ? *p - '0' : *p - 'A' + 10);
		if (p != line + 16 || *p != ' ' || !p[1])
			continue;
		ui.recent[n].xuid = xuid;
		copy(ui.recent[n++].gamertag, sizeof(ui.recent[0].gamertag), p + 1);
	}
	ui.recent_count = n;
}

/* (the Live worker) */
static void recent_save_job(const void *data)
{
	char file[PATH_SIZE], text[FRIENDS_LISTED * 40 + 64];
	int i, n;

	(void)data;
	data_file("sbl_recent.txt", file);
	lock();
	n = snprintf(text, sizeof(text), "%s\n", server_name());
	for (i = 0; i < ui.recent_count; i++)
		n += snprintf(text + n, sizeof(text) - n, "%08lX%08lX %s\n", (unsigned long)(ui.recent[i].xuid >> 32),
			(unsigned long)ui.recent[i].xuid, ui.recent[i].gamertag);
	unlock();
	if (file[0])
		live_host_write_file(file, text, (unsigned int)n);
}

/* The game, once a UI update for each player of another console in the lobby who has an account. */
void port_recent_player(unsigned long long xuid, const unsigned short *name)
{
	char gamertag[16], text[64];
	const unsigned long long now = now_us();
	int i, met;

	if (!port_live_signed_in() || !xuid || !name || !name[0])
		return;
	narrow(gamertag, sizeof(gamertag), name);
	lock();
	recent_load();
	for (i = 0; i < ui.recent_count && ui.recent[i].xuid != xuid; i++)
		;
	met = i == ui.recent_count || !ui.recent[i].seen_us || now - ui.recent[i].seen_us > MET_AGAIN_US;
	if (met)
	{
		if (i == ui.recent_count && ui.recent_count < FRIENDS_LISTED)
			ui.recent_count++;
		if (i == FRIENDS_LISTED)
			i--;                        /* (the one met longest ago goes) */
		memmove(&ui.recent[1], &ui.recent[0], i * sizeof(ui.recent[0]));
		i = 0;
		ui.recent[0].xuid = xuid;
		copy(ui.recent[0].gamertag, sizeof(ui.recent[0].gamertag), gamertag);
	}
	ui.recent[i].seen_us = now;
	unlock();
	if (met)
	{
		snprintf(text, sizeof(text), "met %s", gamertag);
		log_line(text);
		port_live_post(recent_save_job, NULL, 0);
	}
}

/* ---------- friends and invites (HTTP: on the Live worker) */

/* a page of players: friends, those met lately, those found */
static int players_page(void)
{
	return ui.page == NX_LIVEUI_PAGE_FRIENDS || ui.page == NX_LIVEUI_PAGE_RECENT || ui.page == NX_LIVEUI_PAGE_FOUND;
}

/* a note of such a page's, while it is still there */
static void friends_note(int kind, const char *text)
{
	if (ui.showing && players_page())
		notice(kind, text);
}

static port_live_friend answer[FRIENDS_LISTED];     /* the server's (the worker runs one job at a time) */

static void friends_job(const void *data)
{
	unsigned int count = 0;
	const int result = port_live_friends(answer, FRIENDS_LISTED, &count);
	char text[64];
	int i, j;

	(void)data;
	lock();
	ui.friends_reading = 0;
	if (ui.page == NX_LIVEUI_PAGE_RECENT)
	{
		/* those who are friends too: whether they are online */
		for (i = 0; i < ui.friend_count; i++)
		{
			for (j = 0; result == 0 && j < (int)count; j++)
			{
				if (answer[j].xuid == ui.friends[i].xuid)
					ui.friends[i].online = answer[j].online;
			}
		}
	}
	if (ui.page == NX_LIVEUI_PAGE_FRIENDS)
	{
		ui.friend_count = result == 0 ? (int)count : 0;
		memcpy(ui.friends, answer, sizeof(answer[0]) * ui.friend_count);
		ui.selection = 0;               /* the first friend, not "Look Again" */
		ui.selected_action = ACT_NONE;
		friends_note(result ? NX_LIVEUI_NOTE_ERROR : NX_LIVEUI_NOTE_INFO,
			result == PORT_LIVE_UNSUPPORTED ? "This server keeps no friends list." :
			result ? "The friends list could not be read: SlopBox Live did not answer." :
			count ? "" : "No friends yet.");
	}
	i = ui.page == NX_LIVEUI_PAGE_RECENT ? ui.friend_count : -1;
	unlock();
	if (i >= 0)
		snprintf(text, sizeof(text), "recent players: %d; friends: %u (result %d)", i, count, result);
	else
		snprintf(text, sizeof(text), "friends: %u (result %d)", count, result);
	log_line(text);
}

/* the players of a name (data) */
static void find_job(const void *data)
{
	const char *name = data;
	unsigned int count = 0;
	const int result = port_live_find_players(name, answer, FRIENDS_LISTED, &count);
	char text[160];

	if (result)
		copy(text, sizeof(text), result == PORT_LIVE_UNSUPPORTED ? "This server has no search for players." :
			"The players could not be searched: SlopBox Live did not answer.");
	else if (!count)
		snprintf(text, sizeof(text), "Nobody on SlopBox Live is called %s.", name);
	else
		copy(text, sizeof(text), count < FRIENDS_LISTED ? "" : "There are more. Type more of the name to find them.");
	lock();
	if (ui.page == NX_LIVEUI_PAGE_FOUND)
	{
		ui.friend_count = (int)count;
		memcpy(ui.friends, answer, sizeof(answer[0]) * count);
		ui.selection = 0;
		ui.selected_action = ACT_NONE;
		friends_note(result ? NX_LIVEUI_NOTE_ERROR : NX_LIVEUI_NOTE_INFO, text);
	}
	unlock();
	snprintf(text, sizeof(text), "players called %s: %u (result %d), the first %s", name, count, result,
		count ? answer[0].gamertag : "none");
	log_line(text);
}

/* a player found has no XUID yet: their page on the website has it */
static int known(port_live_friend *who)
{
	return who->xuid ? 0 : port_live_player_xuid(who->gamertag, &who->xuid);
}

static void add_job(const void *data)
{
	port_live_friend who = *(const port_live_friend *)data;
	unsigned int count = 0, i;
	char text[160], detail[96] = "";
	int result = known(&who);

	if (result == 0)
		result = port_live_friend_add(who.xuid, who.gamertag, detail, sizeof(detail));
	if (result == 0)
	{
		/* added at once, or asked first: the list tells */
		port_live_friends(answer, FRIENDS_LISTED, &count);
		for (i = 0; i < count && answer[i].xuid != who.xuid; i++)
			;
		snprintf(text, sizeof(text), i < count ? "%s is on your friends list now." :
			"SlopBox Live took your friend request to %s.", who.gamertag);
	}
	else if (result == PORT_LIVE_REFUSED)
		snprintf(text, sizeof(text), "SlopBox Live did not add %s: %s", who.gamertag, detail[0] ? detail :
			"no reason given.");
	else
		snprintf(text, sizeof(text), "%s was not added: SlopBox Live did not answer.", who.gamertag);
	lock();
	friends_note(result ? NX_LIVEUI_NOTE_ERROR : NX_LIVEUI_NOTE_GOOD, text);
	unlock();
	log_line(text);
}

static void invite_job(const void *data)
{
	port_live_friend who = *(const port_live_friend *)data, *to = &who;
	port_invite_lobby lobby;
	const char *why = "";
	const int lobby_there = port_invite_current_lobby(&lobby, &why);
	int result = lobby_there ? known(to) : -1;
	char text[160];
	int i;

	if (result == 0)
		result = port_live_invite_send(to->xuid, lobby.session, lobby.session_class);
	if (result == 0)
		snprintf(text, sizeof(text), "Invited %s to your party.", to->gamertag);
	else if (result == PORT_LIVE_REFUSED)
		snprintf(text, sizeof(text), "SlopBox Live did not take the invite to %s. It may want you to be friends first.",
			to->gamertag);
	else
		copy(text, sizeof(text), !lobby_there ? why : result == PORT_LIVE_UNSUPPORTED ?
			"This server delivers no invites." : "The invite was not sent: SlopBox Live did not answer.");
	lock();
	for (i = 0; i < ui.friend_count && result == 0; i++)
		ui.friends[i].reserved |= same_name(ui.friends[i].gamertag, to->gamertag);
	friends_note(result ? NX_LIVEUI_NOTE_ERROR : NX_LIVEUI_NOTE_GOOD, text);
	unlock();
	log_line(text);
}

struct join
{
	port_invite invite;
	unsigned int user;
	int accept;
};

/* (the screen is closed: the game gets the accepted invite as from the Xbox 360's Guide, and joins the party) */
static void join_job(const void *data)
{
	const struct join *join = data;
	const int error = join->accept ? port_invite_accept(join->user, &join->invite) : PORT_INVITE_OK;
	char text[96];

	if (!join->accept || error != PORT_INVITE_OK)
		port_invite_answered(join->invite.id, 0);
	snprintf(text, sizeof(text), "player %u %s %s's invite%s%s", join->user + 1, join->accept ? "accepted" : "declined",
		join->invite.inviter, error ? ": " : "", port_invite_error_message(error));
	log_line(text);
	if (error != PORT_INVITE_OK)
	{
		lock();
		toast_locked(port_invite_error_message(error));
		unlock();
	}
}

/* the Guide's toasts (port/sdk/xam/guide_ingame.h): an invite came (invite.c) */
int guide_toast_post(int kind, const char *title, const char *text, const char *detail, const char *hint)
{
	(void)kind, (void)title, (void)detail, (void)hint;
	lock();
	snprintf(ui.toast, sizeof(ui.toast), "%s. Hold BACK, press START.", text);
	unlock();
	return 1;
}

/* the Live worker: the server answered (or did not). context: the screen's attempt number times 2, plus 1 when it
makes an account; 0 for a chosen account taken up at a profile's sign-in */
static void connect_done(unsigned int user, unsigned int generation, void *context)
{
	port_live_auth_result result;
	const unsigned long cookie = (unsigned long)context, attempt = cookie >> 1;
	int current, ok, mine, created = (int)(cookie & 1);
	char text[200], name[32], path[PATH_SIZE];

	memset(&result, 0, sizeof(result));
	current = port_live_user_auth_result(user, generation, &result);
	ok = current && (result.status == PORT_LIVE_AUTH_OK || result.status == PORT_LIVE_AUTH_RENAMED_SUFFIX);
	lock();
	mine = attempt != 0 && ui.pending && ui.pending_user == user && ui.attempts == attempt;
	if (mine)
	{
		ui.pending = 0;
		copy(name, sizeof(name), ui.pending_name);
		copy(path, sizeof(path), ui.pending_path);
	}
	else
	{
		copy(name, sizeof(name), ok ? port_live_user_gamertag(user) : "the chosen account");
		path[0] = 0;
	}
	unlock();
	if (ok && mine)
		write_choice(user, path);   /* this controller resumes it at the next start */
	snprintf(text, sizeof(text), "player %u: %s %s: %s (%d) %s", user + 1, created ? "creating" : "signing in as",
		name, ok ? "done" : current ? "failed" : "superseded", (int)result.status, result.detail);
	log_line(text);
	if (ok)
		port_xam_signin_changed(1UL << user);

	lock();
	if (mine)
		ui.quiet[user] = 0;
	if (current)
		ui.watched[user] = ok ? 2 : 0;  /* (the view's watcher has nothing more to say about it) */
	if (mine && ui.showing && ui.user == user && ui.page == NX_LIVEUI_PAGE_WORKING)
	{
		if (ok)
		{
			const char *gamertag = port_live_user_gamertag(user);

			if (result.status == PORT_LIVE_AUTH_RENAMED_SUFFIX)
				snprintf(text, sizeof(text), "%s was taken, so the server named your account %s. You are signed in.",
					name, gamertag);
			else if (created)
				snprintf(text, sizeof(text), "Your account %s is ready. You are signed in to SlopBox Live.", gamertag);
			else
				snprintf(text, sizeof(text), "Signed in to SlopBox Live as %s.", gamertag);
			notice(NX_LIVEUI_NOTE_GOOD, text);
			go(NX_LIVEUI_PAGE_HOME);
			if (ui.for_signin)
				ui.close_at_us = now_us() + CLOSE_AFTER_SIGNIN_US;
		}
		else if (!current)
		{
			notice(NX_LIVEUI_NOTE_INFO, "Stopped.");
			go(NX_LIVEUI_PAGE_HOME);
		}
		else if (result.status == PORT_LIVE_AUTH_GAMERTAG_TAKEN && created)
		{
			/* (one line over the keyboard) */
			snprintf(text, sizeof(text), "%s is taken. Try another gamertag.", name);
			notice(NX_LIVEUI_NOTE_ERROR, text);
			ui.page = NX_LIVEUI_PAGE_KEYBOARD;
			ui.page_us = now_us();
			ui.item_count = 0;
		}
		else
		{
			failure_text(&result, name, text, sizeof(text));
			message(NX_LIVEUI_NOTE_ERROR, text, created ? NX_LIVEUI_PAGE_CONFIRM : NX_LIVEUI_PAGE_ACCOUNTS);
		}
	}
	else if (current)
	{
		/* (the screen closed meanwhile, or it was a sign-in of its own at a profile's sign-in) */
		if (ok)
			snprintf(text, sizeof(text), "Player %u signed in to SlopBox Live as %s", user + 1,
				port_live_user_gamertag(user));
		else
			snprintf(text, sizeof(text), "Player %u: SlopBox Live sign-in failed. Hold BACK, press START.", user + 1);
		toast_locked(text);
	}
	unlock();
}

/* starts a sign-in with the account at path as gamertag; the page shows "working". (no lock: may sign the player in to
a profile and read files) */
static void start_signin(unsigned long user, const char *gamertag, const char *path, int create)
{
	port_profile_user_info profile;
	unsigned int generation;
	unsigned long attempt;
	char text[160];
	int started;

	if (!port_profile_signed_in(user))
		xbox_signin_controller(user);
	if (!port_profile_user(user, &profile) || profile.kind != PORT_SIGNIN_PROFILE)
	{
		lock();
		message(NX_LIVEUI_NOTE_ERROR, "This controller's player could not sign in to a profile on the console.",
			NX_LIVEUI_PAGE_HOME);
		unlock();
		return;
	}
	/* a sign-in or an account already there gives way to this one */
	if (port_live_user_signed_in((unsigned int)user) || port_live_user_connecting((unsigned int)user))
	{
		port_live_sign_out(user);
		port_xam_signin_changed(1UL << user);
	}
	lock();
	attempt = ++ui.attempts;
	ui.pending = 1;
	ui.pending_create = create;
	ui.pending_user = user;
	ui.quiet[user] = 1;
	copy(ui.pending_name, sizeof(ui.pending_name), gamertag);
	copy(ui.pending_path, sizeof(ui.pending_path), path);
	snprintf(ui.working, sizeof(ui.working), create ? "Creating %s on SlopBox Live" : "Signing in as %s", gamertag);
	ui.notice[0] = 0;
	ui.notice_kind = NX_LIVEUI_NOTE_NONE;
	go(NX_LIVEUI_PAGE_WORKING);
	ui.problem[0] = 0;
	ui.problem_strength = 0;
	unlock();

	generation = port_live_user_generation((unsigned int)user);
	started = port_live_xbox_connect((unsigned int)user, profile.name, gamertag, path, &generation, connect_done,
		(void *)((attempt << 1) | (unsigned long)(create != 0))) == 0;
	snprintf(text, sizeof(text), "player %lu: %s %s (%s)%s", user + 1, create ? "creating" : "signing in as", gamertag,
		path, started ? "" : ": could not start");
	log_line(text);
	if (!started)
	{
		lock();
		if (ui.pending && ui.attempts == attempt)
		{
			ui.pending = 0;
			ui.quiet[user] = 0;
			message(NX_LIVEUI_NOTE_ERROR, "The sign-in could not start. Try again in a moment.", NX_LIVEUI_PAGE_HOME);
		}
		unlock();
	}
}

void nx_liveui_player_signed_in(unsigned long controller)
{
	char path[PATH_SIZE], gamertag[32];

	if (controller >= PLAYERS || !port_live_enabled() || port_live_user_signed_in((unsigned int)controller) ||
		port_live_user_connecting((unsigned int)controller))
		return;
	read_choice(controller, path);
	if (!path[0] || !port_live_xbox_account_info(path, gamertag, sizeof(gamertag)))
		return;
	{
		port_profile_user_info profile;
		unsigned int generation = port_live_user_generation((unsigned int)controller);
		char text[160];

		if (!port_profile_user(controller, &profile) || profile.kind != PORT_SIGNIN_PROFILE)
			return;
		lock();
		ui.quiet[controller] = 0;
		unlock();
		snprintf(text, sizeof(text), "player %lu signed in to a profile: resuming %s (%s)", controller + 1, gamertag,
			path);
		log_line(text);
		port_live_xbox_connect((unsigned int)controller, profile.name, gamertag, path, &generation, connect_done, 0);
	}
}

/* ---------- the controller (the main loop's thread) */

static void sound(int which)
{
	ui.sound = which + 1;
}

static int key_at(int row, int column)
{
	int i;

	for (i = 0; i < NX_LIVEUI_KEY_COUNT; i++)
	{
		const struct nx_liveui_key *key = &nx_liveui_keys[i];

		if (key->row == row && column >= key->column && column < key->column + key->span)
			return i;
	}
	return -1;
}

static void keyboard_move(int dir)
{
	const struct nx_liveui_key *key = &nx_liveui_keys[ui.key];
	int row = key->row, column, next;

	switch (dir)
	{
	case DIR_LEFT:
		column = key->column == 0 ? NX_LIVEUI_KEY_COLUMNS - 1 : key->column - 1;
		next = key_at(row, column);
		ui.goal_column = nx_liveui_keys[next].column;
		break;
	case DIR_RIGHT:
		column = key->column + key->span >= NX_LIVEUI_KEY_COLUMNS ? 0 : key->column + key->span;
		next = key_at(row, column);
		ui.goal_column = nx_liveui_keys[next].column;
		break;
	case DIR_UP:
	case DIR_DOWN:
		row = (row + (dir == DIR_DOWN ? 1 : NX_LIVEUI_KEY_ROWS - 1)) % NX_LIVEUI_KEY_ROWS;
		/* the column it was going along, as far as the wide keys allow */
		if (ui.goal_column < key->column || ui.goal_column >= key->column + key->span)
			ui.goal_column = key->column;
		next = key_at(row, ui.goal_column);
		break;
	default:
		return;
	}
	if (next >= 0)
		ui.key = next;
	sound(dir == DIR_LEFT || dir == DIR_RIGHT ? NX_LIVEUI_SOUND_HORIZONTAL : NX_LIVEUI_SOUND_VERTICAL);
}

static void entry_add(char c)
{
	int n;

	if (ui.marked)
		ui.entry[0] = 0;
	ui.marked = 0;
	n = (int)strlen(ui.entry);
	if (n >= ui.limit)
	{
		notice(NX_LIVEUI_NOTE_INFO, ui.asked ? "There is no more room. X deletes a character." :
			"A gamertag has at most 15 characters.");
		return;
	}
	if (c == ' ' && (n == 0 || ui.entry[n - 1] == ' '))
		return;
	if (c >= 'A' && c <= 'Z' && !ui.caps)
		c = (char)(c + 32);
	ui.entry[n] = c;
	ui.entry[n + 1] = 0;
	/* a capital to start a word, small letters after it */
	ui.caps = c == ' ' || ui.asked_tag;
	if (ui.notice_kind == NX_LIVEUI_NOTE_INFO || ui.asked_tag)
		ui.notice[0] = 0;
}

static void entry_delete(void)
{
	int n = ui.marked ? 1 : (int)strlen(ui.entry);

	if (n)
		ui.entry[n - 1] = 0;
	ui.marked = 0;
	if (ui.notice_kind == NX_LIVEUI_NOTE_INFO || ui.asked_tag)
		ui.notice[0] = 0;
	ui.caps = n <= 1 || ui.entry[n - 2] == ' ' || ui.asked_tag;
}

/* the work an action needs outside the lock */
enum { WORK_NONE, WORK_SIGN_IN, WORK_CREATE, WORK_IMPORT, WORK_SCAN_IMPORTS, WORK_SIGN_OUT, WORK_REMOVE,
	WORK_RESCAN, WORK_FRIENDS, WORK_FIND, WORK_ADD, WORK_INVITE, WORK_JOIN };

struct work
{
	int kind;
	unsigned long user;
	char gamertag[32], path[PATH_SIZE], from[PATH_SIZE];
	int slot;
	port_live_friend friend_;
	struct join join;
};

static void keyboard_refuse(const char *why)
{
	notice(NX_LIVEUI_NOTE_ERROR, why);
	sound(NX_LIVEUI_SOUND_ERROR);
}

/* what pressing A on the keyboard's DONE does: trims the name and asks to confirm, or looks for the player */
static void keyboard_done(struct work *work)
{
	int n = (int)strlen(ui.entry);

	while (n && ui.entry[n - 1] == ' ')
		ui.entry[--n] = 0;
	if (ui.asked)
	{
		/* (c_player_profile_interface::is_service_tag_validly_formatted; the game itself refuses the reserved ones) */
		if (ui.asked_tag && !(n == 3 && ui.entry[0] >= 'A' && ui.entry[0] <= 'Z' && ui.entry[1] >= '0' &&
			ui.entry[1] <= '9' && ui.entry[2] >= '0' && ui.entry[2] <= '9'))
			keyboard_refuse("It must be a letter and two digits, for example A73.");
		else
			close_with(1);
		return;
	}
	if (!n)
	{
		keyboard_refuse("Type a gamertag first.");
		return;
	}
	if (ui.finding)
	{
		char text[64];

		snprintf(text, sizeof(text), "Looking for %s...", ui.entry);
		ui.friend_count = 0;
		go(NX_LIVEUI_PAGE_FOUND);
		notice(NX_LIVEUI_NOTE_INFO, text);
		work->kind = WORK_FIND;
		copy(work->gamertag, sizeof(work->gamertag), ui.entry);
		return;
	}
	notice(NX_LIVEUI_NOTE_INFO, "");
	ui.notice_kind = NX_LIVEUI_NOTE_NONE;
	go(NX_LIVEUI_PAGE_CONFIRM);
}

static void keyboard_start(void)
{
	ui.entry[0] = 0;
	ui.limit = NX_LIVEUI_GAMERTAG_MAX;
	ui.asked_tag = ui.marked = ui.finding = 0;
	ui.caps = 1;
	ui.key = 0;
	ui.goal_column = 0;
	ui.notice[0] = 0;
	ui.notice_kind = NX_LIVEUI_NOTE_NONE;
	ui.page = NX_LIVEUI_PAGE_KEYBOARD;
	ui.page_us = now_us();
	ui.item_count = 0;
}

#define VKBD_HIGHLIGHT_TEXT 0x20000000UL

/* The guide's keyboard, for a text the game asks for: the same keyboard. As on the Xbox 360 it answers "pending" at
once, and the text comes through the XOVERLAPPED when the player is done (ERROR_CANCELLED if they back out). */
unsigned long XShowKeyboardUI(unsigned long user, unsigned long flags, const unsigned short *text,
	const unsigned short *title, const unsigned short *description, unsigned short *result, unsigned long capacity,
	struct xoverlapped *overlapped)
{
	char line[160];

	if (user == 0xFF)
		user = port_xam_last_used_controller();
	if (user >= PLAYERS || !result || !capacity || !overlapped)
		return ERROR_INVALID_PARAMETER;
	lock();
	if (ui.showing || !port_xam_guide_begin())
	{
		unlock();
		return ERROR_ACCESS_DENIED;
	}
	ui.holding = 1;
	show_locked(user);
	keyboard_start();
	ui.limit = capacity - 1 < NX_LIVEUI_TEXT_MAX ? (int)capacity - 1 : NX_LIVEUI_TEXT_MAX;
	narrow(ui.entry, (unsigned long)ui.limit + 1, text);
	ui.marked = ui.entry[0] && (flags & VKBD_HIGHLIGHT_TEXT);
	ui.asked_tag = ui.limit == 3;       /* (the one text of three characters the game asks for) */
	ui.caps = !ui.entry[0] || ui.marked || ui.asked_tag;
	narrow(ui.asked_title, sizeof(ui.asked_title), title);
	if (ui.asked_tag)
		copy(ui.asked_text, sizeof(ui.asked_text), "One letter, then two digits: A73 or L18");
	else
		narrow(ui.asked_text, sizeof(ui.asked_text), description);
	ui.asked_result = result;
	ui.asked_capacity = capacity;
	result[0] = 0;
	overlapped->high = overlapped->extended_error = 0;
	overlapped->result = ERROR_IO_PENDING;
	ui.asked = overlapped;
	snprintf(line, sizeof(line), "the game asks player %lu for a text of %d: %s (now \"%.40s\")", user + 1, ui.limit,
		ui.asked_title, ui.entry);
	unlock();
	log_line(line);
	return ERROR_IO_PENDING;
}

/* B: one page back */
static void back(void)
{
	switch (ui.page)
	{
	case NX_LIVEUI_PAGE_HOME:
		close_locked();
		break;
	case NX_LIVEUI_PAGE_KEYBOARD:
		ui.notice[0] = 0;
		if (ui.asked)
			close_locked();
		else
			go(NX_LIVEUI_PAGE_HOME);
		break;
	case NX_LIVEUI_PAGE_CONFIRM:
		ui.page = NX_LIVEUI_PAGE_KEYBOARD;
		ui.page_us = now_us();
		ui.item_count = 0;
		break;
	case NX_LIVEUI_PAGE_REMOVE:
		ui.notice[0] = 0;
		go(NX_LIVEUI_PAGE_ACCOUNTS);
		break;
	case NX_LIVEUI_PAGE_MESSAGE:
		ui.notice[0] = 0;
		if (ui.message_back == NX_LIVEUI_PAGE_CONFIRM)
			go(NX_LIVEUI_PAGE_CONFIRM);
		else
			go(ui.message_back == NX_LIVEUI_PAGE_ACCOUNTS && ui.account_count ? NX_LIVEUI_PAGE_ACCOUNTS :
				NX_LIVEUI_PAGE_HOME);
		break;
	case NX_LIVEUI_PAGE_WORKING:
		break;
	default:
		ui.notice[0] = 0;
		go(NX_LIVEUI_PAGE_HOME);
		break;
	}
}

/* the friends page, its list being read; or the recent players', who is online being asked */
static void friends_start(struct work *work, int page)
{
	int i;

	ui.friend_count = 0;
	if (page == NX_LIVEUI_PAGE_RECENT)
	{
		recent_load();
		for (i = 0; i < ui.recent_count; i++)
		{
			ui.friends[i].xuid = ui.recent[i].xuid;
			copy(ui.friends[i].gamertag, sizeof(ui.friends[i].gamertag), ui.recent[i].gamertag);
			ui.friends[i].online = -1;
			ui.friends[i].reserved = 0;
		}
		ui.friend_count = ui.recent_count;
	}
	go(page);
	notice(NX_LIVEUI_NOTE_INFO, page == NX_LIVEUI_PAGE_FRIENDS ? "Reading the friends list..." :
		ui.recent_count ? "" : "Nobody yet. The players you meet in a lobby or a game are kept here.");
	if (!ui.friends_reading)
	{
		ui.friends_reading = 1;
		work->kind = WORK_FRIENDS;
	}
}

/* an invite taken or declined: it leaves the list at once, the server hears of it from the worker */
static void answer_invite(struct work *work, int arg, int accept)
{
	if (arg < 0 || arg >= ui.invite_count)
		return;
	work->kind = WORK_JOIN;
	work->join.invite = ui.invites[ui.invite_count - 1 - arg];
	work->join.user = (unsigned int)ui.user;
	work->join.accept = accept;
	if (accept)
		close_locked();
}

/* a player of the page's list invited, or added to the friends */
static void about_player(struct work *work, int kind, int arg)
{
	char text[96];

	if (arg < 0 || arg >= ui.friend_count)
		return;
	if (kind == WORK_INVITE && in_lobby(ui.friends[arg].xuid))
	{
		snprintf(text, sizeof(text), "%s is in your party.", ui.friends[arg].gamertag);
		notice(NX_LIVEUI_NOTE_INFO, text);
		return;
	}
	work->kind = kind;
	work->friend_ = ui.friends[arg];
	snprintf(text, sizeof(text), kind == WORK_ADD ? "Adding %s to your friends..." : "Inviting %s...",
		work->friend_.gamertag);
	notice(NX_LIVEUI_NOTE_INFO, text);
}

static void choose(struct work *work)
{
	int action, arg;

	if (!ui.item_count || !ui.items[ui.selection].enabled)
		return;
	action = ui.actions[ui.selection];
	arg = ui.args[ui.selection];
	if (ui.page == NX_LIVEUI_PAGE_HOME)
	{
		ui.home_action = action;
		ui.home_arg = arg;
	}
	switch (action)
	{
	case ACT_CLOSE:
		close_locked();
		break;
	case ACT_ACCOUNTS:
		ui.notice[0] = 0;
		go(NX_LIVEUI_PAGE_ACCOUNTS);
		break;
	case ACT_CREATE:
		keyboard_start();
		break;
	case ACT_IMPORT:
		work->kind = WORK_SCAN_IMPORTS;
		break;
	case ACT_LOOK_AGAIN:
		work->kind = WORK_SCAN_IMPORTS;
		break;
	case ACT_SIGN_OUT:
		work->kind = WORK_SIGN_OUT;
		work->user = ui.user;
		break;
	case ACT_SIGN_IN:
		if (arg >= 0 && arg < ui.account_count)
		{
			work->kind = WORK_SIGN_IN;
			work->user = ui.user;
			copy(work->gamertag, sizeof(work->gamertag), ui.accounts[arg].gamertag);
			copy(work->path, sizeof(work->path), ui.accounts[arg].path);
		}
		break;
	case ACT_IMPORT_FILE:
		if (arg >= 0 && arg < ui.import_count)
		{
			work->kind = WORK_IMPORT;
			work->user = ui.user;
			copy(work->gamertag, sizeof(work->gamertag), ui.imports[arg].gamertag);
			copy(work->from, sizeof(work->from), ui.imports[arg].path);
		}
		break;
	case ACT_CONFIRM_CREATE:
		work->kind = WORK_CREATE;
		work->user = ui.user;
		copy(work->gamertag, sizeof(work->gamertag), ui.entry);
		break;
	case ACT_CHANGE_NAME:
		ui.page = NX_LIVEUI_PAGE_KEYBOARD;
		ui.page_us = now_us();
		ui.item_count = 0;
		break;
	case ACT_CONFIRM_REMOVE:
		if (arg >= 0 && arg < ui.account_count)
		{
			work->kind = WORK_REMOVE;
			work->user = ui.user;
			copy(work->gamertag, sizeof(work->gamertag), ui.accounts[arg].gamertag);
			copy(work->path, sizeof(work->path), ui.accounts[arg].path);
			work->slot = ui.accounts[arg].used_by;
		}
		break;
	case ACT_KEEP:
		ui.notice[0] = 0;
		go(NX_LIVEUI_PAGE_ACCOUNTS);
		break;
	case ACT_OK:
		back();
		break;
	case ACT_FRIENDS:
		friends_start(work, arg);
		break;
	case ACT_FIND:
		keyboard_start();
		ui.finding = 1;
		break;
	case ACT_INVITE:
		about_player(work, WORK_INVITE, arg);
		break;
	case ACT_JOIN:
		answer_invite(work, arg, 1);
		break;
	default:
		break;
	}
}

static void keyboard_press(struct work *work)
{
	char code = nx_liveui_keys[ui.key].code;

	switch (code)
	{
	case NX_LIVEUI_KEY_DELETE:
		entry_delete();
		break;
	case NX_LIVEUI_KEY_CAPS:
		ui.caps = !ui.caps;
		break;
	case NX_LIVEUI_KEY_CANCEL:
		back();
		break;
	case NX_LIVEUI_KEY_DONE:
		keyboard_done(work);
		break;
	default:
		entry_add(code);
		break;
	}
}

/* the work, outside the lock (files, the profile, the Live client) */
static void do_work(const struct work *work)
{
	char text[200];

	switch (work->kind)
	{
	case WORK_SIGN_IN:
		start_signin(work->user, work->gamertag, work->path, 0);
		break;
	case WORK_FRIENDS:
		port_live_post(friends_job, NULL, 0);
		break;
	case WORK_FIND:
		port_live_post(find_job, work->gamertag, sizeof(work->gamertag));
		break;
	case WORK_ADD:
		port_live_post(add_job, &work->friend_, sizeof(work->friend_));
		break;
	case WORK_INVITE:
		port_live_post(invite_job, &work->friend_, sizeof(work->friend_));
		break;
	case WORK_JOIN:
		port_live_post(join_job, &work->join, sizeof(work->join));
		break;
	case WORK_CREATE:
	{
		char path[PATH_SIZE];
		struct account list[ACCOUNTS_LISTED];
		int count, i;

		/* a name this console keeps already: that account, not a new one */
		scan_accounts(list, &count);
		for (i = 0; i < count; i++)
		{
			if (same_name(list[i].gamertag, work->gamertag) && list[i].used_by < 0)
			{
				start_signin(work->user, list[i].gamertag, list[i].path, 0);
				return;
			}
		}
		if (free_slot(path) < 0)
		{
			lock();
			message(NX_LIVEUI_NOTE_ERROR, "This console keeps 8 accounts at most. Remove one (Sign in, then X) and "
				"try again.", NX_LIVEUI_PAGE_HOME);
			unlock();
			return;
		}
		start_signin(work->user, work->gamertag, path, 1);
		break;
	}
	case WORK_IMPORT:
	{
		char path[PATH_SIZE];
		struct account list[ACCOUNTS_LISTED];
		int count, i;

		scan_accounts(list, &count);
		for (i = 0; i < count; i++)
		{
			if (same_name(list[i].gamertag, work->gamertag))
			{
				if (list[i].used_by >= 0 && list[i].used_by != (int)work->user)
				{
					snprintf(text, sizeof(text), "Player %d is signed in as %s already.", list[i].used_by + 1,
						list[i].gamertag);
					lock();
					message(NX_LIVEUI_NOTE_ERROR, text, NX_LIVEUI_PAGE_HOME);
					unlock();
					return;
				}
				start_signin(work->user, list[i].gamertag, list[i].path, 0);
				return;
			}
		}
		if (free_slot(path) < 0 || !port_live_xbox_account_copy(work->from, path))
		{
			lock();
			message(NX_LIVEUI_NOTE_ERROR, path[0] ? "The account file could not be copied to the hard disk." :
				"This console keeps 8 accounts at most. Remove one first.", NX_LIVEUI_PAGE_HOME);
			unlock();
			return;
		}
		snprintf(text, sizeof(text), "copied the account %s from %s to %s", work->gamertag, work->from, path);
		log_line(text);
		start_signin(work->user, work->gamertag, path, 0);
		break;
	}
	case WORK_SCAN_IMPORTS:
	{
		struct account list[IMPORTS_LISTED];
		int count;

		scan_imports(list, &count);
		lock();
		memcpy(ui.imports, list, sizeof(list));
		ui.import_count = count;
		notice(NX_LIVEUI_NOTE_INFO, count ? "Choose your account. A copy stays on this console's hard disk." :
			"No account file found. On your PC, find live_account*.json in the Halo 3 port's data folder "
			"(%LOCALAPPDATA%\\halo3 or ~/.local/share/halo3) and copy it to E:\\ or the game's folder by FTP.");
		go(NX_LIVEUI_PAGE_IMPORT);
		unlock();
		break;
	}
	case WORK_SIGN_OUT:
	{
		char gamertag[32];

		copy(gamertag, sizeof(gamertag), port_live_user_gamertag((unsigned int)work->user));
		port_live_sign_out(work->user);
		write_choice(work->user, "");
		port_xam_signin_changed(1UL << work->user);
		snprintf(text, sizeof(text), "player %lu signed out%s%s", work->user + 1, gamertag[0] ? " of " : "",
			gamertag);
		log_line(text);
		{
			struct account list[ACCOUNTS_LISTED];
			int count;

			scan_accounts(list, &count);
			lock();
			memcpy(ui.accounts, list, sizeof(list));
			ui.account_count = count;
			ui.pending = 0;
			notice(NX_LIVEUI_NOTE_INFO, "Signed out. This controller stays signed out of SlopBox Live until you sign "
				"in again.");
			go(NX_LIVEUI_PAGE_HOME);
			unlock();
		}
		break;
	}
	case WORK_REMOVE:
	{
		unsigned long user;
		char choice[PATH_SIZE];

		if (work->slot >= 0)
		{
			port_live_sign_out((unsigned long)work->slot);
			port_xam_signin_changed(1UL << work->slot);
		}
		for (user = 0; user < PLAYERS; user++)
		{
			read_choice(user, choice);
			if (choice[0] && same_name(choice, work->path))
				write_choice(user, "");
		}
		live_host_delete_file(work->path);
		snprintf(text, sizeof(text), "removed %s (%s)", work->gamertag, work->path);
		log_line(text);
	}
		/* fall through: the list again */
	case WORK_RESCAN:
	{
		struct account list[ACCOUNTS_LISTED];
		int count;

		scan_accounts(list, &count);
		lock();
		memcpy(ui.accounts, list, sizeof(list));
		ui.account_count = count;
		if (work->kind == WORK_REMOVE)
		{
			snprintf(text, sizeof(text), "%s was removed from this console.", work->gamertag);
			notice(NX_LIVEUI_NOTE_INFO, text);
			go(count ? NX_LIVEUI_PAGE_ACCOUNTS : NX_LIVEUI_PAGE_HOME);
		}
		else
			build_items();
		unlock();
		break;
	}
	default:
		break;
	}
}

void guide_controller(unsigned long user, unsigned short buttons, unsigned char left_trigger,
	unsigned char right_trigger, short thumb_lx, short thumb_ly)
{
	struct work work;
	unsigned short pressed;
	unsigned long long now, since;
	int dir = DIR_NONE, fire = 0, trigger_pressed;

	(void)right_trigger;
	if (!ui.showing || user != ui.user)
		return;
	memset(&work, 0, sizeof(work));
	now = now_us();
	lock();
	if (!ui.showing || user != ui.user)
	{
		unlock();
		return;
	}
	/* the buttons: a press is a button down now that was up before */
	pressed = (unsigned short)(buttons & ~ui.last_buttons);
	ui.last_buttons = buttons;
	trigger_pressed = left_trigger > 96 && ui.last_trigger <= 96;
	ui.last_trigger = left_trigger > 96 ? left_trigger : (left_trigger < 48 ? 0 : ui.last_trigger);
	/* the directions: the pad or the left stick, repeating while held */
	if ((buttons & PORT_XINPUT_DPAD_UP) || thumb_ly > STICK_PRESS ||
		(ui.held_dir == DIR_UP && thumb_ly > STICK_RELEASE))
		dir = DIR_UP;
	else if ((buttons & PORT_XINPUT_DPAD_DOWN) || thumb_ly < -STICK_PRESS ||
		(ui.held_dir == DIR_DOWN && thumb_ly < -STICK_RELEASE))
		dir = DIR_DOWN;
	else if ((buttons & PORT_XINPUT_DPAD_LEFT) || thumb_lx < -STICK_PRESS ||
		(ui.held_dir == DIR_LEFT && thumb_lx < -STICK_RELEASE))
		dir = DIR_LEFT;
	else if ((buttons & PORT_XINPUT_DPAD_RIGHT) || thumb_lx > STICK_PRESS ||
		(ui.held_dir == DIR_RIGHT && thumb_lx > STICK_RELEASE))
		dir = DIR_RIGHT;
	if (dir != ui.held_dir)
	{
		ui.held_dir = dir;
		fire = dir != DIR_NONE;
		ui.dir_us = now;
		ui.dir_next_us = now + REPEAT_HOLD_US;
	}
	else if (dir != DIR_NONE && now >= ui.dir_next_us)
	{
		fire = 1;
		since = now - ui.dir_us;
		ui.dir_next_us = since + REPEAT_INTERVAL_US > REPEAT_DELAY_US ? now + REPEAT_INTERVAL_US :
			ui.dir_us + REPEAT_DELAY_US;
	}

	if (pressed & PORT_XINPUT_GUIDE)
	{
		close_locked();
		unlock();
		return;
	}
	if (ui.page == NX_LIVEUI_PAGE_KEYBOARD)
	{
		if (fire)
			keyboard_move(dir);
		if (pressed & (PORT_XINPUT_A | PORT_XINPUT_START))
			sound(NX_LIVEUI_SOUND_A);
		else if (pressed & PORT_XINPUT_B)
			sound(NX_LIVEUI_SOUND_B);
		else if ((pressed & (PORT_XINPUT_X | 0x8000u)) || trigger_pressed)
			sound(NX_LIVEUI_SOUND_X);
		if (pressed & PORT_XINPUT_A)
			keyboard_press(&work);
		else if (pressed & PORT_XINPUT_B)
			back();
		else if (pressed & PORT_XINPUT_X)
			entry_delete();
		else if (pressed & 0x8000u)            /* Y */
			entry_add(' ');
		else if (pressed & PORT_XINPUT_START)
			keyboard_done(&work);
		if (trigger_pressed)
			ui.caps = !ui.caps;
	}
	unlock();
	if (work.kind != WORK_NONE)
		do_work(&work);
}

/* ---------- the game's menus (the main loop's thread: guide_menu.cpp) */

static void select_locked(int index)
{
	if (index < 0 || index >= ui.item_count)
		return;
	/* (what the last choice came to has been read: the page says what the new item is) */
	if (index != ui.selection && ui.page == NX_LIVEUI_PAGE_HOME)
		ui.notice[0] = 0;
	ui.selection = index;
	ui.selected_action = ui.actions[index];
	ui.selected_arg = ui.args[index];
}

void nx_liveui_select(int page, int index)
{
	lock();
	if (ui.showing && ui.page == page)
		select_locked(index);
	unlock();
}

/* what X does with the chosen item: its hint, NULL when it does nothing */
static const char *x_hint(void)
{
	return ui.selected_action == ACT_JOIN ? "Decline" :
		ui.selected_action == ACT_INVITE && ui.page != NX_LIVEUI_PAGE_FRIENDS ? "Add Friend" :
		ui.selected_action == ACT_SIGN_IN ? "Remove" : NULL;
}

void nx_liveui_press(int page, int index, int button)
{
	struct work work;

	memset(&work, 0, sizeof(work));
	lock();
	if (ui.showing && ui.page == page && page != NX_LIVEUI_PAGE_KEYBOARD && page != NX_LIVEUI_PAGE_WORKING)
	{
		select_locked(index);
		if (button == NX_LIVEUI_BUTTON_A)
			choose(&work);
		else if (button == NX_LIVEUI_BUTTON_B)
			back();
		else if (button == NX_LIVEUI_BUTTON_X && x_hint())
		{
			if (ui.selected_action == ACT_JOIN)
				answer_invite(&work, ui.selected_arg, 0);
			else if (ui.selected_action == ACT_INVITE)
				about_player(&work, WORK_ADD, ui.selected_arg);
			else if (ui.selected_arg >= 0 && ui.selected_arg < ui.account_count)
			{
				char text[200];

				ui.remove_index = ui.selected_arg;
				snprintf(text, sizeof(text), "%s stays on SlopBox Live, but this console forgets it. To use it here "
					"again you need its file (from a PC that has it).", ui.accounts[ui.remove_index].gamertag);
				notice(NX_LIVEUI_NOTE_INFO, text);
				go(NX_LIVEUI_PAGE_REMOVE);
			}
		}
	}
	unlock();
	if (work.kind != WORK_NONE)
		do_work(&work);
}

void nx_liveui_closed(void)
{
	lock();
	if (ui.showing && !ui.asked)
		close_locked();
	unlock();
}

int nx_liveui_take_toast(char *text, unsigned long size)
{
	int some;

	lock();
	some = ui.toast[0] && !ui.showing;
	if (some)
		copy(text, size, ui.toast);
	ui.toast[0] = 0;
	unlock();
	return some;
}

int nx_liveui_take_sound(void)
{
	return InterlockedExchange((volatile LONG *)&ui.sound, 0) - 1;
}

/* The Guide's friends page, which the game opens for a player who wants to invite somebody. */
unsigned long XShowFriendsUI(unsigned long user)
{
	struct work work;

	if (!open_screen(user, 0))
		return ERROR_ACCESS_DENIED;
	memset(&work, 0, sizeof(work));
	lock();
	if (has_friends())
		friends_start(&work, NX_LIVEUI_PAGE_FRIENDS);
	unlock();
	do_work(&work);
	return ERROR_SUCCESS;
}

/* ---------- the view (the game's menus once a UI update; the renderer once a frame while the keyboard is up) */

/* the first page: who the player is, and what the chosen item does */
static void view_home(struct nx_liveui_view *view)
{
	const int status = player_status(ui.user);
	const char *text = "", *gamertag = status == NX_LIVEUI_STATUS_SIGNED_IN ?
		port_live_user_gamertag((unsigned int)ui.user) :
		ui.pending && ui.pending_user == ui.user ? ui.pending_name : "";
	char invite[96];

	copy(view->title, sizeof(view->title), status == NX_LIVEUI_STATUS_SIGNED_IN ? gamertag :
		status == NX_LIVEUI_STATUS_CONNECTING ? "Signing In" : status == NX_LIVEUI_STATUS_OFF ? "Turned Off" :
		"Not Signed In");
	if (status == NX_LIVEUI_STATUS_SIGNED_IN)
		snprintf(view->subtitle, sizeof(view->subtitle), "Player %lu is signed in as %s.", ui.user + 1, gamertag);
	else if (status == NX_LIVEUI_STATUS_CONNECTING)
		snprintf(view->subtitle, sizeof(view->subtitle), "Player %lu is signing in%s%s.", ui.user + 1,
			gamertag[0] ? " as " : "", gamertag);
	else if (status == NX_LIVEUI_STATUS_SIGNED_OUT)
		snprintf(view->subtitle, sizeof(view->subtitle), "Player %lu is not signed in.", ui.user + 1);
	if (view->notice[0])
		return;
	if (status == NX_LIVEUI_STATUS_OFF)
		text = "SlopBox Live is turned off on this console: halo3-xbox.txt has HALO3_LIVE_SERVER= with nothing after it. "
			"Delete that line to turn it on.";
	else
	{
		switch (ui.selected_action)
		{
		case ACT_JOIN:
			if (ui.selected_arg < ui.invite_count)
			{
				snprintf(invite, sizeof(invite), "%s invited you to a party.",
					ui.invites[ui.invite_count - 1 - ui.selected_arg].inviter);
				text = invite;
			}
			break;
		case ACT_FRIENDS:
			text = ui.selected_arg == NX_LIVEUI_PAGE_FRIENDS ?
				"See which of your friends are online, and invite them to your party." :
				"The players you met in a lobby or a game. Invite them, or add them to your friends.";
			break;
		case ACT_FIND: text = "Look up a player by name, to invite them or add them to your friends."; break;
		case ACT_ACCOUNTS: text = "Sign in with one of the accounts kept on this console."; break;
		case ACT_CREATE: text = "Make a new SlopBox Live account. You choose its gamertag."; break;
		case ACT_IMPORT: text = "Use an account that was made on a PC."; break;
		case ACT_SIGN_OUT: text = status == NX_LIVEUI_STATUS_SIGNED_IN ?
			"This controller stays signed out of SlopBox Live until you sign in again." :
			"Stay off SlopBox Live for now."; break;
		default: break;
		}
	}
	copy(view->notice, sizeof(view->notice), text);
	view->notice_kind = NX_LIVEUI_NOTE_INFO;
}

int nx_liveui_view(struct nx_liveui_view *view)
{
	unsigned long long now = now_us();
	unsigned long user;

	memset(view, 0, sizeof(*view));
	lock();
	if (ui.close_at_us && now >= ui.close_at_us)
		close_locked();
	/* the start-up's sign-in (live.c's own, for the controllers that chose an account before): a note when it ends */
	if (port_live_enabled())
	{
		for (user = 0; user < PLAYERS; user++)
		{
			int state = port_live_user_signed_in((unsigned int)user) ? 2 :
				port_live_user_connecting((unsigned int)user) ? 1 : 0;

			if (state != ui.watched[user])
			{
				if (!ui.quiet[user] && !(ui.showing && ui.user == user))
				{
					char text[96];

					if (state == 2)
					{
						snprintf(text, sizeof(text), "Signed in to SlopBox Live as %s",
							port_live_user_gamertag((unsigned int)user));
						toast_locked(text);
					}
					else if (state == 0 && ui.watched[user] == 1)
					{
						snprintf(text, sizeof(text), "Player %lu could not sign in to SlopBox Live. Hold BACK, press "
							"START.", user + 1);
						toast_locked(text);
					}
				}
				ui.watched[user] = state;
			}
		}
	}
	view->showing = ui.showing;
	if (view->showing)
	{
		const char *hint = NULL;
		int i;

		if (ui.page != NX_LIVEUI_PAGE_KEYBOARD && ui.page != NX_LIVEUI_PAGE_WORKING)
			build_items();
		view->asked = ui.asked != NULL;
		view->now_ms = (unsigned long)(now / 1000ULL);
		view->shown_ms = (unsigned long)((now - ui.page_us) / 1000ULL);
		view->user = ui.user;
		view->page = ui.page;
		copy(view->notice, sizeof(view->notice), ui.notice);
		view->notice_kind = ui.notice[0] ? ui.notice_kind : NX_LIVEUI_NOTE_NONE;
		switch (ui.page)
		{
		case NX_LIVEUI_PAGE_HOME:
			view_home(view);
			break;
		case NX_LIVEUI_PAGE_ACCOUNTS:
			copy(view->title, sizeof(view->title), "Accounts");
			copy(view->subtitle, sizeof(view->subtitle), "The SlopBox Live accounts kept on this console.");
			hint = "Sign In";
			break;
		case NX_LIVEUI_PAGE_KEYBOARD:
			copy(view->title, sizeof(view->title), ui.asked ? ui.asked_title : ui.finding ? "Find a Player" :
				"Create an Account");
			copy(view->subtitle, sizeof(view->subtitle), ui.asked ? ui.asked_text : ui.finding ?
				"Type a gamertag, or a part of one" :
				"Choose a gamertag: 1 to 15 letters, digits or spaces");
			hint_set(view, NX_LIVEUI_BUTTON_A, "Type");
			hint_set(view, NX_LIVEUI_BUTTON_X, "Delete");
			hint_set(view, NX_LIVEUI_BUTTON_Y, "Space");
			hint_set(view, NX_LIVEUI_BUTTON_LT, ui.caps ? "abc" : "ABC");
			hint_set(view, NX_LIVEUI_BUTTON_START, "Done");
			break;
		case NX_LIVEUI_PAGE_CONFIRM:
			copy(view->title, sizeof(view->title), "Create Account?");
			if (!view->notice[0])
				snprintf(view->notice, sizeof(view->notice), "This makes the account %s on %s and signs player %lu "
					"in with it. Its key is kept on this console's hard disk.", ui.entry,
					server_name()[0] ? server_name() : "SlopBox Live", ui.user + 1);
			break;
		case NX_LIVEUI_PAGE_WORKING:
			copy(view->title, sizeof(view->title), ui.pending_create ? "Creating Account" : "Signing In");
			snprintf(view->notice, sizeof(view->notice), "%s.%s", ui.working, view->shown_ms > 8000 ?
				" Still waiting for the server..." : "");
			break;
		case NX_LIVEUI_PAGE_IMPORT:
			copy(view->title, sizeof(view->title), "Accounts from a PC");
			copy(view->subtitle, sizeof(view->subtitle), "Account files on E:\\ and in the game's folder.");
			break;
		case NX_LIVEUI_PAGE_REMOVE:
			copy(view->title, sizeof(view->title), "Remove Account?");
			break;
		case NX_LIVEUI_PAGE_FRIENDS:
		case NX_LIVEUI_PAGE_RECENT:
		case NX_LIVEUI_PAGE_FOUND:
		{
			const char *why;

			copy(view->title, sizeof(view->title), ui.page == NX_LIVEUI_PAGE_FRIENDS ? "Friends" :
				ui.page == NX_LIVEUI_PAGE_RECENT ? "Recent Players" : "Players Found");
			copy(view->subtitle, sizeof(view->subtitle), port_invite_current_lobby(NULL, &why) ?
				"Choose who to invite to your party." : why);
			break;
		}
		case NX_LIVEUI_PAGE_MESSAGE:
			copy(view->title, sizeof(view->title), ui.notice_kind == NX_LIVEUI_NOTE_ERROR ? "SlopBox Live Error" :
				"SlopBox Live");
			break;
		default:
			break;
		}
		if (ui.page != NX_LIVEUI_PAGE_KEYBOARD && ui.page != NX_LIVEUI_PAGE_WORKING)
		{
			const int ask = ui.page == NX_LIVEUI_PAGE_CONFIRM || ui.page == NX_LIVEUI_PAGE_REMOVE;

			if (ui.item_count && ui.items[ui.selection].enabled)
				hint_set(view, NX_LIVEUI_BUTTON_A, ui.page == NX_LIVEUI_PAGE_MESSAGE ? "OK" : ask ? "Confirm" :
					ui.selected_action == ACT_INVITE ? "Invite" : hint && ui.selected_action == ACT_SIGN_IN ? hint :
					"Select");
			if (ui.page != NX_LIVEUI_PAGE_MESSAGE)
				hint_set(view, NX_LIVEUI_BUTTON_B, ask ? "Cancel" : "Back");
			if (x_hint())
				hint_set(view, NX_LIVEUI_BUTTON_X, x_hint());
			view->selection = ui.selection;
			view->item_count = ui.item_count;
			for (i = 0; i < ui.item_count; i++)
				view->items[i] = ui.items[i];
		}
		copy(view->entry, sizeof(view->entry), ui.entry);
		view->limit = ui.limit;
		view->marked = ui.marked;
		view->caps = ui.caps;
		view->key = ui.key;
	}
	unlock();
	return view->showing;
}

/* ---------- the last network problem (any thread) */

void xbox_live_problem(const char *text, int strength)
{
	unsigned long long now = now_us();

	lock();
	if (strength >= ui.problem_strength || now - ui.problem_us > 5000000ULL)
	{
		copy(ui.problem, sizeof(ui.problem), text);
		ui.problem_us = now;
		ui.problem_strength = strength;
	}
	unlock();
}

/* ---------- the lobby's Xbox LIVE logo (build 73 fix)

c_gui_bitmap_widget.cpp marks the network choice's Xbox LIVE logo (flag 0x8000) and asks for the PC port's SlopBox
Live picture (port/probe/extra/guide_ingame_ui.cpp, which the console build leaves out). Nothing defined it here, so
the link's generated stand-in answered: it printed "port: not implemented" and stopped the game the moment a lobby
showed Xbox LIVE. With no picture the widget draws the game's own logo. */
void *port_get_slopbox_live_logo_texture(void)
{
	return 0;
}
