// probe_redirect.h — se incluye (-include) al compilar tools/libm/libm_probe.c para el banco
// test_libm_bionic (tarea 1 de M3): cada función de libm que mide la sonda pasa a llamarse
// p_<función>, que tests/test_bionic.cpp implementa con la libm recompilada de libbionic.
// <math.h> se incluye ANTES de los #define (glibc construye nombres internos pegando el nombre
// de la función) y las p_<función> se declaran aquí.
#include <math.h>
float p_sinf(float), p_cosf(float), p_tanf(float), p_expf(float), p_exp2f(float), p_logf(float), p_log2f(float),
    p_log10f(float), p_log1pf(float), p_cbrtf(float), p_asinf(float), p_acosf(float), p_atanf(float), p_tanhf(float),
    p_coshf(float), p_atan2f(float, float), p_powf(float, float), p_fmodf(float, float), p_ldexpf(float, int);
double p_cos(double), p_cosh(double), p_sinh(double), p_asinh(double), p_pow(double, double), p_frexp(double, int*);
long p_lroundf(float);
long long p_llrintf(float);
void p_sincosf(float, float*, float*), p_sincos(double, double*, double*);
#define sinf p_sinf
#define cosf p_cosf
#define tanf p_tanf
#define expf p_expf
#define exp2f p_exp2f
#define logf p_logf
#define log2f p_log2f
#define log10f p_log10f
#define log1pf p_log1pf
#define cbrtf p_cbrtf
#define asinf p_asinf
#define acosf p_acosf
#define atanf p_atanf
#define tanhf p_tanhf
#define coshf p_coshf
#define cos p_cos
#define cosh p_cosh
#define sinh p_sinh
#define asinh p_asinh
#define lroundf p_lroundf
#define llrintf p_llrintf
#define sincosf p_sincosf
#define sincos p_sincos
#define atan2f p_atan2f
#define powf p_powf
#define fmodf p_fmodf
#define ldexpf p_ldexpf
#define pow p_pow
#define frexp p_frexp
