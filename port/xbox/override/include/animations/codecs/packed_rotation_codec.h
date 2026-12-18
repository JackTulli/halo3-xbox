#ifndef ANIMATIONS_CODECS_PACKED_ROTATION_CODEC_H
#define ANIMATIONS_CODECS_PACKED_ROTATION_CODEC_H

// The console's animation codec 9 (port/xbox/tools/h3x_animpack.py writes it). It is codec 3, "8-byte quantized
// rotation only", with each rotation channel's four 16-bit components stored as their distance from the channel's
// smallest value, in as many bits as the channel's range needs. A key is put back together bit for bit and decoded by
// codec 3's own arithmetic (quantized_rotation_codec.h), so every pose is codec 3's. Translations and scales are
// stored as codec 3 stores them.
//   +0x00  the s_fullframe_codec_header words up to +0x20 (rotation_stride stays keys x 8)
//   +0x20  one s_packed_rotation_track a rotation channel
//   then each channel's bits (key after key, components 0..3, the lowest bit first), 4 bytes of padding (a
//   component is read as a 32-bit word), the translations and the scales.
// The loader byte-swaps the channel records like the rest (port/data/resource_swap.cpp); the bits are bytes.

#include "animations/codecs/quantized_rotation_codec.h"
#include <string.h>

#define ANIMATION_CODEC_PACKED_ROTATION 9

struct s_packed_rotation_track
{
    short minimum[4];
    unsigned int offset;       // of the channel's bits, from the codec header
    unsigned char width[4];    // bits a component, 0..16
};
typedef char packed_rotation_track_size[(sizeof(s_packed_rotation_track) == 16) ? 1 : -1];

namespace animation_codec_detail
{
    // The 8-byte key of `channel` at `frame`, as codec 3 holds it after the loader's swap.
    __forceinline void animation_codecs_packed_key(const s_fullframe_codec_header *header, long channel, long frame,
        short *key)
    {
        const s_packed_rotation_track *track =
            (const s_packed_rotation_track *)((const char *)header + 0x20) + channel;
        const unsigned char *bits = (const unsigned char *)header + track->offset;
        unsigned long position = (unsigned long)frame *
            ((unsigned long)track->width[0] + track->width[1] + track->width[2] + track->width[3]);
        for (long c = 0; c < 4; c++)
        {
            const unsigned int width = track->width[c];
            unsigned int word;
            memcpy(&word, bits + (position >> 3), sizeof(word));
            key[c] = (short)(track->minimum[c] + (int)((word >> (position & 7)) & ((1u << width) - 1u)));
            position += width;
        }
    }
}

// codec 3's c_8byte_quantized_rotation_only_codec with the key put back together first
struct c_packed_rotation_codec
{
    typedef s_fullframe_codec_header header_type;

    static __forceinline void decompress_rotation(const header_type *header, long node, long frame0, long frame1,
        real w0, real w1, real_orientation *out, __vector4 scale, __vector4 bias,
        __vector4 key_scale, __vector4 key_bias)
    {
        short key[4];
        animation_codec_detail::animation_codecs_packed_key(header, node, frame0, key);
        __stvx(animation_codec_detail::animation_codecs_normalize(
            animation_codec_detail::animation_codecs_unpack(__vzero(), key, scale, bias)), &out->rotation, 0);
    }

    static __forceinline void decompress_translation(const header_type *header, long node, long frame0, long frame1,
        real w0, real w1, real_orientation *out)
    {
        c_8byte_quantized_rotation_only_codec::decompress_translation(header, node, frame0, frame1, w0, w1, out);
    }

    static __forceinline void decompress_scale(const header_type *header, long node, long frame0, long frame1,
        real w0, real w1, real_orientation *out)
    {
        c_8byte_quantized_rotation_only_codec::decompress_scale(header, node, frame0, frame1, w0, w1, out);
    }
};

// codec 3's c_8byte_quantized_rotation_only_interpolated_codec with the two keys put back together first
struct c_packed_rotation_interpolated_codec
{
    typedef s_fullframe_codec_header header_type;

    static __forceinline void decompress_rotation(const header_type *header, long node, long frame0, long frame1,
        const real &w0, const real &w1, real_orientation *out, __vector4 scale, __vector4 bias,
        __vector4 key_scale, __vector4 key_bias)
    {
        short key0[4], key1[4];
        animation_codec_detail::animation_codecs_packed_key(header, node, frame0, key0);
        animation_codec_detail::animation_codecs_packed_key(header, node, frame1, key1);
        __vector4 zero = __vzero();
        __vector4 s0 = zero;
        __vector4 s1 = zero;
        __loadunalignedvectorelement(s0, &w0, 0);
        __loadunalignedvectorelement(s1, &w1, 0);
        s0 = __vspltw(s0, 0);
        s1 = __vspltw(s1, 0);
        __vector4 a = animation_codec_detail::animation_codecs_unpack(zero, key0, key_scale, key_bias);
        __vector4 b = animation_codec_detail::animation_codecs_unpack(zero, key1, key_scale, key_bias);
        __vector4 v = __vmaddfp(b, s0, __vmulfp(a, s1));
        __stvx(animation_codec_detail::animation_codecs_normalize(v), &out->rotation, 0);
    }

    static __forceinline void decompress_translation(const header_type *header, long node, long frame0, long frame1,
        real w0, real w1, real_orientation *out)
    {
        c_8byte_quantized_rotation_only_interpolated_codec::decompress_translation(header, node, frame0, frame1, w0,
            w1, out);
    }

    static __forceinline void decompress_scale(const header_type *header, long node, long frame0, long frame1,
        real w0, real w1, real_orientation *out)
    {
        c_8byte_quantized_rotation_only_interpolated_codec::decompress_scale(header, node, frame0, frame1, w0, w1,
            out);
    }
};

#endif
