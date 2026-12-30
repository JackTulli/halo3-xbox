// The original Xbox (port/xbox/override/extra): the SlopBox Live screen as screens of the game's own menus, once per UI
// update (update_xenon_messages, on the game's thread). It takes the place of port/probe/extra's file, the PC Guide's
// menu sounds.
//
// port/xbox/src/nx_liveui.c has the pages, what they say and what a press does; this file shows them with Halo 3's own
// parts, so they look, move and sound as its menus do:
//
//   - the screen is the game's start menu (the frame with the player's name and colour) with panes of ours in it: the
//     first page takes the settings pane's definition (a column of items, a description at the right), the lists of
//     players and accounts the controls pane's (names, values at the right, a description under them);
//   - a question or a result is the game's dialog, waiting for the server its "in progress" screen, a note its alert;
//   - the keyboard is the renderer's (port/xbox/render/xr_liveui.c): the game has none. Its sounds are played here.
//
// A page's screen has a name of its own (no string id), which the window manager's load_screen brings here
// (xbox_live_screen_new); its definition is looked up under the real name. The texts are ours, so no tag of the game's
// is changed and the menus work in every map: the definitions are in each of them. String ids below 0x10000 past the
// shared ones differ from map to map, so what has only such a name is found by its place (description_group, headers).
#include <xtl.h>
#include <string.h>
#include <new>
#include "cseries/cseries.h"
#include "interface/controller_inline.h"
#include "interface/c_gui_group_widget.h"
#include "interface/c_gui_list_item_widget.h"
#include "interface/c_gui_list_widget.h"
#include "interface/c_gui_screen_widget.h"
#include "interface/c_gui_text_widget.h"
#include "interface/c_window_manager.h"
#include "interface/group_widget_definition.h"
#include "interface/gui_data.h"
#include "interface/gui_render_data_size_types.h"
#include "interface/gui_screens/start_menu/gui_screen_start_menu.h"
#include "interface/gui_screens/start_menu/start_menu_pane_screen_widget.h"
#include "interface/gui_screens/start_menu/start_menu_string_ids.h"
#include "interface/c_gui_screen_widget_externs.h"
#include "interface/user_interface.h"
#include "interface/user_interface_dialog_globals.h"
#include "interface/user_interface_error_manager.h"
#include "interface/user_interface_memory.h"
#include "interface/user_interface_messages.h"
#include "interface/user_interface_shared_globals.h"
#include "interface/user_interface_sound.h"
#include "interface/user_interface_sound_effect_types.h"
#include "memory/static_arrays.h"
#include "networking/network_time_types.h"
#include "networking/session/network_session_interface_types.h"
#include "simulation/simulation.h"
#include "../../src/nx_liveui.h"

extern "C" void xr_log(const char *format, ...); // port/xbox/render
void user_interface_messaging_post(c_message const *message);
extern "C" c_gui_queued_error *gui_error_manager_find_queued_error(c_gui_queued_error *errors,
    e_controller_index controller_index, long error_name, const wchar_t *custom_message);

namespace {

enum {
    k_page_name = 0x5B000000,                // a page's screen: this and its number (NX_LIVEUI_PAGE_)
    k_text_name = 0x40000000,                // an item's text: this, the items' generation << 8, the item * 2, + 1: value
    k_string_title = 0x29d,
    k_string_name = 0x29c,
    k_string_value = 0x10a,
    k_string_message = 0x10005,
    k_string_description_group = 0x10012,    // the value a pane's description group is chosen by
    k_string_dialog_items = 0x10068,
    k_layer_topmost = 0x1000c,
    k_alert = 0x20067,                       // an alert with no severity (its own words are replaced)
    k_open_milliseconds = 4000,              // the game has this long to show the screen it was asked for
};

enum e_page_kind { _page_none, _page_pane, _page_dialog, _page_progress };

struct s_page {
    e_page_kind kind;
    long definition, list; // the game's screen and its list
};

s_page page_get(int page)
{
    static const s_page k_settings = {_page_pane, 0x10091, _start_menu_string_start_menu_items};
    static const s_page k_controls = {_page_pane, 0x10092, _start_menu_string_start_menu_items};
    static const s_page k_dialog = {_page_dialog, 0x100a1, k_string_dialog_items};
    static const s_page k_progress = {_page_progress, 0x100b3, NONE};
    static const s_page k_none = {_page_none, NONE, NONE};

    switch (page) {
    case NX_LIVEUI_PAGE_HOME: return k_settings;
    case NX_LIVEUI_PAGE_ACCOUNTS:
    case NX_LIVEUI_PAGE_IMPORT:
    case NX_LIVEUI_PAGE_FRIENDS:
    case NX_LIVEUI_PAGE_RECENT:
    case NX_LIVEUI_PAGE_FOUND: return k_controls;
    case NX_LIVEUI_PAGE_CONFIRM:
    case NX_LIVEUI_PAGE_REMOVE:
    case NX_LIVEUI_PAGE_MESSAGE: return k_dialog;
    case NX_LIVEUI_PAGE_WORKING: return k_progress;
    default: return k_none;
    }
}

bool name_is_page(long name) { return (name & 0xFF000000) == k_page_name; }

struct nx_liveui_view s_view; // what to show now, read once an update

// ASCII as the game's text ("<...>" would be read as one of its tags)
void widen(wchar_t *to, long size, const char *from)
{
    long i = 0;
    for (; from[i] && i + 1 < size; i++)
        to[i] = from[i] == '<' ? L'(' : (unsigned char)from[i];
    to[i] = 0;
}

// The first text among a widget's children, its groups' included.
c_gui_text_widget *first_text(c_gui_widget *widget)
{
    for (c_gui_widget *child = widget ? widget->get_children() : 0; child; child = child->get_next()) {
        c_gui_text_widget *text = child->m_type == _gui_text_widget ? (c_gui_text_widget *)child : first_text(child);
        if (text)
            return text;
    }
    return 0;
}

void text_set(c_gui_widget *widget, const wchar_t *string)
{
    c_gui_text_widget *text = (c_gui_text_widget *)widget;
    if (text)
        text->definition.string_list = NONE; // (or it takes its definition's words again at each update: the line flickers)
    if (text && wcscmp(text->get_text() ? text->get_text() : L"", string) != 0)
        text->set_text(string);
}

class c_xbox_live_screen : public c_start_menu_pane_screen_widget {
public:
    c_xbox_live_screen(int page)
        : c_start_menu_pane_screen_widget(k_page_name + page, NONE), m_page(page), m_kind(page_get(page).kind),
          m_generation(0), m_item_count(0), m_selection(NONE), m_description_group(NONE), m_kept(false)
    {
        memset(m_items, 0, sizeof(m_items));
    }

    virtual void reload_assets()
    {
        const long name = k_page_name + m_page;
        m_core_definition.name = page_get(m_page).definition;
        c_gui_screen_widget::reload_assets();
        m_name = m_core_definition.name = name;
        find_description_group();
    }

    virtual void initialize_datasource();

    virtual bool get_string_by_string_id(long id, c_static_wchar_string<1024> *string)
    {
        const long item = (id & 0xFF) >> 1;
        if ((id & 0xF0000000) != k_text_name || item >= m_item_count)
            return false; // (the definition's own words are not this page's)
        widen(string->get_buffer(), 1024, id & 1 ? m_items[item].value : m_items[item].text);
        return true;
    }

    virtual void update(unsigned long current_milliseconds)
    {
        const bool shown = s_view.showing && s_view.page == m_page;
        if (shown)
            take_items();
        else if (m_kind != _page_pane && !transitioning_out())
            transition_out_with_transition_type(0, _screen_transition_normal);
        m_kept = s_view.showing != 0;
        c_start_menu_pane_screen_widget::update(current_milliseconds);
        m_kept = false;
        if (shown) {
            place_focus();
            set_texts();
        }
    }

    // A screen of the game's closes in its own update when its player is no longer in use, which is just when the game asks
    // them to sign in (a lobby on Xbox LIVE): ours stay while nx_liveui.c shows, here and in c_xbox_live_menu.
    virtual void transition_out_with_transition_type(long out, e_screen_transition_type type)
    {
        if (!m_kept)
            c_start_menu_pane_screen_widget::transition_out_with_transition_type(out, type);
    }

    virtual bool handle_list_item_chosen(const c_controller_input_message *message, long list_name,
        c_gui_list_item_widget *item, c_gui_data *data)
    {
        nx_liveui_press(m_page, item->get_element_handle(), NX_LIVEUI_BUTTON_A);
        return true;
    }

    virtual bool handle_controller_input_message(const c_controller_input_message *message)
    {
        if (message->get_event_type() == _event_type_button_press) {
            c_gui_screen_widget *menu = get_parent_screen();
            switch (message->get_component()) {
            case _controller_component_button_b:
            case _controller_component_button_x: {
                const bool back = message->get_component() == _controller_component_button_b;
                bool offered = false; // (the buttons the page names do something)
                for (int i = 0; i < s_view.hint_count; i++)
                    offered |= s_view.hints[i].button == (back ? NX_LIVEUI_BUTTON_B : NX_LIVEUI_BUTTON_X);
                if (back && m_page == NX_LIVEUI_PAGE_MESSAGE)
                    offered = true;
                if (offered)
                    nx_liveui_press(m_page, focused_item(), back ? NX_LIVEUI_BUTTON_B : NX_LIVEUI_BUTTON_X);
                return offered;
            }
            case _controller_component_button_start:
                return menu && menu != this && menu->handle_controller_input_message(message);
            default:
                break;
            }
        }
        return c_gui_screen_widget::handle_controller_input_message(message);
    }

    // The player went to another item since the last update: nx_liveui.c is told before it is asked for the page.
    void report_focus()
    {
        const long item = focused_item();
        if (m_selection != NONE && item != m_selection) {
            m_selection = item;
            nx_liveui_select(m_page, item);
        }
    }

    long item_count() const { return m_item_count; }
    long text_id(long item, long value) const { return k_text_name | (m_generation & 0xFFFFF) << 8 | item << 1 | value; }
    long description_group() const { return m_description_group; }

protected:
    virtual e_render_data_size get_render_data_size()
    {
        return m_kind == _page_pane ? _render_data_size_normal : _render_data_size_alert;
    }

private:
    c_gui_list_widget *list() { return get_child_list_widget(page_get(m_page).list); }

    long focused_item()
    {
        c_gui_list_widget *items = m_item_count ? list() : 0;
        return items ? items->get_focused_item_index() : NONE;
    }

    // The description at a pane's right is one of its display groups; ours is the first with nothing but a text.
    void find_description_group()
    {
        const s_group_widget_block *groups = (const s_group_widget_block *)m_core_definition.groups.address;
        m_description_group = NONE;
        for (long i = 0; m_kind == _page_pane && i < m_core_definition.groups.count && m_description_group == NONE; i++) {
            const s_group_widget_definition *group = &groups[i].definition;
            if ((group->core.flags & 8) && group->text_widgets.count && !group->bitmap_widgets.count &&
                !group->list_widgets.count)
                m_description_group = group->core.name;
        }
    }

    // The page's items now; new text ids when they changed, for the texts are set again only when their id does.
    void take_items()
    {
        const long size = s_view.item_count * sizeof(m_items[0]);
        if (m_item_count == s_view.item_count && !memcmp(m_items, s_view.items, size))
            return;
        memcpy(m_items, s_view.items, size);
        m_item_count = s_view.item_count;
        m_generation++;
    }

    void place_focus()
    {
        c_gui_list_widget *items = list();
        if (!items || !m_item_count)
            return;
        if (m_selection != s_view.selection || !get_focused_widget()) {
            const bool animate = m_selection != NONE;
            m_selection = s_view.selection;
            transfer_focus_to_list(items, m_selection, animate, animate);
        }
        for (c_gui_widget *item = gui_widget_find_child_by_name(items, _gui_list_item_widget); item;
             item = gui_widget_get_next_list_item(item, true)) {
            const long index = item->get_element_handle();
            // (the lists' skin has no look for a row that is off: it lights up as the chosen one does. Those rows stay on,
            // and nx_liveui.c neither offers nor does what they cannot)
            if (index >= 0 && index < m_item_count)
                item->set_enabled(m_items[index].enabled || m_page != NX_LIVEUI_PAGE_HOME);
        }
    }

    void set_texts()
    {
        wchar_t title[64], text[352];
        widen(title, 64, s_view.title);
        if (m_page == NX_LIVEUI_PAGE_HOME)
            set_headers(title);
        else
            text_set(get_child_text_widget(k_string_title), title);
        long length = 0;
        if (m_kind == _page_pane) {
            // who or what the page is about, then the note
            widen(text, 320, s_view.subtitle);
            length = wcslen(text);
            if (length && s_view.notice[0]) {
                text[length++] = L'\r';
                text[length++] = L'\r';
            }
        }
        widen(text + length, 352 - length, s_view.notice);
        text_set(m_kind == _page_pane ? first_text(m_current_display_group_widgets[_display_group_type_group])
                                      : get_child_text_widget(k_string_message),
            text);
        for (length = 0, text[0] = 0; m_kind != _page_progress && length < s_view.hint_count; length++) {
            const nx_liveui_hint &hint = s_view.hints[length];
            const long end = wcslen(text);
            text[end] = 0;
            if (length)
                wcscat(text, L"   ");
            const wchar_t button[] = {(wchar_t)(0xE100 + hint.button), L' ', 0}; // (the font's pictures of A, B, X, Y)
            wcscat(text, button);
            widen(text + wcslen(text), 24, hint.text);
        }
        if (m_kind != _page_progress)
            text_set(first_text(m_current_display_group_widgets[_display_group_type_button_key]), text);
    }

    // The settings pane's two headers: the first has a text for each kind of game, the second one, "settings".
    void set_headers(const wchar_t *title)
    {
        c_gui_widget *first = get_child_text_widget(_start_menu_string_top_menu_display_item0);
        c_gui_widget *group = first ? first->get_parent() : 0;
        for (c_gui_widget *child = group ? group->get_children() : 0; child; child = child->get_next()) {
            if (child->m_type != _gui_text_widget)
                continue;
            if (child == first) {
                child->set_visible(true);
                text_set(child, L"SlopBox Live");
            } else if (child->m_name >= 0x10000)
                child->set_visible(false);
            else
                text_set(child, title);
        }
    }

    const int m_page;
    const e_page_kind m_kind;
    unsigned long m_generation;
    long m_item_count, m_selection; // the item both the list and nx_liveui.c have as chosen
    long m_description_group;
    bool m_kept;
    nx_liveui_item m_items[NX_LIVEUI_ITEMS]; // (its own: a pane sliding out keeps its items)
};

class c_xbox_live_items : public c_gui_ordered_data {
public:
    c_xbox_live_items(c_xbox_live_screen *screen) : m_screen(screen) {}
    virtual void get_column_names(long *const column_names, long *column_count)
    {
        column_names[0] = k_string_name;
        column_names[1] = k_string_value;
        *column_count = 2;
    }
    virtual bool get_string_id_value(long item, long value_name, long *value)
    {
        if (item < 0 || item >= m_screen->item_count())
            return false;
        if (value_name == k_string_name || value_name == k_string_value)
            *value = m_screen->text_id(item, value_name == k_string_value);
        else if (value_name == k_string_description_group && m_screen->description_group() != NONE)
            *value = m_screen->description_group();
        else
            return false;
        return true;
    }

protected:
    virtual long get_current_item_count_internal() { return m_screen->item_count(); }

private:
    c_xbox_live_screen *const m_screen;
};

// In place of the definition's own datasources; the list's name for its items is the definition's.
void c_xbox_live_screen::initialize_datasource()
{
    c_gui_list_widget *items = m_kind == _page_progress || get_datasource_count() ? 0 : list();
    void *memory = items ? user_interface_malloc_tracked(sizeof(c_xbox_live_items), 0, 0) : 0;
    if (memory) {
        c_xbox_live_items *data = new (memory) c_xbox_live_items(this);
        data->initialize(items->get_datasource_name());
        add_datasource(data);
    }
    if (s_view.showing && s_view.page == m_page)
        take_items();
}

// The start menu with our pages.
class c_xbox_live_menu : public c_start_menu_screen_widget {
public:
    c_xbox_live_menu(long name) : c_start_menu_screen_widget(name), m_kept(false) {}

    virtual void initialize()
    {
        m_kept = true;
        c_start_menu_screen_widget::initialize();
        m_kept = false;
    }

    virtual void update(unsigned long current_milliseconds)
    {
        // (it closes when its player is another: a sign-in makes them one)
        controller_get(get_any_responding_controller())->get_player_identifier(&m_owner_player_identifier);
        m_kept = s_view.showing != 0;
        c_start_menu_screen_widget::update(current_milliseconds);
        m_kept = false;
    }

    virtual void transition_out_with_transition_type(long out, e_screen_transition_type type)
    {
        if (!m_kept)
            c_start_menu_screen_widget::transition_out_with_transition_type(out, type);
    }

private:
    bool m_kept;
};

bool s_menu_asked; // the start menu that loads next is ours

// The start menu, opened at our first page.
class c_xbox_live_menu_message : public c_load_screen_message {
public:
    c_xbox_live_menu_message(e_controller_index controller)
        : c_load_screen_message(_start_menu_string_start_menu, controller, _console_window, k_layer_topmost)
    {
    }
    virtual void apply_initial_state(c_gui_screen_widget *screen) const
    {
        const s_start_menu_breadcrumb page(k_page_name + NX_LIVEUI_PAGE_HOME, NONE);
        c_start_menu_screen_widget *menu = static_cast<c_start_menu_screen_widget *>(screen);
        memset(&menu->m_service_record_identity, 0, sizeof(menu->m_service_record_identity));
        menu->add_breadcrumb(&page);
    }
};

c_start_menu_screen_widget *start_menu_get()
{
    c_gui_screen_widget *menu = g_window_manager.get_screen_by_name(_console_window, _start_menu_string_start_menu);
    return menu && !menu->transitioning_out() ? static_cast<c_start_menu_screen_widget *>(menu) : 0;
}

c_xbox_live_screen *page_screen_get(int page)
{
    c_gui_screen_widget *screen = g_window_manager.get_screen_by_name(_console_window, k_page_name + page);
    return screen && !screen->transitioning_out() ? static_cast<c_xbox_live_screen *>(screen) : 0;
}

void open_dialog(int page, e_controller_index controller)
{
    void *memory = user_interface_malloc_tracked(sizeof(c_load_screen_message), 0, 0);
    if (memory)
        ::user_interface_messaging_post(
            new (memory) c_load_screen_message(k_page_name + page, controller, _console_window, k_layer_topmost));
}

// Another page's pane slides in, as the start menu's own do; back at the first page, on the item it was left from.
void show_pane(c_start_menu_screen_widget *menu, int page)
{
    c_gui_screen_widget *pane = (c_gui_screen_widget *)menu->get_child_widget(_gui_screen_widget, menu->m_pane);
    c_gui_widget *chosen = pane ? pane->get_focused_widget() : 0;
    const bool back = page == NX_LIVEUI_PAGE_HOME;
    if (chosen && !back)
        chosen->start_animation_at_time(_animation_state_custom0, (unsigned long)-1, true);
    menu->m_returning = back;
    menu->load_pane_direct(k_page_name + page, back ? _screen_transition_start_menu_back : _screen_transition_custom0,
        page_get(page).list, s_view.selection, 0.0f, 0.0f);
}

void show_toast()
{
    char text[128];
    wchar_t message[128];
    if (!nx_liveui_take_toast(text, sizeof(text)))
        return;
    widen(message, 128, text);
    g_gui_error_manager.post_error_with_custom_message(k_alert, 0, message, k_any_controller, false, false);
    // (the function drops a title of one's own)
    c_gui_queued_error *alert =
        gui_error_manager_find_queued_error(g_gui_error_manager.errors, k_any_controller, k_alert, message);
    if (alert)
        alert->custom_title.set(L"SlopBox Live");
}

// In use, or put out of use by the game until they sign in (network_session_interface_user_state).
bool player_there(const c_controller_interface *controller)
{
    const long user = controller->get_user_index();
    return user >= 0 && user < 4 &&
           (controller->in_use() ||
            g_network_session_interface_local_users[user].state >= _network_session_interface_user_state_error_first);
}

// The start menu with our pages follows nx_liveui.c's screen.
void update_screens()
{
    static enum { _closed, _opening, _open } s_state;
    static unsigned long s_asked_time;
    static bool s_posted;
    const e_controller_index user = (e_controller_index)s_view.user;
    c_start_menu_screen_widget *menu = start_menu_get();
    const bool ours = menu && name_is_page(menu->m_pane);

    if (!s_view.showing || s_view.asked) { // (asked: the keyboard alone, over whatever the game shows)
        if (ours)
            menu->transition_out_with_transition_type(1, _screen_transition_normal);
        s_state = _closed;
        return;
    }
    if (s_state == _closed) {
        s_state = _opening;
        s_asked_time = GetTickCount();
        s_posted = false;
        if (menu)
            menu->transition_out_with_transition_type(0, _screen_transition_normal);
    }
    if (ours && s_posted)
        s_state = _open;
    if (s_state == _opening) {
        // (as handle_global_start_button_press: not while a game starts, and only for a player of the console's)
        c_controller_interface *controller = controller_get(user);
        if (!s_posted && !simulation_is_pending_start() && player_there(controller)) {
            void *memory = user_interface_malloc_tracked(sizeof(c_xbox_live_menu_message), 0, 0);
            if (memory)
                ::user_interface_messaging_post(new (memory) c_xbox_live_menu_message(user));
            s_posted = s_menu_asked = memory != 0;
        } else if (GetTickCount() - s_asked_time > k_open_milliseconds) {
            xr_log("liveui: the game's menus did not open it (asked %d; a game starting %d, controller in use %d, its user %d)",
                s_posted, simulation_is_pending_start(), controller->in_use(), controller->get_user_index());
            nx_liveui_closed();
            s_state = _closed;
            s_menu_asked = false;
        }
        return;
    }
    if (!ours) { // START, or the game: a map's load takes every screen down
        nx_liveui_closed();
        s_state = _closed;
        return;
    }
    const long name = k_page_name + s_view.page;
    switch (page_get(s_view.page).kind) {
    case _page_pane:
        if (menu->m_pane != name)
            show_pane(menu, s_view.page);
        break;
    case _page_dialog:
    case _page_progress:
        if (!page_screen_get(s_view.page) && !c_window_manager::is_screen_queued_to_be_loaded(name, _console_window))
            open_dialog(s_view.page, user);
        break;
    default:
        break;
    }
}

} // namespace

// The window manager's load_screen: the screen of that name when it is a page's, or the start menu with them, else 0.
extern "C" c_gui_screen_widget *xbox_live_screen_new(long name)
{
    if (name == _start_menu_string_start_menu && s_menu_asked) {
        s_menu_asked = false;
        void *menu = user_interface_malloc_tracked(sizeof(c_xbox_live_menu), 0, 0);
        return menu ? new (menu) c_xbox_live_menu(name) : 0;
    }
    const int page = (int)(name - k_page_name);
    if (!name_is_page(name) || page_get(page).kind == _page_none ||
        c_window_manager::locate_screen_definition_tag_by_name(page_get(page).definition) == NONE)
        return 0;
    void *memory = user_interface_malloc_tracked(sizeof(c_xbox_live_screen), 0, 0);
    return memory ? new (memory) c_xbox_live_screen(page) : 0;
}

extern "C" void guide_menu_update(void)
{
    const bool menus = ::user_interface_shared_tag_globals_try_and_get() != 0; // (none between maps)
    if (menus && s_view.showing && page_get(s_view.page).list != NONE) {
        c_xbox_live_screen *screen = page_screen_get(s_view.page);
        if (screen)
            screen->report_focus();
    }
    nx_liveui_view(&s_view);
    // (the game's own dialogs about the network wait while our pages show, and half a second after, as they do for the
    // 360's guide: user_interface_network_dialogs_update)
    if (s_view.showing)
        g_user_interface_networking_globals.last_request_time =
            g_network_time_globals.enabled ? g_network_time_globals.time : GetTickCount();
    if (!menus)
        return;
    update_screens();
    show_toast();
    for (int sound = nx_liveui_take_sound(); sound != NX_LIVEUI_SOUND_NONE; sound = nx_liveui_take_sound())
        ::user_interface_play_sound((e_user_interface_sound_effect)sound, -1);
}
