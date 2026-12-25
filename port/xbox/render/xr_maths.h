/*
XR_MATHS.H

(build 100) exp, pow and the sine and cosine by the processor's own instructions (F2XM1, FYL2X, FSINCOS), for the
renderer's colours and turns. The C library's (PDCLib's) work them out in software, some thousand cycles a call, and
the sky alone asked for about five hundred a frame. These answer to the last bit or two of a double: the colours made
of them are the same bytes (checked against the C library's over millions of values; port/xbox/notes/MEMORY_AND_SPEED.md).
The game's own maths is untouched.
*/

#ifndef XR_MATHS_H
#define XR_MATHS_H

/* 2 to the power (from -16000 to 16000) */
static inline double xr_exp2(double power)
{
	double result;

	power = power < -16000.0 ? -16000.0 : power > 16000.0 ? 16000.0 : power;
	__asm__(
		"fld %%st(0)\n\t"
		"frndint\n\t"            /* the whole part, the power */
		"fxch %%st(1)\n\t"
		"fsub %%st(1), %%st\n\t" /* the rest (-1/2 to 1/2), the whole part */
		"f2xm1\n\t"
		"fld1\n\t"
		"faddp\n\t"
		"fscale\n\t"
		"fstp %%st(1)"
		: "=t"(result) : "0"(power) : "st(1)", "st(2)");
	return result;
}

static inline double xr_exp(double value)
{
	return xr_exp2(value * 1.4426950408889634074);
}

/* base (over 0) to the power */
static inline double xr_pow(double base, double power)
{
	double result;

	__asm__("fyl2x" : "=t"(result) : "0"(base), "u"(power) : "st(1)");
	return xr_exp2(result);
}

/* (build 102) the angle of (x, y), in radians */
static inline double xr_atan2(double y, double x)
{
	double result;

	__asm__("fpatan" : "=t"(result) : "0"(x), "u"(y) : "st(1)");
	return result;
}

/* (turns under 2^63) */
static inline void xr_sine_cosine(double turn, double *sine, double *cosine)
{
	__asm__("fsincos" : "=t"(*cosine), "=u"(*sine) : "0"(turn));
}

#endif
