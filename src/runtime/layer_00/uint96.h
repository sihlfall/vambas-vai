#ifndef VBA_UINT96_H
#define VBA_UINT96_H
#include <stdint.h>

/* Exact Decimal-sized coefficients for targets without native __int128.
   The callers keep their original native implementations on x64. */
#ifndef __SIZEOF_INT128__
typedef struct {uint32_t words[3];} VbaUInt96;
static inline VbaUInt96 vbvrt_u96(uint64_t low,uint32_t high) {
    return (VbaUInt96){{(uint32_t)low,(uint32_t)(low>>32),high}};
}
static inline int vbvrt_u96_zero(VbaUInt96 value) {
    return !(value.words[0]|value.words[1]|value.words[2]);
}
static inline uint64_t vbvrt_u96_low(VbaUInt96 value) {
    return ((uint64_t)value.words[1]<<32)|value.words[0];
}
static inline uint32_t vbvrt_u96_high(VbaUInt96 value) {return value.words[2];}
static inline int vbvrt_u96_odd(VbaUInt96 value) {return (int)(value.words[0]&1);}
static inline void vbvrt_u96_bit52(VbaUInt96 *value) {value->words[1]|=UINT32_C(1)<<20;}
static inline int vbvrt_u96_equal(VbaUInt96 a,VbaUInt96 b) {
    return a.words[0]==b.words[0] && a.words[1]==b.words[1] && a.words[2]==b.words[2];
}
static inline void vbvrt_u96_half(VbaUInt96 *value) {
    value->words[0]=(value->words[0]>>1)|(value->words[1]<<31);
    value->words[1]=(value->words[1]>>1)|(value->words[2]<<31);
    value->words[2]>>=1;
}
static inline uint32_t vbvrt_u96_div(VbaUInt96 *value,uint32_t divisor) {
    uint64_t remainder=0;
    for(int i=2;i>=0;i--) {
        uint64_t current=(remainder<<32)|value->words[i];
        value->words[i]=(uint32_t)(current/divisor);remainder=current%divisor;
    }
    return (uint32_t)remainder;
}
#endif
#endif
