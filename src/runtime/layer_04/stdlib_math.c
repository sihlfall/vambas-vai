#include "stdlib_math.h"
#include "internal.h"
#include "../layer_00/clock.h"
#include <math.h>
#include <string.h>

#ifdef _WIN32
/* LLVM 20 can lower llvm.roundeven.f64 to this C23 libcall, which UCRT does
   not supply. Preserve ties-to-even and signed zero independently of fenv. */
double roundeven(double value) {
    if(!isfinite(value) || fabs(value)>=0x1p52)return value;
    double lower=floor(value),fraction=value-lower;
    double rounded=fraction<0.5?lower:fraction>0.5?lower+1.0:
        fmod(lower,2.0)==0.0?lower:lower+1.0;
    return rounded==0.0?copysign(0.0,value):rounded;
}
/* InstCombine can narrow a widened Single's roundeven.f64 to roundeven.f32. */
float roundevenf(float value) {
    if (!isfinite(value) || fabsf(value) >= 0x1p23f) return value;
    float lower = floorf(value);
    float fraction = value - lower;
    float rounded = fraction < 0.5f ? lower : fraction > 0.5f ? lower + 1.0f :
        fmodf(lower, 2.0f) == 0.0f ? lower : lower + 1.0f;
    return rounded == 0.0f ? copysignf(0.0f, value) : rounded;
}
#endif

static _Thread_local uint32_t rnd_seed=UINT32_C(0x50000);
void vbv_rnd_reset(void) {rnd_seed=UINT32_C(0x50000);}
int32_t vbv_rnd(float *out,const VbaVariant *source, const VbaLocale *conversion_locale) {
    VbaVariant value={0};
    int error=vbvrt_borrow(&value,source);if(error)return error;
    float number=1.0f;
    if(value.vt!=V_ERROR || (uint32_t)value.value.error!=UINT32_C(0x80020004)) {
        error=vbv_variant_to(&number,&value,V_R4, conversion_locale);if(error)return error;
        if(!isfinite(number))return 6;
    }
    uint32_t next=rnd_seed;
    if(number!=0.0f) {
        if(number<0.0f) {
            uint32_t bits;memcpy(&bits,&number,sizeof(bits));
            next=(bits+(bits>>24))&UINT32_C(0xffffff);
        }
        next=(next*UINT32_C(1140671485)+UINT32_C(12820163))&UINT32_C(0xffffff);
    }
    rnd_seed=next;
    *out=(float)next/16777216.0f;return 0;
}

int32_t vbv_randomize(const VbaVariant *source, const VbaLocale *conversion_locale) {
    VbaVariant value={0};int error=vbvrt_borrow(&value,source);if(error)return error;
    uint32_t word;
    if(value.vt==V_ERROR && (uint32_t)value.value.error==UINT32_C(0x80020004)) {
        float timer=0;error=vbvrt_timer_read(&timer);if(error)return error;
        if(!isfinite(timer))return 6;
        memcpy(&word,&timer,sizeof(word));
    } else {
        double number=0;error=vbv_variant_to(&number,&value,V_R8, conversion_locale);if(error)return error;
        if(!isfinite(number))return 6;
        uint64_t bits;memcpy(&bits,&number,sizeof(bits));word=(uint32_t)(bits>>32);
    }
    uint32_t mixed=((word&UINT32_C(0xffff))^(word>>16))<<8;
    rnd_seed=(rnd_seed&UINT32_C(0xff))|(mixed&UINT32_C(0xffff00));
    return 0;
}

int32_t vbv_math_unary(
    double *out, const VbaVariant *source, int32_t operation, const VbaLocale *conversion_locale
) {
    double number=0,result=0;
    int error=vbv_variant_to(&number,source,V_R8, conversion_locale); if(error) return error;
    if(!isfinite(number)) return 6;
    switch(operation) {
    case VBA_MATH_ATN: result=atan(number); break;
    case VBA_MATH_COS: result=cos(number); break;
    case VBA_MATH_EXP:
        if(number>709.782712893) return 6;
        result=exp(number); break;
    case VBA_MATH_LOG:
        if(number<=0) return 5;
        result=log(number); break;
    case VBA_MATH_SIN: result=sin(number); break;
    case VBA_MATH_SQR:
        if(number<0) return 5;
        result=sqrt(number); break;
    case VBA_MATH_TAN: result=tan(number); break;
    default: return 5;
    }
    if(!isfinite(result)) return 6;
    *out=result; return 0;
}
