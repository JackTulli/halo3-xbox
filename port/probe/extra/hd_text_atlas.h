#ifndef PORT_PROBE_HD_TEXT_ATLAS_H
#define PORT_PROBE_HD_TEXT_ATLAS_H

#include "port_hd_font_family.h"

struct D3DTexture;
union real_rectangle2d;

struct s_port_ui_hd_glyph
{
    int width, height, bearing_y;
    float ink_center_x;
};

float port_ui_retail_glyph_center_x(const unsigned short *pixels, int width, int height);

bool port_menu_hd_text_enabled();
bool port_ui_hd_text_enabled();
bool port_ui_hd_text_prepare_atlas();
int port_hd_hud_slot(const real_rectangle2d &texels);
D3DTexture *port_hd_place_glyph(int slot, float screen_scale, real_rectangle2d *position,
    const real_rectangle2d *retail_texels, real_rectangle2d *hd_uv);
// Reserve texture storage for the HD and SDF glyph atlases at shell start.
void port_ui_hd_text_reserve_atlases();
D3DTexture *port_ui_hd_text_glyph(e_port_hd_font_family family, unsigned int pixel_height, unsigned int codepoint,
    s_port_ui_hd_glyph *out_glyph, real_rectangle2d *uv);

#endif
