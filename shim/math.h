#pragma once
static inline float sqrtf(float x){return __builtin_sqrtf(x);} static inline double sqrt(double x){return __builtin_sqrt(x);}
static inline float fabsf(float x){return __builtin_fabsf(x);} static inline double fabs(double x){return __builtin_fabs(x);}
extern "C++" {
float sinf(float); float cosf(float); float tanf(float); float asinf(float); float acosf(float); float atanf(float); float atan2f(float,float);
float expf(float); float logf(float); float powf(float,float); float floorf(float); float ceilf(float); float fmodf(float,float); float log10f(float);
double sin(double); double cos(double); double tan(double); double asin(double); double acos(double); double atan(double); double atan2(double,double);
double exp(double); double log(double); double pow(double,double); double floor(double); double ceil(double); double fmod(double,double); double log10(double);
}
#define _FPCLASS_SNAN 1
#define _FPCLASS_QNAN 2
#define _FPCLASS_NINF 4
#define _FPCLASS_PINF 0x200
static inline int _fpclass(double x){ if(__builtin_isnan(x)) return _FPCLASS_QNAN; if(__builtin_isinf(x)) return x<0?_FPCLASS_NINF:_FPCLASS_PINF; return 0x40; }
static inline int _finite(double x){ return __builtin_isfinite(x); }
static inline int _isnan(double x){ return __builtin_isnan(x); }
#define isfinite(x) __builtin_isfinite(x)
