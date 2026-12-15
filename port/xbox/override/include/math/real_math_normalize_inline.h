#ifndef MATH_REAL_MATH_NORMALIZE_INLINE_H
#define MATH_REAL_MATH_NORMALIZE_INLINE_H
// The original Xbox (port/xbox/override/include: this header is include/math/real_math_normalize_inline.h with the
// change below)
#include "math/real_math.h"
#include <math.h>

inline float normalize3d(real_vector3d *vector)
{
    // (fast78) The length with SSE's own square root (SQRTSS) instead of real_math.h's square_root, which widens the
    // float to a double for the x87 (a store, FLD, FSQRT, FSTP and a load: the store-to-load trips and the x87's
    // square root at double precision). The same float, bit for bit: the x87's root rounded to 53 or 64 bits and then
    // to 24 is the correctly rounded float root (a square root rounded twice is exact when the first precision is at
    // least twice the second plus two), negative inputs give the same default NaN, NaNs keep their payloads (both
    // quieten a signalling one the same way), and -0, +inf and denormals come through alike (a root of a float is
    // never a denormal). Proven over all 2^32 inputs at x87 precision 24, 53 and 64 (spatial/tests/sqrt).
    // (__builtin_elementwise_sqrt: LLVM's IEEE square root, never a library call; __builtin_sqrtf becomes the CRT's
    // sqrtf here, which is the x87 one again)
    float length = __builtin_elementwise_sqrt(magnitude_squared3d(vector));
    if (!(fabsf(length - 0.0f) < k_real_epsilon))
        scale_vector3d(vector, 1.0f / length, vector);
    else
        length = 0.0f;
    return length;
}

#endif
