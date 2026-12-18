// port: the game's unit (tu/blamlibxbox/animation_compute_orientations.cpp) and the walks of the console's animation
// codecs 9 and 10 (animations/codecs/packed_rotation_codec.h, lossy_codec.h): the game's own full-frame walk over the packed codec.
#include "../../../../../tu/blamlibxbox/animation_compute_orientations.cpp"
#include "animations/codecs/packed_rotation_codec.h"
#include "animations/codecs/lossy_codec.h"

template struct c_fullframe_codec_decompressor<c_packed_rotation_codec>;
template struct c_fullframe_codec_decompressor<c_packed_rotation_interpolated_codec>;
template struct c_fullframe_codec_decompressor<c_lossy_codec>;
template struct c_fullframe_codec_decompressor<c_lossy_interpolated_codec>;

#define PACKED_DECOMPRESS_CODEC(name, codec) \
void name(const s_animation_codec_header *header, long node_count, \
    unsigned long frame0, unsigned long frame1, real w0, real w1, bool root_only, \
    const s_node_flag_sets *animated, const flags256 *requested, s_node_flag_sets *flags, real_orientation *out) \
{ \
    c_fullframe_codec_decompressor<codec>::decompress_all(static_cast<const codec::header_type *>(header), \
        node_count, frame0, frame1, w0, w1, root_only, animated, requested, flags, out); \
}

PACKED_DECOMPRESS_CODEC(animation_codec_decompress_packed, c_packed_rotation_codec)
PACKED_DECOMPRESS_CODEC(animation_codec_decompress_packed_interpolated, c_packed_rotation_interpolated_codec)
PACKED_DECOMPRESS_CODEC(animation_codec_decompress_lossy, c_lossy_codec)
PACKED_DECOMPRESS_CODEC(animation_codec_decompress_lossy_interpolated, c_lossy_interpolated_codec)
#undef PACKED_DECOMPRESS_CODEC
