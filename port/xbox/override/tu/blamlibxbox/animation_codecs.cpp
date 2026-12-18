// port: the game's unit (tu/blamlibxbox/animation_codecs.cpp) with two more rows in its codec table: the console's
// animation codecs 9 (animations/codecs/packed_rotation_codec.h) and 10 (animations/codecs/lossy_codec.h). The game's table is kept under another name and
// copied ahead of the new row.
#define g_codec_descriptions g_codec_descriptions_game
#include "../../../../../tu/blamlibxbox/animation_codecs.cpp"
#undef g_codec_descriptions
#include "animations/codecs/packed_rotation_codec.h"
#include "animations/codecs/lossy_codec.h"

typedef char animation_codecs_game_table[(sizeof(g_codec_descriptions_game) == 9 * sizeof(c_codec_description)) ? 1 : -1];

// one node at a time (the table's per-node entries), with codec 3's constants
void animation_codecs_get_packed_rotation(const s_fullframe_codec_header *header, long node, long frame0, long frame1,
    real w0, real w1, real_orientation *out)
{
    c_packed_rotation_codec::decompress_rotation(header, node, frame0, frame1, w0, w1, out,
        k_animation_codec_quantized_rotation_constants[0], k_animation_codec_quantized_rotation_constants[1],
        k_animation_codec_interpolated_rotation_constants[0], k_animation_codec_interpolated_rotation_constants[1]);
}

void animation_codecs_compute_packed_rotation(const s_fullframe_codec_header *header, long node, long frame0,
    long frame1, real w0, real w1, real_orientation *out)
{
    c_packed_rotation_interpolated_codec::decompress_rotation(header, node, frame0, frame1, w0, w1, out,
        k_animation_codec_quantized_rotation_constants[0], k_animation_codec_quantized_rotation_constants[1],
        k_animation_codec_interpolated_rotation_constants[0], k_animation_codec_interpolated_rotation_constants[1]);
}

// codec 10, one node at a time
void animation_codecs_get_lossy_rotation(const s_fullframe_codec_header *header, long node, long frame0, long frame1,
    real w0, real w1, real_orientation *out)
{
    c_lossy_codec::decompress_rotation(header, node, frame0, frame1, w0, w1, out,
        k_animation_codec_quantized_rotation_constants[0], k_animation_codec_quantized_rotation_constants[1],
        k_animation_codec_interpolated_rotation_constants[0], k_animation_codec_interpolated_rotation_constants[1]);
}

void animation_codecs_compute_lossy_rotation(const s_fullframe_codec_header *header, long node, long frame0,
    long frame1, real w0, real w1, real_orientation *out)
{
    c_lossy_interpolated_codec::decompress_rotation(header, node, frame0, frame1, w0, w1, out,
        k_animation_codec_quantized_rotation_constants[0], k_animation_codec_quantized_rotation_constants[1],
        k_animation_codec_interpolated_rotation_constants[0], k_animation_codec_interpolated_rotation_constants[1]);
}

void animation_codecs_get_lossy_translation(const s_fullframe_codec_header *header, long node, long frame0,
    long frame1, real w0, real w1, real_orientation *out)
{
    c_lossy_codec::decompress_translation(header, node, frame0, frame1, w0, w1, out);
}

void animation_codecs_compute_lossy_translation(const s_fullframe_codec_header *header, long node, long frame0,
    long frame1, real w0, real w1, real_orientation *out)
{
    c_lossy_interpolated_codec::decompress_translation(header, node, frame0, frame1, w0, w1, out);
}

void animation_codecs_get_lossy_scale(const s_fullframe_codec_header *header, long node, long frame0, long frame1,
    real w0, real w1, real_orientation *out)
{
    c_lossy_codec::decompress_scale(header, node, frame0, frame1, w0, w1, out);
}

void animation_codecs_compute_lossy_scale(const s_fullframe_codec_header *header, long node, long frame0, long frame1,
    real w0, real w1, real_orientation *out)
{
    c_lossy_interpolated_codec::decompress_scale(header, node, frame0, frame1, w0, w1, out);
}

// animation_compute_orientations.cpp (the port's unit)
void animation_codec_decompress_packed(const s_animation_codec_header *header, long node_count,
    unsigned long frame0, unsigned long frame1, real w0, real w1, bool root_only,
    const s_node_flag_sets *animated, const flags256 *requested, s_node_flag_sets *flags, real_orientation *out);
void animation_codec_decompress_packed_interpolated(const s_animation_codec_header *header, long node_count,
    unsigned long frame0, unsigned long frame1, real w0, real w1, bool root_only,
    const s_node_flag_sets *animated, const flags256 *requested, s_node_flag_sets *flags, real_orientation *out);

void animation_codec_decompress_lossy(const s_animation_codec_header *header, long node_count,
    unsigned long frame0, unsigned long frame1, real w0, real w1, bool root_only,
    const s_node_flag_sets *animated, const flags256 *requested, s_node_flag_sets *flags, real_orientation *out);
void animation_codec_decompress_lossy_interpolated(const s_animation_codec_header *header, long node_count,
    unsigned long frame0, unsigned long frame1, real w0, real w1, bool root_only,
    const s_node_flag_sets *animated, const flags256 *requested, s_node_flag_sets *flags, real_orientation *out);

c_codec_description g_codec_descriptions[] =
{
    g_codec_descriptions_game[0], g_codec_descriptions_game[1], g_codec_descriptions_game[2],
    g_codec_descriptions_game[3], g_codec_descriptions_game[4], g_codec_descriptions_game[5],
    g_codec_descriptions_game[6], g_codec_descriptions_game[7], g_codec_descriptions_game[8],
    {
        "_packed_rotation_codec", 1, 0,
        decompress_node<s_fullframe_codec_header, animation_codecs_get_packed_rotation>,
        decompress_node<s_fullframe_codec_header, animation_codecs_get_fullframe_translation>,
        decompress_node<s_fullframe_codec_header, animation_codecs_get_fullframe_scale>,
        decompress_node<s_fullframe_codec_header, animation_codecs_compute_packed_rotation>,
        decompress_node<s_fullframe_codec_header, animation_codecs_compute_fullframe_translation>,
        decompress_node<s_fullframe_codec_header, animation_codecs_compute_fullframe_scale>,
        animation_codec_decompress_packed, animation_codec_decompress_packed_interpolated,
        compress_animation, byteswap_animation
    },
    {
        "_lossy_codec", 1, 0,
        decompress_node<s_fullframe_codec_header, animation_codecs_get_lossy_rotation>,
        decompress_node<s_fullframe_codec_header, animation_codecs_get_lossy_translation>,
        decompress_node<s_fullframe_codec_header, animation_codecs_get_lossy_scale>,
        decompress_node<s_fullframe_codec_header, animation_codecs_compute_lossy_rotation>,
        decompress_node<s_fullframe_codec_header, animation_codecs_compute_lossy_translation>,
        decompress_node<s_fullframe_codec_header, animation_codecs_compute_lossy_scale>,
        animation_codec_decompress_lossy, animation_codec_decompress_lossy_interpolated,
        compress_animation, byteswap_animation
    }
};
typedef char animation_codecs_packed_row[(sizeof(g_codec_descriptions) / sizeof(g_codec_descriptions[0]) ==
    ANIMATION_CODEC_LOSSY + 1) ? 1 : -1];
