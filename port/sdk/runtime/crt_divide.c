// port/sdk/runtime: the MSVC 64-bit division helpers. Compiled code calls them for / and % on 64-bit integers:
// both operands on the stack, the helper pops them (stdcall), the result in edx:eax. Their linker names are fixed:
// __alldiv in COFF (the C name _alldiv with COFF's underscore) and _alldiv in ELF, where the MS-ABI game objects
// name it without the prefix; the asm labels give exactly that name, with no stdcall decoration.
#include "port_runtime.h"

#if defined(__i386__)
#define PORT_CRT_STDCALL __attribute__((stdcall))
#else
#define PORT_CRT_STDCALL
#endif

#ifdef _WIN32
#define PORT_CRT_HELPER(name) __asm__("_" #name)
#else
#define PORT_CRT_HELPER(name) __asm__(#name)
#endif

#if defined(__i386__) || defined(__x86_64__)
// (build 99) The processor's own 64-by-32-bit division, one or two of them, in place of 64 rounds of shift and
// subtract: about a hundred clocks for about a thousand, ten thousand times a second (the profile's busiest
// function). Its quotient must fit 32 bits: `high` is below `divisor` at every use.
static inline unsigned int port_divide_step(unsigned int high, unsigned int low, unsigned int divisor,
    unsigned int *rest)
{
    unsigned int quotient;
    __asm__("divl %4" : "=a"(quotient), "=d"(*rest) : "a"(low), "d"(high), "rm"(divisor) : "cc");
    return quotient;
}

static unsigned long long port_udivmod(unsigned long long dividend, unsigned long long divisor,
    unsigned long long *remainder)
{
    const unsigned int divisor_high = (unsigned int)(divisor >> 32), divisor_low = (unsigned int)divisor;
    unsigned long long quotient, rest;
    unsigned int carried;
    if (divisor == 0) {
        port_write_error("port: 64-bit division by zero\n");
        port_exit(4);
    }
    if (divisor_high == 0) {
        const unsigned int high = (unsigned int)(dividend >> 32);
        unsigned int quotient_high = 0, quotient_low;
        carried = high;
        if (high >= divisor_low)
            quotient_high = port_divide_step(0, high, divisor_low, &carried);
        quotient_low = port_divide_step(carried, (unsigned int)dividend, divisor_low, &carried);
        quotient = ((unsigned long long)quotient_high << 32) | quotient_low;
        rest = carried;
    } else {
        // the divisor's top 32 bits, its first bit set, into half the dividend: the quotient or one more; taken one
        // too small, then put right
        const int shift = __builtin_clz(divisor_high);
        const unsigned long long half = dividend >> 1;
        const unsigned int top = (unsigned int)((divisor << shift) >> 32);
        quotient = port_divide_step((unsigned int)(half >> 32), (unsigned int)half, top, &carried);
        quotient = (quotient << shift) >> 31;
        if (quotient != 0)
            quotient--;
        rest = dividend - quotient * divisor;
        if (rest >= divisor) {
            rest -= divisor;
            quotient++;
        }
    }
    if (remainder != 0)
        *remainder = rest;
    return quotient;
}
#else
// Shift-and-subtract: it must not use 64-bit division itself.
static unsigned long long port_udivmod(unsigned long long dividend, unsigned long long divisor,
    unsigned long long *remainder)
{
    unsigned long long quotient = 0, rest = 0;
    if (divisor == 0) {
        port_write_error("port: 64-bit division by zero\n");
        port_exit(4);
    }
    for (int bit = 63; bit >= 0; bit--) {
        rest = (rest << 1) | ((dividend >> bit) & 1);
        if (rest >= divisor) {
            rest -= divisor;
            quotient |= 1ull << bit;
        }
    }
    if (remainder != 0)
        *remainder = rest;
    return quotient;
}
#endif

static unsigned long long port_magnitude(long long value)
{
    return value < 0 ? 0 - (unsigned long long)value : (unsigned long long)value;
}

PORT_CRT_STDCALL unsigned long long port_aulldiv(unsigned long long dividend, unsigned long long divisor)
    PORT_CRT_HELPER(_aulldiv);
PORT_CRT_STDCALL unsigned long long port_aullrem(unsigned long long dividend, unsigned long long divisor)
    PORT_CRT_HELPER(_aullrem);
PORT_CRT_STDCALL long long port_alldiv(long long dividend, long long divisor) PORT_CRT_HELPER(_alldiv);
PORT_CRT_STDCALL long long port_allrem(long long dividend, long long divisor) PORT_CRT_HELPER(_allrem);

PORT_CRT_STDCALL unsigned long long port_aulldiv(unsigned long long dividend, unsigned long long divisor)
{
    return port_udivmod(dividend, divisor, 0);
}

PORT_CRT_STDCALL unsigned long long port_aullrem(unsigned long long dividend, unsigned long long divisor)
{
    unsigned long long remainder;
    port_udivmod(dividend, divisor, &remainder);
    return remainder;
}

PORT_CRT_STDCALL long long port_alldiv(long long dividend, long long divisor)
{
    unsigned long long quotient = port_udivmod(port_magnitude(dividend), port_magnitude(divisor), 0);
    return (dividend < 0) != (divisor < 0) ? (long long)(0 - quotient) : (long long)quotient;
}

PORT_CRT_STDCALL long long port_allrem(long long dividend, long long divisor)
{
    unsigned long long remainder;
    port_udivmod(port_magnitude(dividend), port_magnitude(divisor), &remainder);
    return dividend < 0 ? (long long)(0 - remainder) : (long long)remainder;
}

#ifdef _WIN32
// libgcc's names for the unsigned 64-bit helpers (cdecl), which MinGW's import library code calls (libmsvcrt.a's
// _time64 shim): the same arithmetic.
unsigned long long port_udivdi3(unsigned long long dividend, unsigned long long divisor) __asm__("___udivdi3");
unsigned long long port_umoddi3(unsigned long long dividend, unsigned long long divisor) __asm__("___umoddi3");
unsigned long long port_udivdi3(unsigned long long dividend, unsigned long long divisor)
{
    return port_udivmod(dividend, divisor, 0);
}
unsigned long long port_umoddi3(unsigned long long dividend, unsigned long long divisor)
{
    unsigned long long remainder;
    port_udivmod(dividend, divisor, &remainder);
    return remainder;
}
#endif
