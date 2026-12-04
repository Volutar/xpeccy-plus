/*
 * ====================================================
 * Copyright (C) 2004 by Sun Microsystems, Inc. All rights reserved.
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunSoft, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */

// fdlibm's e_exp.c and e_log.c as FreeBSD's msun has them (lib/msun/src), the
// arithmetic unchanged; the constants written as the bits their comments give, the
// word access through memcpy, the floating point exceptions left out.

#include <stdint.h>
#include <string.h>

#include "xmath.h"

// a*b+c stays two roundings everywhere: a fused one would change the last bit
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#elif defined(__GNUC__)
#pragma GCC optimize ("fp-contract=off")
#endif

static uint32_t high_word(double x) {
	uint64_t u;
	memcpy(&u, &x, 8);
	return (uint32_t)(u >> 32);
}

static uint32_t low_word(double x) {
	uint64_t u;
	memcpy(&u, &x, 8);
	return (uint32_t)u;
}

static double from_words(uint32_t hi, uint32_t lo) {
	uint64_t u = ((uint64_t)hi << 32) | lo;
	double x;
	memcpy(&x, &u, 8);
	return x;
}

static double with_high_word(double x, uint32_t hi) {
	return from_words(hi, low_word(x));
}

// exp

static const double
	exp_halF[2] = {0.5, -0.5},
	o_threshold = 0x1.62e42fefa39efp+9,	// 0x40862E42, 0xFEFA39EF
	u_threshold = -0x1.74910d52d3051p+9,	// 0xc0874910, 0xD52D3051
	ln2HI[2] = {0x1.62e42feep-1, -0x1.62e42feep-1},	// 0x3fe62e42, 0xfee00000
	ln2LO[2] = {0x1.a39ef35793c76p-33, -0x1.a39ef35793c76p-33},	// 0x3dea39ef, 0x35793c76
	invln2 = 0x1.71547652b82fep+0,		// 0x3ff71547, 0x652b82fe
	P1 = 0x1.555555555553ep-3,		// 0x3FC55555, 0x5555553E
	P2 = -0x1.6c16c16bebd93p-9,		// 0xBF66C16C, 0x16BEBD93
	P3 = 0x1.1566aaf25de2cp-14,		// 0x3F11566A, 0xAF25DE2C
	P4 = -0x1.bbd41c5d26bf1p-20,		// 0xBEBBBD41, 0xC5D26BF1
	P5 = 0x1.6376972bea4d0p-25,		// 0x3E663769, 0x72BEA4D0
	twom1000 = 0x1p-1000;

double x_exp(double x) {
	double y, hi = 0.0, lo = 0.0, c, t, twopk;
	int32_t k = 0, xsb;
	uint32_t hx = high_word(x);
	xsb = (hx >> 31) & 1;		// sign bit of x
	hx &= 0x7fffffff;		// high word of |x|
	// non-finite argument
	if (hx >= 0x40862E42) {		// |x| >= 709.78...
		if (hx >= 0x7ff00000) {
			if (((hx & 0xfffff) | low_word(x)) != 0) return x + x;	// NaN
			return (xsb == 0) ? x : 0.0;	// exp(+-inf) = {inf, 0}
		}
		if (x > o_threshold) return 0x1p1023 * 2.0;	// overflow
		if (x < u_threshold) return 0.0;		// underflow
	}
	// argument reduction
	if (hx > 0x3fd62e42) {		// |x| > 0.5 ln2
		if (hx < 0x3FF0A2B2) {	// and |x| < 1.5 ln2
			hi = x - ln2HI[xsb];
			lo = ln2LO[xsb];
			k = 1 - xsb - xsb;
		} else {
			k = (int)(invln2 * x + exp_halF[xsb]);
			t = k;
			hi = x - t * ln2HI[0];	// t*ln2HI is exact here
			lo = t * ln2LO[0];
		}
		x = hi - lo;
	} else if (hx < 0x3e300000) {	// |x| < 2**-28
		return 1.0 + x;
	} else {
		k = 0;
	}
	// x is now in the primary range
	t = x * x;
	if (k >= -1021)
		twopk = from_words(((uint32_t)(0x3ff + k)) << 20, 0);
	else
		twopk = from_words(((uint32_t)(0x3ff + (k + 1000))) << 20, 0);
	c = x - t * (P1 + t * (P2 + t * (P3 + t * (P4 + t * P5))));
	if (k == 0) return 1.0 - ((x * c) / (c - 2.0) - x);
	y = 1.0 - ((lo - (x * c) / (2.0 - c)) - hi);
	if (k >= -1021) {
		if (k == 1024) return y * 2.0 * 0x1p1023;
		return y * twopk;
	}
	return y * twopk * twom1000;
}

// log

static const double
	ln2_hi = 0x1.62e42feep-1,		// 3fe62e42 fee00000
	ln2_lo = 0x1.a39ef35793c76p-33,		// 3dea39ef 35793c76
	two54 = 0x1p54,				// 43500000 00000000
	Lg1 = 0x1.5555555555593p-1,		// 3FE55555 55555593
	Lg2 = 0x1.999999997fa04p-2,		// 3FD99999 9997FA04
	Lg3 = 0x1.2492494229359p-2,		// 3FD24924 94229359
	Lg4 = 0x1.c71c51d8e78afp-3,		// 3FCC71C5 1D8E78AF
	Lg5 = 0x1.7466496cb03dep-3,		// 3FC74664 96CB03DE
	Lg6 = 0x1.39a09d078c69fp-3,		// 3FC39A09 D078C69F
	Lg7 = 0x1.2f112df3e5244p-3;		// 3FC2F112 DF3E5244

double x_log(double x) {
	double hfsq, f, s, z, R, w, t1, t2, dk;
	int32_t k = 0, hx, i, j;
	uint32_t lx;
	hx = (int32_t)high_word(x);
	lx = low_word(x);
	if (hx < 0x00100000) {		// x < 2**-1022
		if (((hx & 0x7fffffff) | lx) == 0) return -0x1p1023 * 2.0;	// log(+-0) = -inf
		if (hx < 0) return (x - x) / (x - x);			// log(-#) = NaN
		k -= 54;
		x *= two54;		// subnormal number, scale x up
		hx = (int32_t)high_word(x);
	}
	if (hx >= 0x7ff00000) return x + x;
	k += (hx >> 20) - 1023;
	hx &= 0x000fffff;
	i = (hx + 0x95f64) & 0x100000;
	x = with_high_word(x, (uint32_t)(hx | (i ^ 0x3ff00000)));	// normalize x or x/2
	k += (i >> 20);
	f = x - 1.0;
	if ((0x000fffff & (2 + hx)) < 3) {	// -2**-20 <= f < 2**-20
		if (f == 0.0) {
			if (k == 0) return 0.0;
			dk = (double)k;
			return dk * ln2_hi + dk * ln2_lo;
		}
		R = f * f * (0.5 - 0.33333333333333333 * f);
		if (k == 0) return f - R;
		dk = (double)k;
		return dk * ln2_hi - ((R - dk * ln2_lo) - f);
	}
	s = f / (2.0 + f);
	dk = (double)k;
	z = s * s;
	i = hx - 0x6147a;
	w = z * z;
	j = 0x6b851 - hx;
	t1 = w * (Lg2 + w * (Lg4 + w * Lg6));
	t2 = z * (Lg1 + w * (Lg3 + w * (Lg5 + w * Lg7)));
	i |= j;
	R = t2 + t1;
	if (i > 0) {
		hfsq = 0.5 * f * f;
		if (k == 0) return f - (hfsq - s * (hfsq + R));
		return dk * ln2_hi - ((hfsq - (s * (hfsq + R) + dk * ln2_lo)) - f);
	}
	if (k == 0) return f - s * (f - R);
	return dk * ln2_hi - ((s * (f - R) - dk * ln2_lo) - f);
}
