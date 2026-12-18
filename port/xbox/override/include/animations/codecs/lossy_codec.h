#ifndef ANIMATIONS_CODECS_LOSSY_CODEC_H
#define ANIMATIONS_CODECS_LOSSY_CODEC_H

// The console's animation codec 10 (port/xbox/tools/h3x_animpack.py --lossy writes it). It is codec 3, "8-byte
// quantized rotation only", stored with fewer keys and coarser numbers, within a tolerance the packer checks frame by
// frame (build 89: 0.1 degree a bone and 0.5 mm, a quarter of that in first-person animations):
//   - a channel keeps only the keys that the straight blend between its neighbours does not reproduce; the kept frames
//     are a bit mask (bit f of the little-endian bytes = frame f; the first and the last frame always kept), none when
//     every frame is kept;
//   - a rotation key is codec 3's four 16-bit components, each stored as (value - minimum) >> shift in as many bits as
//     the channel's range needs; a frame between two kept keys is the blend of their decoded components (codec 3's own
//     unpack), normalised as codec 3 normalises;
//   - a translation (scale) key is three numbers (one) on a grid of `step` from `low`, in as many bits as its range
//     needs, blended the same way.
//   +0x00  the s_fullframe_codec_header words up to +0x20 (the strides stay codec 3's: keys x 8, x 12, x 4); the
//          translation and scale offsets point at their records
//   +0x20  one s_lossy_rotation_track a rotation channel, then the translation and scale records
//   then each channel's mask and bits (bytes; masks a whole number of 32-bit words), 4 bytes of padding (a key is read
//   as 32-bit words).
// The loader byte-swaps the records (port/data/resource_swap.cpp case 10); masks and bits are bytes.

#include "animations/codecs/quantized_rotation_codec.h"
#include <string.h>

#define ANIMATION_CODEC_LOSSY 10

struct s_lossy_rotation_track
{
    short minimum[4];
    unsigned int bits;         // offset of the keys' bits, from the codec header
    unsigned int mask;         // offset of the kept frames' mask; 0: every frame kept
    unsigned char width[4];    // bits a component, 0..16
    unsigned char shift;       // a component is minimum + (stored << shift)
    unsigned char pad[3];
};
typedef char lossy_rotation_track_size[(sizeof(s_lossy_rotation_track) == 24) ? 1 : -1];

struct s_lossy_translation_track
{
    float low[3];
    float step;
    unsigned int bits;
    unsigned int mask;
    unsigned char width[3];
    unsigned char pad[5];
};
typedef char lossy_translation_track_size[(sizeof(s_lossy_translation_track) == 32) ? 1 : -1];

struct s_lossy_scale_track
{
    float low;
    float step;
    unsigned int bits;
    unsigned int mask;
    unsigned char width;
    unsigned char pad[3];
};
typedef char lossy_scale_track_size[(sizeof(s_lossy_scale_track) == 20) ? 1 : -1];

namespace animation_codec_lossy
{
    struct s_segment
    {
        long a, b;             // the kept frames either side (a == b at the last kept frame)
        unsigned long index;   // the key number of frame a
    };

    __forceinline unsigned long count_bits(unsigned long value)
    {
        unsigned int x = (unsigned int)value;   // 32-bit arithmetic (the host test's long is 64 bits)
        x = x - ((x >> 1) & 0x55555555u);
        x = (x & 0x33333333u) + ((x >> 2) & 0x33333333u);
        return (unsigned int)(((x + (x >> 4)) & 0x0f0f0f0fu) * 0x01010101u) >> 24;
    }

    __forceinline unsigned long mask_word(const unsigned char *mask, unsigned long word)
    {
        unsigned int value;
        memcpy(&value, mask + word * 4, sizeof(value));
        return value;
    }

    // the kept frames around `frame` (0 <= frame < frames)
    __forceinline void find(const unsigned char *header, unsigned int mask_offset, long frames, long frame,
        s_segment *s)
    {
        if (frame >= frames) frame = frames - 1;
        if (frame < 0) frame = 0;
        if (!mask_offset)
        {
            s->a = frame;
            s->b = frame + 1 < frames ? frame + 1 : frame;
            s->index = (unsigned long)frame;
            return;
        }
        const unsigned char *mask = header + mask_offset;
        unsigned long word = (unsigned long)frame >> 5;
        unsigned long rank = 0;
        for (unsigned long w = 0; w < word; w++)
            rank += count_bits(mask_word(mask, w));
        unsigned long here = mask_word(mask, word) & (0xffffffffu >> (31 - ((unsigned long)frame & 31)));
        rank += count_bits(here);
        while (!here)          // frame 0 is always kept: an earlier word has a bit
            here = mask_word(mask, --word);
        s->a = (long)(word * 32 + 31 - __builtin_clz((unsigned int)here));
        s->index = rank - 1;
        if (s->a >= frames - 1)
        {
            s->b = s->a;
            return;
        }
        unsigned long next = (unsigned long)s->a + 1;
        word = next >> 5;
        unsigned long above = mask_word(mask, word) & (0xffffffffu << (next & 31));
        while (!above)         // the last frame is always kept
            above = mask_word(mask, ++word);
        s->b = (long)(word * 32 + __builtin_ctz((unsigned int)above));
    }

    // key `index` of a channel: `count` components of `width` bits each, packed key after key
    __forceinline void key_values(const unsigned char *bits, unsigned long index, const unsigned char *width,
        long count, unsigned long *out)
    {
        unsigned long key_bits = 0;
        for (long c = 0; c < count; c++) key_bits += width[c];
        unsigned long position = index * key_bits;
        for (long c = 0; c < count; c++)
        {
            unsigned int word;
            memcpy(&word, bits + (position >> 3), sizeof(word));
            out[c] = (word >> (position & 7)) & ((1u << width[c]) - 1u);
            position += width[c];
        }
    }

    __forceinline void rotation_key(const unsigned char *header, const s_lossy_rotation_track *track,
        unsigned long index, short *key)
    {
        unsigned long values[4];
        key_values(header + track->bits, index, track->width, 4, values);
        for (long c = 0; c < 4; c++)
            key[c] = (short)(track->minimum[c] + (long)(values[c] << track->shift));
    }

    __forceinline void linear_key(const unsigned char *header, unsigned int bits, const unsigned char *width,
        const float *low, float step, long count, unsigned long index, float *out)
    {
        unsigned long values[3];
        key_values(header + bits, index, width, count, values);
        for (long c = 0; c < count; c++)
            out[c] = low[c] + (float)(long)values[c] * step;
    }

    __forceinline float segment_weight(const s_segment &s, long frame)
    {
        if (s.b == s.a) return 0.0f;
        if (frame <= s.a) return 0.0f;
        if (frame >= s.b) return 1.0f;
        return (float)(frame - s.a) / (float)(s.b - s.a);
    }

    __forceinline bool in_segment(const s_segment &s, long frame)
    {
        return frame >= s.a && frame <= s.b;
    }

    // a translation (count 3) or scale (count 1) at a frame
    __forceinline void linear_at(const unsigned char *header, unsigned int bits, unsigned int mask,
        const unsigned char *width, const float *low, float step, long count, long frames, long frame, float *out)
    {
        s_segment s;
        find(header, mask, frames, frame, &s);
        float a[3], b[3];
        linear_key(header, bits, width, low, step, count, s.index, a);
        const float t = segment_weight(s, frame);
        if (t == 0.0f)
        {
            for (long c = 0; c < count; c++) out[c] = a[c];
            return;
        }
        linear_key(header, bits, width, low, step, count, s.index + 1, b);
        for (long c = 0; c < count; c++) out[c] = (b[c] - a[c]) * t + a[c];
    }

    __forceinline const s_lossy_rotation_track *rotation_track(const s_fullframe_codec_header *header, long node)
    {
        return (const s_lossy_rotation_track *)((const char *)header + 0x20) + node;
    }
    __forceinline const s_lossy_translation_track *translation_track(const s_fullframe_codec_header *header,
        long node)
    {
        return (const s_lossy_translation_track *)((const char *)header + header->translation_offset.byte_offset) +
            node;
    }
    __forceinline const s_lossy_scale_track *scale_track(const s_fullframe_codec_header *header, long node)
    {
        return (const s_lossy_scale_track *)((const char *)header + header->scale_offset.byte_offset) + node;
    }

    __forceinline void translation_at(const s_fullframe_codec_header *header, long node, long frame, float *out)
    {
        const s_lossy_translation_track *track = translation_track(header, node);
        linear_at((const unsigned char *)header, track->bits, track->mask, track->width, track->low, track->step, 3,
            header->translation_stride / 12, frame, out);
    }

    __forceinline float scale_at(const s_fullframe_codec_header *header, long node, long frame)
    {
        const s_lossy_scale_track *track = scale_track(header, node);
        float out;
        linear_at((const unsigned char *)header, track->bits, track->mask, &track->width, &track->low, track->step, 1,
            header->scale_stride / 4, frame, &out);
        return out;
    }

    // the two kept keys around `frame` and the weight of the second (the host test and the codec)
    __forceinline float rotation_keys(const s_fullframe_codec_header *header, long node, long frame, s_segment *s,
        short *key0, short *key1)
    {
        const s_lossy_rotation_track *track = rotation_track(header, node);
        find((const unsigned char *)header, track->mask, header->rotation_stride / 8, frame, s);
        rotation_key((const unsigned char *)header, track, s->index, key0);
        const float t = segment_weight(*s, frame);
        if (t == 0.0f)
            memcpy(key1, key0, 4 * sizeof(short));
        else
            rotation_key((const unsigned char *)header, track, s->index + 1, key1);
        return t;
    }

    // the unnormalised rotation at a frame: codec 3's unpack of the two kept keys, blended
    __forceinline __vector4 rotation_at(const s_fullframe_codec_header *header, long node, long frame,
        __vector4 scale, __vector4 bias)
    {
        s_segment s;
        short key0[4], key1[4];
        const float t = rotation_keys(header, node, frame, &s, key0, key1);
        __vector4 zero = __vzero();
        __vector4 a = animation_codec_detail::animation_codecs_unpack(zero, key0, scale, bias);
        if (t == 0.0f) return a;
        const float u = 1.0f - t;
        __vector4 b = animation_codec_detail::animation_codecs_unpack(zero, key1, scale, bias);
        __vector4 st = zero, su = zero;
        __loadunalignedvectorelement(st, &t, 0);
        __loadunalignedvectorelement(su, &u, 0);
        st = __vspltw(st, 0);
        su = __vspltw(su, 0);
        return __vmaddfp(b, st, __vmulfp(a, su));
    }
}

// codec 3's c_8byte_quantized_rotation_only_codec over the kept keys
struct c_lossy_codec
{
    typedef s_fullframe_codec_header header_type;

    static __forceinline void decompress_rotation(const header_type *header, long node, long frame0, long frame1,
        real w0, real w1, real_orientation *out, __vector4 scale, __vector4 bias,
        __vector4 key_scale, __vector4 key_bias)
    {
        __stvx(animation_codec_detail::animation_codecs_normalize(
            animation_codec_lossy::rotation_at(header, node, frame0, scale, bias)), &out->rotation, 0);
    }

    static __forceinline void decompress_translation(const header_type *header, long node, long frame0, long frame1,
        real w0, real w1, real_orientation *out)
    {
        float v[3];
        animation_codec_lossy::translation_at(header, node, frame0, v);
        memcpy(&out->translation, v, sizeof(v));
    }

    static __forceinline void decompress_scale(const header_type *header, long node, long frame0, long frame1,
        real w0, real w1, real_orientation *out)
    {
        out->scale = animation_codec_lossy::scale_at(header, node, frame0);
    }
};

// codec 3's c_8byte_quantized_rotation_only_interpolated_codec over the kept keys: each frame as above, then codec 3's
// blend of the two frames
struct c_lossy_interpolated_codec
{
    typedef s_fullframe_codec_header header_type;

    static __forceinline void decompress_rotation(const header_type *header, long node, long frame0, long frame1,
        const real &w0, const real &w1, real_orientation *out, __vector4 scale, __vector4 bias,
        __vector4 key_scale, __vector4 key_bias)
    {
        __vector4 zero = __vzero();
        __vector4 s0 = zero;
        __vector4 s1 = zero;
        __loadunalignedvectorelement(s0, &w0, 0);
        __loadunalignedvectorelement(s1, &w1, 0);
        s0 = __vspltw(s0, 0);
        s1 = __vspltw(s1, 0);
        __vector4 a = animation_codec_lossy::rotation_at(header, node, frame0, key_scale, key_bias);
        __vector4 b = animation_codec_lossy::rotation_at(header, node, frame1, key_scale, key_bias);
        __vector4 v = __vmaddfp(b, s0, __vmulfp(a, s1));
        __stvx(animation_codec_detail::animation_codecs_normalize(v), &out->rotation, 0);
    }

    static __forceinline void decompress_translation(const header_type *header, long node, long frame0, long frame1,
        real w0, real w1, real_orientation *out)
    {
        real_point3d a, b;
        animation_codec_lossy::translation_at(header, node, frame0, &a.x);
        animation_codec_lossy::translation_at(header, node, frame1, &b.x);
        animation_codec_detail::animation_codecs_translation_interpolate(&a, &b, w0, &out->translation);
    }

    static __forceinline void decompress_scale(const header_type *header, long node, long frame0, long frame1,
        real w0, real w1, real_orientation *out)
    {
        const real a = animation_codec_lossy::scale_at(header, node, frame0);
        const real b = animation_codec_lossy::scale_at(header, node, frame1);
        out->scale = (b - a) * w0 + a;
    }
};

#endif
