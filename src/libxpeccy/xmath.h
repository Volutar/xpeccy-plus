// exp() and log() for what the machine reads (the EAR's RC model): fdlibm's, the same
// bits on every platform where libm's need not be; within 1 ulp

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

double x_exp(double);
double x_log(double);

#ifdef __cplusplus
}
#endif
