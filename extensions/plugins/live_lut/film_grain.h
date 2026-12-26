/* SPDX-License-Identifier: MIT */
#ifndef Z72_FILM_GRAIN_H
#define Z72_FILM_GRAIN_H

#include <stdint.h>

typedef uint32_t __attribute__((may_alias)) grain_word;

enum { FILM_GRAIN_OFF, FILM_GRAIN_LOW, FILM_GRAIN_MEDIUM, FILM_GRAIN_HIGH };
enum { FILM_GRAIN_FINE=1, FILM_GRAIN_COARSE=3 };
enum { FILM_GRAIN_BIAS_MIN=1, FILM_GRAIN_BIAS_DEFAULT=2, FILM_GRAIN_BIAS_MAX=3 };

struct film_grain { uint32_t seed,mask,row,size,bias; };

/* Odd seeds stay nonzero, including when a worker retries a tile locally. */
static inline struct film_grain film_grain_offset(struct film_grain grain,unsigned row)
{
    grain.row+=row;
    return grain;
}

static inline uint32_t film_grain_random(uint32_t state)
{
    state^=state<<13;
    state^=state>>17;
    return state^(state<<5);
}

static inline __attribute__((always_inline)) uint32_t
film_grain_pixels(uint32_t luma,uint32_t noise,uint32_t threshold,uint32_t mask,uint32_t bias)
{
    uint32_t a=noise&mask,b=(noise>>4)&mask;
    threshold&=0x7f7f7f7fu;
    if(bias==FILM_GRAIN_BIAS_MIN) threshold-=(threshold>>2)&0x1f1f1f1fu;
    if(bias==FILM_GRAIN_BIAS_MAX) threshold=((threshold>>1)&0x3f3f3f3fu)+0x40404040u;
    threshold+=0x01010101u;
#if defined(__arm__)
    uint32_t result,folded,positive,negative,adjusted;
    /* Probability follows distance from black or white. Each accepted
     * perturbation is the difference of two uniform samples at the selected amplitude. */
    __asm__("usub8 %[result],%[luma],%[mid]\n"
            "sel %[folded],%[inverse],%[luma]\n"
            "uqsub8 %[positive],%[a],%[b]\n"
            "uqsub8 %[negative],%[b],%[a]\n"
            "uqadd8 %[adjusted],%[luma],%[positive]\n"
            "uqsub8 %[adjusted],%[adjusted],%[negative]\n"
            "usub8 %[result],%[folded],%[threshold]\n"
            "sel %[result],%[adjusted],%[luma]"
            : [result] "=&r"(result),[folded] "=&r"(folded),[positive] "=&r"(positive),
              [negative] "=&r"(negative),[adjusted] "=&r"(adjusted)
            : [luma] "r"(luma),[mid] "r"(0x80808080u),[inverse] "r"(~luma),
              [a] "r"(a),[b] "r"(b),[threshold] "r"(threshold)
            : "cc");
    return result;
#else
    uint32_t result=0;
    for(unsigned shift=0;shift<32;shift+=8) {
        int y=(luma>>shift)&255u;
        unsigned headroom=y<128 ? y : 255-y;
        if(headroom>=((threshold>>shift)&255u))
            y+=(int)((a>>shift)&15u)-(int)((b>>shift)&15u);
        result|=(uint32_t)(y<0 ? 0 : y>255 ? 255 : y)<<shift;
    }
    return result;
#endif
}

struct film_grain_field {
    uint32_t top,bottom,left,mask,step,y,shift;
};

static inline uint32_t film_grain_node(struct film_grain_field *field)
{
    field->top=film_grain_random(field->top);
    field->bottom=film_grain_random(field->bottom);
    /* Store the two independent amplitudes in separate halfwords so a
     * regular integer multiply interpolates both lanes without carry. */
    uint32_t top=((field->top&15u)|((field->top&0xf0u)<<12))&field->mask;
    uint32_t bottom=((field->bottom&15u)|((field->bottom&0xf0u)<<12))&field->mask;
    return (top<<field->shift)+(bottom-top)*field->y;
}

static inline uint32_t film_grain_interpolated(struct film_grain_field *field)
{
    uint32_t noise=0;
    unsigned bits=field->shift*2;
    uint32_t rounding=(1u<<(bits-1))*0x10001u;
    for(unsigned i=0;i<4;i+=field->step) {
        uint32_t left=field->left,right=film_grain_node(field);
        uint32_t value=(left<<field->shift)+rounding,delta=right-left;
        for(unsigned x=0;x<field->step;++x) {
            uint32_t lanes=value>>bits;
            noise|=((lanes&15u)|((lanes>>12)&0xf0u))<<((i+x)*8);
            value+=delta;
        }
        field->left=right;
    }
    return noise;
}

static inline uint32_t film_grain_group(uint32_t luma,uint32_t *state,uint32_t mask,uint32_t bias,
                                       struct film_grain_field *field)
{
    uint32_t noise=film_grain_random(*state);
    *state=film_grain_random(noise);
    if(field->step>1) noise=film_grain_interpolated(field);
    return film_grain_pixels(luma,noise,*state,mask,bias);
}

static inline void film_grain_row(unsigned char *row,unsigned width,struct film_grain grain)
{
    uint32_t state=grain.seed+grain.row*0x9e3779b8u;
    if(!(((uintptr_t)row|width)&3u) &&
       grain.size==FILM_GRAIN_FINE && grain.bias==FILM_GRAIN_BIAS_DEFAULT) {
        /* Common full-width path. The compiler removes interpolation and
         * bias branches while keeping the same two random draws per group. */
        grain_word *pixels=(void *)row;
        for(unsigned i=0;i<width/4;++i) {
            uint32_t noise=film_grain_random(state);
            state=film_grain_random(noise);
            pixels[i]=film_grain_pixels(pixels[i],noise,state,grain.mask,FILM_GRAIN_BIAS_DEFAULT);
        }
        return;
    }
    unsigned shift=grain.size-FILM_GRAIN_FINE;
    struct film_grain_field field={0,0,0,grain.mask&0x000f000fu,1u<<shift,0,shift};
    if(shift) {
        field.top=grain.seed+(grain.row>>shift)*0x9e3779b8u;
        field.bottom=field.top+0x9e3779b8u;
        field.y=grain.row&(field.step-1u);
        field.left=film_grain_node(&field);
    }
    unsigned groups=width/4;
    if(!((uintptr_t)row&3u)) {
        for(unsigned i=0;i<groups;++i) {
            grain_word *pixel=(void *)(row+i*4);
            *pixel=film_grain_group(*pixel,&state,grain.mask,grain.bias,&field);
        }
    } else {
        for(unsigned i=0;i<groups;++i) {
            unsigned char *pixel=row+i*4;
            uint32_t input=pixel[0]|((uint32_t)pixel[1]<<8)|
                           ((uint32_t)pixel[2]<<16)|((uint32_t)pixel[3]<<24);
            uint32_t output=film_grain_group(input,&state,grain.mask,grain.bias,&field);
            for(unsigned byte=0;byte<4;++byte) pixel[byte]=output>>(8*byte);
        }
    }
    unsigned tail=width%4;
    if(tail) {
        row+=groups*4;
        uint32_t input=0;
        for(unsigned byte=0;byte<tail;++byte) input|=(uint32_t)row[byte]<<(8*byte);
        uint32_t output=film_grain_group(input,&state,grain.mask,grain.bias,&field);
        for(unsigned byte=0;byte<tail;++byte) row[byte]=output>>(8*byte);
    }
}

static inline void film_grain_tile(unsigned char *tile,unsigned width,unsigned rows,struct film_grain grain)
{
    for(unsigned row=0;row<rows;++row)
        film_grain_row(tile+row*width,width,film_grain_offset(grain,row));
}

#endif
