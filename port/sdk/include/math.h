/*
 * Port override of the XDK's math.h (searched ahead of port/sdk/xbox-api/include).
 *
 * On 64-bit (HALO3_64BIT), inline fabs, fabsf, sqrt, and sqrtf directly to hardware SSE2
 * instructions (andps/andpd/sqrtss/sqrtsd) via Clang builtins so game TUs do not go through
 * the MS-ABI __ms_fabs/__ms_sqrt trampolines into libm.so.6.
 *
 * IEEE-754 parity:
 * - __builtin_fabs / __builtin_fabsf clear the sign bit (andpd/andps): fabs(-0.0) == +0.0, NaN preserved.
 * - __builtin_elementwise_sqrt lowers to sqrtsd/sqrtss: sqrt(-0.0) == -0.0, sqrt(NaN) == NaN, sqrt(-1.0) == NaN.
 *
 * The original Xbox (HALO3_VMX_INLINE, port/xbox/build/xbox.cmake; its processor has SSE1 only) inlines fabs, fabsf
 * and sqrtf, the three the game calls most (2 to 4% of each of its threads went to calls of them in nxdk's library):
 * fabs and fabsf clear the sign bit, as the library does; sqrtf is sqrtss, the correctly rounded single square root,
 * which is what the XDK's sqrtf, (float)sqrt((double)x) on the x87, always gave (a square root rounded first to 53
 * or 64 bits and then to 24 is rounded correctly: 53 >= 2 * 24 + 2). sqrt, floor and ceil stay the library's.
 *
 * On 32-bit (build-pc/lin) and Xbox 360, this header is a pure #include_next pass-through.
 */
#include_next <math.h>

#if defined(HALO3_VMX_INLINE) && !defined(HALO3_64BIT) && !defined(PORT_SDK_MATH_H)
#define PORT_SDK_MATH_H
#ifdef __cplusplus
extern "C" {
__attribute__((always_inline)) inline double __cdecl fabs(double _X)
{
    return __builtin_fabs(_X);
}
}
#else
static __attribute__((always_inline)) inline double port_math_fabs(double _X)
{
    return __builtin_fabs(_X);
}
#define fabs(x) port_math_fabs((x))
#endif
/* (fabsf of any argument: rounding to a float and taking the magnitude give the same in either order) */
static __attribute__((always_inline)) inline float port_math_fabsf(float _X)
{
    return __builtin_fabsf(_X);
}
/* sqrtf of a float is sqrtss; of anything else (a double expression, which a float would round first) it stays the
XDK's (float)sqrt((double)x) */
#ifdef __cplusplus
extern "C++" {
static __attribute__((always_inline)) inline float port_math_sqrtf(float _X)
{
    return __builtin_elementwise_sqrt(_X);
}
static __attribute__((always_inline)) inline float port_math_sqrtf(double _X)
{
    return (float)sqrt(_X);
}
template <typename port_math_type>
static __attribute__((always_inline)) inline float port_math_sqrtf(port_math_type _X)
{
    return (float)sqrt((double)_X);
}
}
#else
static __attribute__((always_inline)) inline float port_math_sqrtf(double _X)
{
    const float single = (float)_X;
    if ((double)single == _X)
        return __builtin_elementwise_sqrt(single);
    return (float)sqrt(_X);
}
#endif
#undef fabsf
#undef sqrtf
#define fabsf(x) port_math_fabsf((x))
#define sqrtf(x) port_math_sqrtf((x))
#endif /* HALO3_VMX_INLINE && !HALO3_64BIT && !PORT_SDK_MATH_H */

#if defined(HALO3_64BIT) && !defined(PORT_SDK_MATH_H)
#define PORT_SDK_MATH_H

static __attribute__((always_inline)) inline double port_math_floor_impl(double _X)
{
    unsigned long long bits;
    __builtin_memcpy(&bits, &_X, 8);
    if ((bits & 0x7fffffffffffffffULL) >= 0x4330000000000000ULL)
        return _X;
    double fi = (double)(long long)_X;
    if (fi > _X)
        fi -= 1.0;
    if (fi == 0.0 && (bits >> 63))
        return -0.0;
    return fi;
}

static __attribute__((always_inline)) inline double port_math_ceil_impl(double _X)
{
    unsigned long long bits;
    __builtin_memcpy(&bits, &_X, 8);
    if ((bits & 0x7fffffffffffffffULL) >= 0x4330000000000000ULL)
        return _X;
    double fi = (double)(long long)_X;
    if (fi < _X)
        fi += 1.0;
    if (fi == 0.0 && (bits >> 63))
        return -0.0;
    return fi;
}

static __attribute__((always_inline)) inline float port_math_floorf(float _X)
{
    unsigned int bits;
    __builtin_memcpy(&bits, &_X, 4);
    if ((bits & 0x7fffffffu) >= 0x4b000000u)
        return _X;
    float fi = (float)(int)_X;
    if (fi > _X)
        fi -= 1.0f;
    if (fi == 0.0f && (bits >> 31))
        return -0.0f;
    return fi;
}

static __attribute__((always_inline)) inline float port_math_ceilf(float _X)
{
    unsigned int bits;
    __builtin_memcpy(&bits, &_X, 4);
    if ((bits & 0x7fffffffu) >= 0x4b000000u)
        return _X;
    float fi = (float)(int)_X;
    if (fi < _X)
        fi += 1.0f;
    if (fi == 0.0f && (bits >> 31))
        return -0.0f;
    return fi;
}

#ifdef __cplusplus
extern "C" {
__attribute__((always_inline)) inline double __cdecl fabs(double _X)
{
    return __builtin_fabs(_X);
}
__attribute__((always_inline)) inline double __cdecl sqrt(double _X)
{
    return __builtin_elementwise_sqrt(_X);
}
__attribute__((always_inline)) inline double __cdecl floor(double _X)
{
    return port_math_floor_impl(_X);
}
__attribute__((always_inline)) inline double __cdecl ceil(double _X)
{
    return port_math_ceil_impl(_X);
}
}

static __attribute__((always_inline)) inline float port_math_fabsf(float _X)
{
    return __builtin_fabsf(_X);
}
static __attribute__((always_inline)) inline float port_math_sqrtf(float _X)
{
    return __builtin_elementwise_sqrt(_X);
}
#define fabsf(x) port_math_fabsf((x))
#define sqrtf(x) port_math_sqrtf((x))
#define floorf(x) port_math_floorf((x))
#define ceilf(x) port_math_ceilf((x))
#else
static __attribute__((always_inline)) inline double port_math_fabs(double _X)
{
    return __builtin_fabs(_X);
}
static __attribute__((always_inline)) inline double port_math_sqrt(double _X)
{
    return __builtin_elementwise_sqrt(_X);
}
static __attribute__((always_inline)) inline float port_math_fabsf(float _X)
{
    return __builtin_fabsf(_X);
}
static __attribute__((always_inline)) inline float port_math_sqrtf(float _X)
{
    return __builtin_elementwise_sqrt(_X);
}
#undef fabsf
#undef sqrtf
#undef floorf
#undef ceilf
#define fabs(x) port_math_fabs((x))
#define sqrt(x) port_math_sqrt((x))
#define floor(x) port_math_floor_impl((x))
#define ceil(x) port_math_ceil_impl((x))
#define fabsf(x) port_math_fabsf((x))
#define sqrtf(x) port_math_sqrtf((x))
#define floorf(x) port_math_floorf((x))
#define ceilf(x) port_math_ceilf((x))
#endif

#endif /* HALO3_64BIT && !PORT_SDK_MATH_H */
