// interfacelibxbox/start_menu_settings_controls_button.obj: from the records 0x4b9c70 0x4b9cf0
// @flags /TP /O2 /J /Oc
#include "interface/gui_widget.h"
#include "interface/c_player_profile.h"
#include "interface/gui_screens/start_menu/panes/settings_controls_button/start_menu_settings_controls_button.h"
#include "interface/gui_screens/start_menu/start_menu_string_ids.h"
#include "interface/gui_data.h"
#include "interface/c_gui_list_widget.h"
#include "interface/controller_types.h"
#include "interface/controller_inline.h"
#include "interface/user_interface_messages.h"
#include "interface/c_gui_widget.h"

#include "interface/c_gui_text_widget.h"
#include "interface/user_interface_memory.h"
#include "interface/user_interface_allocation.h"
#include <new>

// ---- (build 108) Halo 2's layouts on the BUTTON LAYOUT page
// After the map's six rows (Halo 3's) come four of the port's own, presets 6 to 9 (c_player_profile::propagate_settings).
// Their names are the port's strings (port_xbox_ui_string, start_menu_settings_controls.cpp); the words round the
// controller are those of the Halo 3 layout they are nearest to, with the ones that differ changed.
extern "C" void xr_log(const char *format, ...);
extern "C" long port_xbox_button_layout_string(long preset);
extern "C" long port_xbox_button_label_string(long preset, long place, long string_id);

enum
{
    k_port_halo3_layouts = 6,
    k_port_halo2_layouts = 4,
    k_port_layouts_name = 0x00fe0010,           // the map's own rows, once the page's are these
    k_port_layouts_datasource = 0x10122,
};

// place: which of the group's texts the next one is (the maps' groups list them alike; their string ids differ by map)
static void port_button_labels(c_gui_widget *widget, long preset, int *place)
{
    for (c_gui_widget *child = widget->get_children(); child; child = child->get_next())
    {
        if (child->get_type() == _gui_text_widget)
        {
            c_gui_text_widget *text = (c_gui_text_widget *)child;
            if ((text->definition.core.flags & 0xf80) == 0)
            {
                const long label = port_xbox_button_label_string(preset, *place, text->definition.string_list);
                ++*place;
                if (label != text->definition.string_list)
                    text->definition.string_list = label;
            }
        }
        port_button_labels(child, preset, place);
    }
}

class c_settings_button_layouts_datasource : public c_gui_ordered_data
{
public:
    c_settings_button_layouts_datasource(c_gui_data *base, c_gui_screen_widget *screen) : m_base(base), m_screen(screen) {}
    virtual void get_column_names(long *const column_names, long *column_count)
    {
        m_base->get_column_names(column_names, column_count);
    }
    virtual bool get_integer_value(long element_handle, long value_name, long *value)
    {
        if (element_handle < k_port_halo3_layouts)
            return m_base->get_integer_value(element_handle, value_name, value);
        if (value_name != 0x10a || element_handle >= k_port_halo3_layouts + k_port_halo2_layouts)
            return false;
        *value = element_handle;
        return true;
    }
    virtual bool get_string_id_value(long element_handle, long value_name, long *value)
    {
        if (element_handle < k_port_halo3_layouts)
            return m_base->get_string_id_value(element_handle, value_name, value);
        if (element_handle >= k_port_halo3_layouts + k_port_halo2_layouts)
            return false;
        if (value_name == 0x10012)
        {
            // the words round the controller: the nearest layout's (both games' Default, Southpaw, Boxer, Green Thumb)
            long group_name = -1;
            if (!m_base->get_string_id_value(element_handle - k_port_halo3_layouts, value_name, &group_name))
                return false;
            gui_screen_widget_set_display_group(m_screen, 0, group_name);
            c_gui_widget *group = (c_gui_widget *)(void *)m_screen->m_current_display_group_widgets[0];
            if (group && group->get_name() == group_name)
            {
                int place = 0;
                port_button_labels(group, element_handle, &place);
            }
            *value = group_name;
            return true;
        }
        long unused = -1;
        if (!m_base->get_string_id_value(0, value_name, &unused))
            return false;
        *value = port_xbox_button_layout_string(element_handle) + (value_name == 0x29c ? 0 : 0x10);
        return true;
    }

protected:
    virtual long get_current_item_count_internal()
    {
        return k_port_halo3_layouts + k_port_halo2_layouts;
    }

private:
    c_gui_data *m_base;
    c_gui_screen_widget *m_screen;
};

void c_start_menu_settings_controls_button::initialize_datasource()
{
    c_gui_screen_widget::initialize_datasource();
    long index = -1;
    c_gui_data *base = (c_gui_data *)get_data(k_port_layouts_datasource, &index);
    if (!base || base->get_current_item_count() != k_port_halo3_layouts ||
        m_datasource_count >= (long)(sizeof(m_datasource) / sizeof(m_datasource[0])))
    {
        xr_log("menu: the button layouts: no rows of the map's to add to (%ld)", base ? base->get_current_item_count() : -1);
        return;
    }
    void *memory = user_interface_malloc_tracked(sizeof(c_settings_button_layouts_datasource), 0, 0);
    if (!memory)
        return;
    c_settings_button_layouts_datasource *rows = new (memory) c_settings_button_layouts_datasource(base, this);
    if (rows->initialize(k_port_layouts_datasource))
    {
        base->set_name(k_port_layouts_name);
        m_datasource[m_datasource_count] = rows;
        m_datasource_count++;
        return;
    }
    rows->~c_settings_button_layouts_datasource();
    user_interface_free(rows);
}

// @address 0x4b9c70 ?post_initialize@c_start_menu_settings_controls_button@@UAAXXZ
void c_start_menu_settings_controls_button::post_initialize()
{
    c_gui_screen_widget *screen = this;
    unsigned long controller = (long)screen->get_any_responding_controller();
    if (controller <= 3 && controller_get((e_controller_index)controller)->in_use()) {
        c_gui_list_widget *list = (c_gui_list_widget *)screen->get_child_widget(_gui_list_widget, _start_menu_string_start_menu_items);
        if (list)
            list->set_focused_datasource_element_from_value(
                0x10a, controller_get((e_controller_index)controller)->get_player_profile_interface()->get_button_preset(), false);
    }
    c_gui_screen_widget::post_initialize();
}

// @address 0x4b9cf0 ?handle_controller_input_message@c_start_menu_settings_controls_button@@UAA_NPBVc_controller_input_message@@@Z
bool c_start_menu_settings_controls_button::handle_controller_input_message(const c_controller_input_message *message)
{
    c_gui_screen_widget *screen = this;
    const c_controller_input_message *event = message;
    bool handled = false;
    c_gui_list_widget *list;
    c_gui_data *data;
    if (!screen->m_suppress_focus && screen->m_focused_widget && screen->m_focused_widget->m_type == 5) {
        list = gui_widget_get_parent_list_widget(screen->m_focused_widget);
        data = list ? list->get_data() : 0;
    } else {
        list = 0;
        data = 0;
    }
    unsigned long controller = event->m_controller;
    long type = event->m_event_type;
    long value = event->m_component;
    if (controller <= 3 && controller_get((e_controller_index)controller)->in_use() && list && data &&
        type == 13 && value == 0) {
        long element = -1;
        if (data->get_integer_value(list->get_focused_element_handle(), 266, &element) &&
            list->m_name == _start_menu_string_start_menu_items) {
            if (element >= 0)
                controller_get((e_controller_index)controller)->get_player_profile_interface()->set_button_preset((e_button_presets)element, true);
            close_current_subpane();
            handled = true;
        }
    }
    if (!handled)
        return c_start_menu_pane_screen_widget::handle_controller_input_message(message);
    return handled;
}
