// exp() and log() of our own, for what the machine reads.
//
// The C library's are each platform's own and need not agree to the last bit: a
// result the emulated CPU reads (the EAR's RC model, hardware/common.c) could then
// differ between two hosts running the same machine in a netplay session. These are
// fdlibm's (via FreeBSD's msun), plain C on IEEE doubles with no contraction into
// fused multiply-adds, so every platform gets the same bits. Both are within 1 ulp.

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

double x_exp(double);
double x_log(double);

#ifdef __cplusplus
}
#endif
