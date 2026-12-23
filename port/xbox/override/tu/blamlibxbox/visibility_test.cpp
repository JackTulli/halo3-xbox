// blamlibxbox/visibility_test.obj: from the records 0x156de0
// @flags /TP /O2 /Oc
// The original Xbox (port/xbox/override: this file is the game's with the change below)
#include <ppcintrinsics.h>
#include <vectorintrinsics.h>
// match: 0x156de0: keep the prior declaration before the helper definitions; check 7 lost provenance without it.
#include "visibility/visibility_test.h"



static __forceinline unsigned int visibility_test_vector4_equal_int_r(__vector4 a, __vector4 b)
{
    unsigned int cr = 0;
    __vcmpequwR(a, b, &cr);
    return cr;
}

#define visibility_test_comparison_all_true(cr) (((cr) & 0x80) != 0)

static __forceinline __vector4 visibility_test_negate(__vector4 v)
{
    __vector4 sign_mask = __vspltisw(-1);
    sign_mask = __vslw(sign_mask, sign_mask);
    return __vxor(v, sign_mask);
}

#if defined(HALO3_VMX_INLINE) && !defined(HALO3_64BIT)
// (fast78) The Pentium III has SSE1 only: the port's VMX compares and masks (port/sdk/include/vectorintrinsics.h) are
// vectors of integers there, which the compiler makes one lane at a time (48 ucomiss/setbe and the byte logic after
// them: 2.2% of the render thread). The same tests as SSE1's packed instructions: CMPLTPS is the ordered compare in
// each lane (false where either side is a NaN), as __vcmpgtfp's vector `>` with its operands swapped; ORPS and ANDPS
// combine the all-ones / zero lanes bit for bit; MOVMSKPS reads each lane's sign, which for such a lane is the lane.
// In asm because the compiler turns the packed builtins back into the integer vectors it then splits.
typedef float visibility_test_lanes __attribute__((vector_size(16)));

static __forceinline visibility_test_lanes visibility_test_to_lanes(__vector4 v)
{
    visibility_test_lanes lanes;
    __builtin_memcpy(&lanes, &v, 16);
    return lanes;
}

// all ones in the lanes where a < b
static __forceinline visibility_test_lanes visibility_test_less(visibility_test_lanes a, visibility_test_lanes b)
{
    __asm__("{cmpltps %1, %0|cmpltps %0, %1}" : "+x"(a) : "x"(b));
    return a;
}

static __forceinline visibility_test_lanes visibility_test_or(visibility_test_lanes a, visibility_test_lanes b)
{
    __asm__("{orps %1, %0|orps %0, %1}" : "+x"(a) : "x"(b));
    return a;
}

static __forceinline visibility_test_lanes visibility_test_and(visibility_test_lanes a, visibility_test_lanes b)
{
    __asm__("{andps %1, %0|andps %0, %1}" : "+x"(a) : "x"(b));
    return a;
}

// the lanes' sign bits, lane 0 in bit 0
static __forceinline int visibility_test_signs(visibility_test_lanes a)
{
    int signs;
    __asm__("{movmskps %1, %0|movmskps %0, %1}" : "=r"(signs) : "x"(a));
    return signs;
}
#endif

// @address 0x156de0 ?visibility_volume_test_sphere_vmx@@YAJU__vector4@@0000000@Z
long visibility_volume_test_sphere_vmx(__vector4 center, __vector4 radius, __vector4 plane0, __vector4 plane1,
    __vector4 plane2, __vector4 plane3, __vector4 plane4, __vector4 plane5)
{
#if defined(HALO3_VMX_INLINE) && !defined(HALO3_64BIT)
    // (fast78) the same distances (__vmsum4fp), each folded into both masks as soon as it is made
    const visibility_test_lanes r = visibility_test_to_lanes(radius);
    const visibility_test_lanes negative_r = visibility_test_to_lanes(visibility_test_negate(radius));
    visibility_test_lanes distance = visibility_test_to_lanes(__vmsum4fp(center, plane0));
    // outside: distance > radius; inside: -radius > distance
    visibility_test_lanes outside = visibility_test_less(r, distance);
    visibility_test_lanes inside = visibility_test_less(distance, negative_r);
    distance = visibility_test_to_lanes(__vmsum4fp(center, plane1));
    outside = visibility_test_or(outside, visibility_test_less(r, distance));
    inside = visibility_test_and(inside, visibility_test_less(distance, negative_r));
    distance = visibility_test_to_lanes(__vmsum4fp(center, plane2));
    outside = visibility_test_or(outside, visibility_test_less(r, distance));
    inside = visibility_test_and(inside, visibility_test_less(distance, negative_r));
    distance = visibility_test_to_lanes(__vmsum4fp(center, plane3));
    outside = visibility_test_or(outside, visibility_test_less(r, distance));
    inside = visibility_test_and(inside, visibility_test_less(distance, negative_r));
    distance = visibility_test_to_lanes(__vmsum4fp(center, plane4));
    outside = visibility_test_or(outside, visibility_test_less(r, distance));
    inside = visibility_test_and(inside, visibility_test_less(distance, negative_r));
    distance = visibility_test_to_lanes(__vmsum4fp(center, plane5));
    outside = visibility_test_or(outside, visibility_test_less(r, distance));
    inside = visibility_test_and(inside, visibility_test_less(distance, negative_r));
    // (__vcmpequwR against all ones: every lane set)
    if (visibility_test_signs(outside) == 0xF)
        return 0;
    return visibility_test_signs(inside) == 0xF ? 2 : 1;
#else
    __vector4 distance0 = __vmsum4fp(center, plane0);
    __vector4 distance1 = __vmsum4fp(center, plane1);
    __vector4 distance2 = __vmsum4fp(center, plane2);
    __vector4 distance3 = __vmsum4fp(center, plane3);
    __vector4 distance4 = __vmsum4fp(center, plane4);
    __vector4 distance5 = __vmsum4fp(center, plane5);
    __vector4 outside = __vcmpgtfp(distance0, radius);
    outside = __vor(outside, __vcmpgtfp(distance1, radius));
    outside = __vor(outside, __vcmpgtfp(distance2, radius));
    outside = __vor(outside, __vcmpgtfp(distance3, radius));
    outside = __vor(outside, __vcmpgtfp(distance4, radius));
    outside = __vor(outside, __vcmpgtfp(distance5, radius));
    __vector4 inside = __vcmpgtfp(visibility_test_negate(radius), distance0);
    inside = __vand(inside, __vcmpgtfp(visibility_test_negate(radius), distance1));
    inside = __vand(inside, __vcmpgtfp(visibility_test_negate(radius), distance2));
    inside = __vand(inside, __vcmpgtfp(visibility_test_negate(radius), distance3));
    inside = __vand(inside, __vcmpgtfp(visibility_test_negate(radius), distance4));
    inside = __vand(inside, __vcmpgtfp(visibility_test_negate(radius), distance5));
    if (visibility_test_comparison_all_true(visibility_test_vector4_equal_int_r(outside, __vspltisw(-1))))
        return 0;
    return visibility_test_comparison_all_true(visibility_test_vector4_equal_int_r(inside, __vspltisw(-1))) ? 2 : 1;
#endif
}
