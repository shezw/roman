/* ARM Advanced SIMD (AArch64 and ARMv7 little-endian).
 * Four associated channels, exact round(x / 255).
 * Never read padding. A remaining partial vector goes to the CX kernel. */
#include <arm_neon.h>

static inline uint8x8_t div255(uint16x8_t n)
{
    return vraddhn_u16(n,vrshrq_n_u16(n,8));
}
static inline uint8x8_t scaled(uint8x8_t v,uint8x8_t a)
{
    return div255(vmull_u8(v,a));
}

static inline uint8x8x4_t load_source(const uint32_t *src,const uint32_t *mask,uint8_t opacity)
{
    uint8x8x4_t s=vld4_u8((const uint8_t *)src);
    if(mask || opacity!=255){
        // Group alpha rounds once with the coverage before scaling the source.
        uint8x8_t a=vdup_n_u8(opacity);
        if(mask){
            uint8x8_t coverage=vld4_u8((const uint8_t *)mask).val[3];
            a=opacity==255?coverage:scaled(coverage,a);
        }
        for(int k=0;k<4;k++)s.val[k]=scaled(s.val[k],a);
    }
    return s;
}

static int blend_over8(uint32_t *dst,const uint32_t *src,const uint32_t *mask,int n,uint8_t opacity)
{
    int x=0;
    if(!mask && opacity==255){
        for(;x<=n-8;x+=8){
#if !defined(__aarch64__)
            __builtin_prefetch(src+x+16,0,0);
            __builtin_prefetch(dst+x+16,1,0);
#endif
            uint8x8x4_t s=vld4_u8((const uint8_t *)(src+x));
            uint8x8x4_t d=vld4_u8((const uint8_t *)(dst+x));
            uint8x8_t inv=vmvn_u8(s.val[3]);
            for(int k=0;k<4;k++)s.val[k]=vadd_u8(s.val[k],scaled(d.val[k],inv));
            vst4_u8((uint8_t *)(dst+x),s);
        }
        return x;
    }
    const uint8x8_t op_v=vdup_n_u8(opacity);
    for(;x<=n-8;x+=8){
        uint8x8x4_t s=vld4_u8((const uint8_t *)(src+x));
        uint8x8x4_t d=vld4_u8((const uint8_t *)(dst+x));
        uint8x8_t a=op_v;
        if(mask){
            uint8x8_t cov=vld4_u8((const uint8_t *)(mask+x)).val[3];
            a=opacity==255?cov:scaled(cov,op_v);
        }
        for(int k=0;k<4;k++)s.val[k]=scaled(s.val[k],a);
        uint8x8_t inv=vmvn_u8(s.val[3]);
        for(int k=0;k<4;k++)s.val[k]=vadd_u8(s.val[k],scaled(d.val[k],inv));
        vst4_u8((uint8_t *)(dst+x),s);
    }
    return x;
}

static int blend_masked_copy8(uint32_t *dst,const uint32_t *src,const uint32_t *mask,int n)
{
    int x=0;
    for(;x<=n-8;x+=8){
#if !defined(__aarch64__)
        __builtin_prefetch(src+x+16,0,0);
        __builtin_prefetch(mask+x+16,0,0);
        __builtin_prefetch(dst+x+16,1,0);
#endif
        uint8x8x4_t s=vld4_u8((const uint8_t *)(src+x));
        uint8x8x4_t d=vld4_u8((const uint8_t *)(dst+x));
        uint8x8_t m=vld4_u8((const uint8_t *)(mask+x)).val[3];
        uint8x8_t inv=vmvn_u8(m);
        for(int k=0;k<4;k++)s.val[k]=div255(vmlal_u8(vmull_u8(s.val[k],m),d.val[k],inv));
        vst4_u8((uint8_t *)(dst+x),s);
    }
    return x;
}

static int blend8(uint32_t *dst,const uint32_t *src,const uint32_t *mask,int n,uint32_t op,uint8_t opacity)
{
    if(op==ROMAN_OVER)return blend_over8(dst,src,mask,n,opacity);
    if(op>ROMAN_LIGHTEN && op!=ROMAN_HARD_LIGHT && op!=ROMAN_DIFFERENCE && op!=ROMAN_EXCLUSION)return 0;
    int x=0;
    if(op==ROMAN_ADD){
        if(!mask && opacity==255){
            for(;x<=n-16;x+=16){
#if !defined(__aarch64__)
                __builtin_prefetch(src+x+32,0,0);
                __builtin_prefetch(dst+x+32,1,0);
#endif
                const uint8_t *sp=(const uint8_t *)(src+x);
                uint8_t *dp=(uint8_t *)(dst+x);
                uint8x16_t s0=vld1q_u8(sp),d0=vld1q_u8(dp);
                uint8x16_t s1=vld1q_u8(sp+16),d1=vld1q_u8(dp+16);
                uint8x16_t s2=vld1q_u8(sp+32),d2=vld1q_u8(dp+32);
                uint8x16_t s3=vld1q_u8(sp+48),d3=vld1q_u8(dp+48);
                vst1q_u8(dp,vqaddq_u8(s0,d0));
                vst1q_u8(dp+16,vqaddq_u8(s1,d1));
                vst1q_u8(dp+32,vqaddq_u8(s2,d2));
                vst1q_u8(dp+48,vqaddq_u8(s3,d3));
            }
            for(;x<=n-8;x+=8){
                const uint8_t *sp=(const uint8_t *)(src+x);
                uint8_t *dp=(uint8_t *)(dst+x);
                vst1q_u8(dp,vqaddq_u8(vld1q_u8(sp),vld1q_u8(dp)));
                vst1q_u8(dp+16,vqaddq_u8(vld1q_u8(sp+16),vld1q_u8(dp+16)));
            }
            return x;
        }
        for(;x<=n-8;x+=8){
            uint8x8x4_t s=load_source(src+x,mask?mask+x:NULL,opacity);
            uint8x8x4_t d=vld4_u8((const uint8_t *)(dst+x));
            for(int k=0;k<4;k++)s.val[k]=vqadd_u8(s.val[k],d.val[k]);
            vst4_u8((uint8_t *)(dst+x),s);
        }
        return x;
    }
    if(op==ROMAN_SCREEN){
        for(;x<=n-8;x+=8){
#if !defined(__aarch64__)
            __builtin_prefetch(src+x+16,0,0);
            __builtin_prefetch(dst+x+16,1,0);
#endif
            uint8x8x4_t s=load_source(src+x,mask?mask+x:NULL,opacity);
            uint8x8x4_t d=vld4_u8((const uint8_t *)(dst+x));
            for(int k=0;k<4;k++)s.val[k]=vadd_u8(s.val[k],scaled(d.val[k],vmvn_u8(s.val[k])));
            vst4_u8((uint8_t *)(dst+x),s);
        }
        return x;
    }
    if(op==ROMAN_IN || op==ROMAN_OUT){
        if(!mask && opacity==255){
            const bool is_in=op==ROMAN_IN;
            for(;x<=n-16;x+=16){
#if !defined(__aarch64__)
                __builtin_prefetch(src+x+32,0,0);
                __builtin_prefetch(dst+x+32,1,0);
#endif
                uint8x8x4_t s0=vld4_u8((const uint8_t *)(src+x));
                uint8x8x4_t s1=vld4_u8((const uint8_t *)(src+x+8));
                uint8x8_t da0=vld4_u8((const uint8_t *)(dst+x)).val[3];
                uint8x8_t da1=vld4_u8((const uint8_t *)(dst+x+8)).val[3];
                uint8x8_t f0=is_in?da0:vmvn_u8(da0);
                uint8x8_t f1=is_in?da1:vmvn_u8(da1);
                for(int k=0;k<4;k++)s0.val[k]=scaled(s0.val[k],f0);
                for(int k=0;k<4;k++)s1.val[k]=scaled(s1.val[k],f1);
                vst4_u8((uint8_t *)(dst+x),s0);
                vst4_u8((uint8_t *)(dst+x+8),s1);
            }
            for(;x<=n-8;x+=8){
                uint8x8x4_t s=vld4_u8((const uint8_t *)(src+x));
                uint8x8_t da=vld4_u8((const uint8_t *)(dst+x)).val[3];
                uint8x8_t fs=is_in?da:vmvn_u8(da);
                for(int k=0;k<4;k++)s.val[k]=scaled(s.val[k],fs);
                vst4_u8((uint8_t *)(dst+x),s);
            }
            return x;
        }
        for(;x<=n-8;x+=8){
#if !defined(__aarch64__)
            __builtin_prefetch(src+x+16,0,0);
            __builtin_prefetch(dst+x+16,1,0);
#endif
            uint8x8x4_t s=load_source(src+x,mask?mask+x:NULL,opacity);
            uint8x8_t da=vld4_u8((const uint8_t *)(dst+x)).val[3];
            uint8x8_t fs=op==ROMAN_IN?da:vmvn_u8(da);
            for(int k=0;k<4;k++)s.val[k]=scaled(s.val[k],fs);
            vst4_u8((uint8_t *)(dst+x),s);
        }
        return x;
    }
    if(op==ROMAN_DST_IN || op==ROMAN_DST_OUT){
        if(!mask && opacity==255){
            const bool is_in=op==ROMAN_DST_IN;
            for(;x<=n-16;x+=16){
#if !defined(__aarch64__)
                __builtin_prefetch(src+x+32,0,0);
                __builtin_prefetch(dst+x+32,1,0);
#endif
                uint8x8_t sa0=vld4_u8((const uint8_t *)(src+x)).val[3];
                uint8x8_t sa1=vld4_u8((const uint8_t *)(src+x+8)).val[3];
                uint8x8x4_t d0=vld4_u8((const uint8_t *)(dst+x));
                uint8x8x4_t d1=vld4_u8((const uint8_t *)(dst+x+8));
                uint8x8_t f0=is_in?sa0:vmvn_u8(sa0);
                uint8x8_t f1=is_in?sa1:vmvn_u8(sa1);
                for(int k=0;k<4;k++)d0.val[k]=scaled(d0.val[k],f0);
                for(int k=0;k<4;k++)d1.val[k]=scaled(d1.val[k],f1);
                vst4_u8((uint8_t *)(dst+x),d0);
                vst4_u8((uint8_t *)(dst+x+8),d1);
            }
            for(;x<=n-8;x+=8){
                uint8x8_t sa=vld4_u8((const uint8_t *)(src+x)).val[3];
                uint8x8x4_t d=vld4_u8((const uint8_t *)(dst+x));
                uint8x8_t fd=is_in?sa:vmvn_u8(sa);
                for(int k=0;k<4;k++)d.val[k]=scaled(d.val[k],fd);
                vst4_u8((uint8_t *)(dst+x),d);
            }
            return x;
        }
        for(;x<=n-8;x+=8){
#if !defined(__aarch64__)
            __builtin_prefetch(src+x+16,0,0);
            __builtin_prefetch(dst+x+16,1,0);
#endif
            uint8x8_t sa=load_source(src+x,mask?mask+x:NULL,opacity).val[3];
            uint8x8x4_t d=vld4_u8((const uint8_t *)(dst+x));
            uint8x8_t fd=op==ROMAN_DST_IN?sa:vmvn_u8(sa);
            for(int k=0;k<4;k++)d.val[k]=scaled(d.val[k],fd);
            vst4_u8((uint8_t *)(dst+x),d);
        }
        return x;
    }
    if(op==ROMAN_DST_OVER){
        for(;x<=n-8;x+=8){
#if !defined(__aarch64__)
            __builtin_prefetch(src+x+16,0,0);
            __builtin_prefetch(dst+x+16,1,0);
#endif
            uint8x8x4_t s=load_source(src+x,mask?mask+x:NULL,opacity);
            uint8x8x4_t d=vld4_u8((const uint8_t *)(dst+x));
            uint8x8_t inv=vmvn_u8(d.val[3]);
            for(int k=0;k<4;k++)d.val[k]=vadd_u8(d.val[k],scaled(s.val[k],inv));
            vst4_u8((uint8_t *)(dst+x),d);
        }
        return x;
    }
    if(op>=ROMAN_MULTIPLY){
        for(;x<=n-8;x+=8){
            uint8x8x4_t s=load_source(src+x,mask?mask+x:NULL,opacity);
            uint8x8x4_t d=vld4_u8((const uint8_t *)(dst+x));
            uint8x8_t sa=s.val[3],da=d.val[3],inv_sa=vmvn_u8(sa),inv_da=vmvn_u8(da);
            for(int k=0;k<3;k++){
                uint8x8_t a=s.val[k],b=d.val[k];
                uint16x8_t value;
                if(op==ROMAN_MULTIPLY){
                    value=vmull_u8(a,b);
                }else if(op==ROMAN_DARKEN){
                    value=vminq_u16(vmull_u8(a,da),vmull_u8(b,sa));
                }else if(op==ROMAN_LIGHTEN){
                    value=vmaxq_u16(vmull_u8(a,da),vmull_u8(b,sa));
                }else if(op==ROMAN_DIFFERENCE){
                    value=vabdq_u16(vmull_u8(a,da),vmull_u8(b,sa));
                }else if(op==ROMAN_EXCLUSION){
                    uint16x8_t pair=vmull_u8(a,b);
                    value=vaddq_u16(vsubq_u16(vmull_u8(a,da),pair),vsubq_u16(vmull_u8(b,sa),pair));
                }else{
                    uint16x8_t pair=vmull_u8(a,b);
                    uint8x8_t ia=vsub_u8(sa,a),ib=vsub_u8(da,b);
                    uint16x8_t high=vsubq_u16(vmull_u8(sa,da),vshlq_n_u16(vmull_u8(ia,ib),1));
                    uint8x8_t low=op==ROMAN_OVERLAY?vcle_u8(b,ib):vcle_u8(a,ia);
                    value=vbslq_u16(vtstq_u16(vmovl_u8(low),vdupq_n_u16(255)),vshlq_n_u16(pair,1),high);
                }
                s.val[k]=div255(vmlal_u8(vmlal_u8(value,a,inv_da),b,inv_sa));
            }
            s.val[3]=vadd_u8(sa,scaled(da,inv_sa));
            vst4_u8((uint8_t *)(dst+x),s);
        }
        return x;
    }
    const uint8x8_t one=vdup_n_u8(255),zero=vdup_n_u8(0);
    for(;x<=n-8;x+=8){
#if !defined(__aarch64__)
        __builtin_prefetch(src+x+16,0,0);
        __builtin_prefetch(dst+x+16,1,0);
#endif
        uint8x8x4_t s=load_source(src+x,mask?mask+x:NULL,opacity);
        uint8x8x4_t d=vld4_u8((const uint8_t *)(dst+x));
        uint8x8_t sa=s.val[3],da=d.val[3],fs=one,fd=zero;
        if(op==ROMAN_CLEAR)fs=zero;
        else if(op==ROMAN_DST){fs=zero;fd=one;}
        else if(op==ROMAN_ATOP){fs=da;fd=vmvn_u8(sa);}
        else if(op==ROMAN_DST_ATOP){fs=vmvn_u8(da);fd=sa;}
        else if(op==ROMAN_XOR){fs=vmvn_u8(da);fd=vmvn_u8(sa);}
        for(int k=0;k<4;k++)s.val[k]=div255(vmlal_u8(vmull_u8(s.val[k],fs),d.val[k],fd));
        vst4_u8((uint8_t *)(dst+x),s);
    }
    return x;
}

void roman_ink_row(uint32_t *dst,uint8_t *alpha,uint8_t *mask,int32_t count,uint32_t argb)
{
    uint32_t ink=roman_premultiply(argb);
    uint8_t ia=(uint8_t)(ink>>24);
    if(!ia || count<=0)return;
    int32_t i=0;
    if(dst){
        uint8x8_t sb=vdup_n_u8((uint8_t)ink);
        uint8x8_t sg=vdup_n_u8((uint8_t)(ink>>8));
        uint8x8_t sr=vdup_n_u8((uint8_t)(ink>>16));
        uint8x8_t sa=vdup_n_u8(ia);
        for(;i<=count-8;i+=8){
#if !defined(__aarch64__)
            __builtin_prefetch(mask+i+32,0,0);
            __builtin_prefetch(dst+i+16,1,0);
#endif
            uint8x8_t m=vld1_u8(mask+i);
            uint8x8x4_t d=vld4_u8((const uint8_t *)(dst+i));
            uint8x8_t a=scaled(sa,m);
            uint8x8_t inv=vmvn_u8(a);
            d.val[0]=vadd_u8(scaled(sb,m),scaled(d.val[0],inv));
            d.val[1]=vadd_u8(scaled(sg,m),scaled(d.val[1],inv));
            d.val[2]=vadd_u8(scaled(sr,m),scaled(d.val[2],inv));
            d.val[3]=vadd_u8(a,scaled(d.val[3],inv));
            vst4_u8((uint8_t *)(dst+i),d);
        }
        if(i<count)roman_scalar_ink_row(dst+i,NULL,mask+i,count-i,argb);
    }else if(alpha){
        if(ia==255){
            for(;i<=count-32;i+=32){
#if !defined(__aarch64__)
                __builtin_prefetch(mask+i+64,0,0);
                __builtin_prefetch(alpha+i+64,1,0);
#endif
                uint8x16_t m0=vld1q_u8(mask+i),d0=vld1q_u8(alpha+i);
                uint8x16_t m1=vld1q_u8(mask+i+16),d1=vld1q_u8(alpha+i+16);
                uint8x8_t a0=vget_low_u8(m0),a1=vget_high_u8(m0);
                uint8x8_t a2=vget_low_u8(m1),a3=vget_high_u8(m1);
                vst1q_u8(alpha+i,vcombine_u8(
                    vadd_u8(a0,scaled(vget_low_u8(d0),vmvn_u8(a0))),
                    vadd_u8(a1,scaled(vget_high_u8(d0),vmvn_u8(a1)))));
                vst1q_u8(alpha+i+16,vcombine_u8(
                    vadd_u8(a2,scaled(vget_low_u8(d1),vmvn_u8(a2))),
                    vadd_u8(a3,scaled(vget_high_u8(d1),vmvn_u8(a3)))));
            }
            for(;i<=count-16;i+=16){
                uint8x16_t mq=vld1q_u8(mask+i),dq=vld1q_u8(alpha+i);
                uint8x8_t lo_a=vget_low_u8(mq),hi_a=vget_high_u8(mq);
                vst1q_u8(alpha+i,vcombine_u8(
                    vadd_u8(lo_a,scaled(vget_low_u8(dq),vmvn_u8(lo_a))),
                    vadd_u8(hi_a,scaled(vget_high_u8(dq),vmvn_u8(hi_a)))));
            }
        }else{
            uint8x8_t sa=vdup_n_u8(ia);
            for(;i<=count-32;i+=32){
#if !defined(__aarch64__)
                __builtin_prefetch(mask+i+64,0,0);
                __builtin_prefetch(alpha+i+64,1,0);
#endif
                uint8x16_t m0=vld1q_u8(mask+i),d0=vld1q_u8(alpha+i);
                uint8x16_t m1=vld1q_u8(mask+i+16),d1=vld1q_u8(alpha+i+16);
                uint8x8_t a0=scaled(sa,vget_low_u8(m0));
                uint8x8_t a1=scaled(sa,vget_high_u8(m0));
                uint8x8_t a2=scaled(sa,vget_low_u8(m1));
                uint8x8_t a3=scaled(sa,vget_high_u8(m1));
                vst1q_u8(alpha+i,vcombine_u8(
                    vadd_u8(a0,scaled(vget_low_u8(d0),vmvn_u8(a0))),
                    vadd_u8(a1,scaled(vget_high_u8(d0),vmvn_u8(a1)))));
                vst1q_u8(alpha+i+16,vcombine_u8(
                    vadd_u8(a2,scaled(vget_low_u8(d1),vmvn_u8(a2))),
                    vadd_u8(a3,scaled(vget_high_u8(d1),vmvn_u8(a3)))));
            }
            for(;i<=count-16;i+=16){
                uint8x16_t mq=vld1q_u8(mask+i),dq=vld1q_u8(alpha+i);
                uint8x8_t lo_a=scaled(sa,vget_low_u8(mq));
                uint8x8_t hi_a=scaled(sa,vget_high_u8(mq));
                vst1q_u8(alpha+i,vcombine_u8(
                    vadd_u8(lo_a,scaled(vget_low_u8(dq),vmvn_u8(lo_a))),
                    vadd_u8(hi_a,scaled(vget_high_u8(dq),vmvn_u8(hi_a)))));
            }
        }
        if(i<count)roman_scalar_ink_row(NULL,alpha+i,mask+i,count-i,argb);
    }
}

void roman_mask_row(uint32_t *row,uint32_t *mask,int32_t count)
{
    int32_t i=0;
    for(;i<=count-8;i+=8){
        uint8x8x4_t p=vld4_u8((const uint8_t *)(row+i));
        uint8x8_t m=vld4_u8((const uint8_t *)(mask+i)).val[3];
        for(int k=0;k<4;k++)p.val[k]=scaled(p.val[k],m);
        vst4_u8((uint8_t *)(row+i),p);
    }
    if(i<count)roman_scalar_mask_row(row+i,mask+i,count-i);
}

void roman_span(uint32_t *row,int32_t begin,int32_t end,uint32_t src,int32_t samples)
{
    if(samples<=0 || begin>=end)return;
    int32_t n=end-begin;
    if(n<4){
        roman_scalar_span(row,begin,end,src,samples);
        return;
    }
    if(samples<256){
        uint32_t cov=(uint32_t)((samples*255+128)>>8);
        src=roman_scale(src,cov);
    }
    if(!src)return;
    uint32_t inv=255u-(src>>24);
    uint32_t *p=row+begin;
    int32_t i=0;
    if(!inv){
        uint32x4_t v=vdupq_n_u32(src);
        for(;i<=n-16;i+=16){
            vst1q_u32(p+i,v);
            vst1q_u32(p+i+4,v);
            vst1q_u32(p+i+8,v);
            vst1q_u32(p+i+12,v);
        }
        for(;i<=n-4;i+=4)vst1q_u32(p+i,v);
        for(;i<n;i++)p[i]=src;
        return;
    }
    /* Constant src and inverse scale apply identically to all 4 bytes of each pixel:
     * straight vld1q/vst1q avoids vld4/vst4 de-interleave stalls on Cortex-A7. */
    uint8x16_t src_q=vreinterpretq_u8_u32(vdupq_n_u32(src));
    uint8x8_t inv_v=vdup_n_u8((uint8_t)inv);
    for(;i<=n-8;i+=8){
#if !defined(__aarch64__)
        __builtin_prefetch(p+i+32,1,0);
#endif
        uint8_t *dp=(uint8_t *)(p+i);
        uint8x16_t d0=vld1q_u8(dp);
        uint8x16_t d1=vld1q_u8(dp+16);
        uint8x8_t lo0=scaled(vget_low_u8(d0),inv_v);
        uint8x8_t hi0=scaled(vget_high_u8(d0),inv_v);
        uint8x8_t lo1=scaled(vget_low_u8(d1),inv_v);
        uint8x8_t hi1=scaled(vget_high_u8(d1),inv_v);
        vst1q_u8(dp,vaddq_u8(src_q,vcombine_u8(lo0,hi0)));
        vst1q_u8(dp+16,vaddq_u8(src_q,vcombine_u8(lo1,hi1)));
    }
    for(;i<=n-4;i+=4){
        uint8_t *dp=(uint8_t *)(p+i);
        uint8x16_t d=vld1q_u8(dp);
        uint8x8_t lo=scaled(vget_low_u8(d),inv_v);
        uint8x8_t hi=scaled(vget_high_u8(d),inv_v);
        vst1q_u8(dp,vaddq_u8(src_q,vcombine_u8(lo,hi)));
    }
    if(i<n)roman_scalar_span(p,i,n,src,256);
}

#if defined(__aarch64__)
uint32_t roman_sample4(uint32_t a,uint32_t b,uint32_t c,uint32_t d,float dx,float dy)
{
    uint16_t fx=(uint16_t)(dx*256.0f+0.5f), fy=(uint16_t)(dy*256.0f+0.5f);
    uint16_t ifx=(uint16_t)(256u-fx), ify=(uint16_t)(256u-fy);
    uint32x2_t p01={a,b}, p23={c,d};
    uint16x8_t u01=vmovl_u8(vreinterpret_u8_u32(p01));
    uint16x8_t u23=vmovl_u8(vreinterpret_u8_u32(p23));
    uint16x4_t top=vmla_n_u16(vmul_n_u16(vget_low_u16(u01),ifx),vget_high_u16(u01),fx);
    uint16x4_t bot=vmla_n_u16(vmul_n_u16(vget_low_u16(u23),ifx),vget_high_u16(u23),fx);
    uint32x4_t sum=vmlal_n_u16(vmull_n_u16(top,ify),bot,fy);
    uint16x4_t out=vrshrn_n_u32(sum,16);
    return vget_lane_u32(vreinterpret_u32_u8(vmovn_u16(vcombine_u16(out,out))),0);
}
#endif

static inline uint32x4_t rgba_lanes(const uint8_t *p)
{
    uint32_t v;
    __builtin_memcpy(&v,p,4);
    return vmovl_u16(vget_low_u16(vmovl_u8(vreinterpret_u8_u32(vdup_n_u32(v)))));
}
static inline void store_rgba(uint8_t *p,uint32x4_t v)
{
    uint16x4_t t=vmovn_u32(v);
    uint32_t word=vget_lane_u32(vreinterpret_u32_u8(vmovn_u16(vcombine_u16(t,t))),0);
    __builtin_memcpy(p,&word,4);
}

/* One sliding window per line, all four channels in parallel. With radius at
 * most 1024 the upward-rounded Q32 reciprocal contributes < 1/2049 LSB,
 * smaller than the smallest nonzero remainder divided by the span. */
static void box_axis(uint8_t *d,const uint8_t *s,size_t lines,size_t n,size_t pitch,size_t step,size_t r)
{
    uint32_t inv=(uint32_t)((UINT64_C(0x100000000)+2*r)/(2*r+1));
    for(size_t l=0;l<lines;l++){
        if(l){s+=pitch;d+=pitch;}
        uint32x4_t sum=vdupq_n_u32((uint32_t)r);
        for(size_t i=0;i<r && i<n;i++)sum=vaddq_u32(sum,rgba_lanes(s+i*step));
        for(size_t i=0;i<n;i++){
            if(r<n-i)sum=vaddq_u32(sum,rgba_lanes(s+(i+r)*step));
            uint64x2_t lo=vmull_n_u32(vget_low_u32(sum),inv);
            uint64x2_t hi=vmull_n_u32(vget_high_u32(sum),inv);
            store_rgba(d+i*step,vcombine_u32(vshrn_n_u64(lo,32),vshrn_n_u64(hi,32)));
            if(i>=r)sum=vsubq_u32(sum,rgba_lanes(s+(i-r)*step));
        }
    }
}
static void gaussian_axis(uint8_t *d,const uint8_t *s,size_t lines,size_t n,size_t pitch,size_t step,
                          size_t r,const uint32_t *weights)
{
    for(size_t l=0;l<lines;l++){
        if(l){s+=pitch;d+=pitch;}
        for(size_t i=0;i<n;i++){
            size_t start=i>r?i-r:0,end=r<n-i?i+r+1:n;
            uint32x4_t sum=vdupq_n_u32(32768);
            for(size_t j=start;j<end;j++)
                sum=vmlaq_n_u32(sum,rgba_lanes(s+j*step),weights[j+r-i]);
            store_rgba(d+i*step,vshrq_n_u32(sum,16));
        }
    }
}
bool roman_filter(uint8_t *p,uint8_t *tmp,size_t w,size_t h,size_t channels,size_t r,uint32_t *weights)
{
#if !defined(__aarch64__)
    /* On ARMv7 Cortex-A7 the 4-channel scalar loop avoids per-pixel NEON<->GPR
     * transfer stalls and beats single-pixel NEON box/gaussian passes. */
    return roman_scalar_filter(p,tmp,w,h,channels,r,weights);
#else
    if(channels!=4 || !r)return roman_scalar_filter(p,tmp,w,h,channels,r,weights);
    if(!p || !tmp || p==tmp || !w || !h || w>SIZE_MAX/4/h || r>1024)return false;
    if(weights){
        uint32_t left=65536;
        for(size_t i=0;i<=2*r;i++){
            if(weights[i]>left)return false;
            left-=weights[i];
        }
        if(left)return false;
        gaussian_axis(tmp,p,h,w,w*4,4,r,weights);
        gaussian_axis(p,tmp,w,h,4,w*4,r,weights);
    }else{
        box_axis(tmp,p,h,w,w*4,4,r);
        box_axis(p,tmp,w,h,4,w*4,r);
    }
    return true;
#endif
}

static inline uint16x4_t neon_bilerp_lane(const uint32_t *r0,const uint32_t *r1,
                                          int16x4_t vfx,int lane,
                                          uint8x8_t v_fy8,uint8x8_t v_ify8)
{
    uint16x8_t v=vmlal_u8(vmull_u8(vld1_u8((const uint8_t *)r0),v_ify8),
                          vld1_u8((const uint8_t *)r1),v_fy8);
    int16x4_t lo=vreinterpret_s16_u16(vget_low_u16(v));
    int16x4_t hi=vreinterpret_s16_u16(vget_high_u16(v));
    int32x4_t base=vshll_n_s16(lo,7);
    int16x4_t diff=vsub_s16(hi,lo);
    int32x4_t h;
    if(lane==0)h=vmlal_lane_s16(base,diff,vfx,0);
    else if(lane==1)h=vmlal_lane_s16(base,diff,vfx,1);
    else if(lane==2)h=vmlal_lane_s16(base,diff,vfx,2);
    else h=vmlal_lane_s16(base,diff,vfx,3);
    return vreinterpret_u16_s16(vshrn_n_s32(h,14));
}

static inline uint16x4_t neon_bilerp_h_lane(const uint32_t *r0,int16x4_t vfx,int lane)
{
    uint16x8_t ab=vmovl_u8(vld1_u8((const uint8_t *)r0));
    int16x4_t lo=vreinterpret_s16_u16(vget_low_u16(ab));
    int16x4_t hi=vreinterpret_s16_u16(vget_high_u16(ab));
    int16x4_t base=vshl_n_s16(lo,7);
    int16x4_t diff=vsub_s16(hi,lo);
    int16x4_t h;
    if(lane==0)h=vmla_lane_s16(base,diff,vfx,0);
    else if(lane==1)h=vmla_lane_s16(base,diff,vfx,1);
    else if(lane==2)h=vmla_lane_s16(base,diff,vfx,2);
    else h=vmla_lane_s16(base,diff,vfx,3);
    return vreinterpret_u16_s16(vshr_n_s16(h,7));
}

static inline uint16x4_t neon_bilerp_vrow_lane(const int16_t *vr,int16x4_t vfx,int lane)
{
    int16x8_t v=vld1q_s16(vr);
    int16x4_t lo=vget_low_s16(v);
    int16x4_t hi=vget_high_s16(v);
    int32x4_t base=vshll_n_s16(lo,7);
    int16x4_t diff=vsub_s16(hi,lo);
    int32x4_t h;
    if(lane==0)h=vmlal_lane_s16(base,diff,vfx,0);
    else if(lane==1)h=vmlal_lane_s16(base,diff,vfx,1);
    else if(lane==2)h=vmlal_lane_s16(base,diff,vfx,2);
    else h=vmlal_lane_s16(base,diff,vfx,3);
    return vreinterpret_u16_s16(vshrn_n_s32(h,14));
}

static inline bool neon_row_opaque(const uint32_t *row,int32_t n)
{
    uint32x4_t acc=vdupq_n_u32(0xff000000u);
    int32_t i=0;
    for(;i+4<=n;i+=4)acc=vandq_u32(acc,vld1q_u32(row+i));
    uint32x2_t p=vand_u32(vget_low_u32(acc),vget_high_u32(acc));
    uint32_t m=vget_lane_u32(p,0)&vget_lane_u32(p,1);
    for(;i<n;i++)m&=row[i];
    return (m&0xff000000u)==0xff000000u;
}

static inline void neon_over4_px(uint32_t *dst,uint8x8_t s01,uint8x8_t s23,uint8x8_t a_idx,uint8_t opacity)
{
    if(opacity<255u){
        uint8x8_t op=vdup_n_u8(opacity);
        s01=scaled(s01,op);
        s23=scaled(s23,op);
    }
    uint8x8_t a01=vtbl1_u8(s01,a_idx);
    uint8x8_t a23=vtbl1_u8(s23,a_idx);
    uint8x16_t d=vld1q_u8((const uint8_t *)dst);
    uint8x8_t r01=vadd_u8(s01,scaled(vget_low_u8(d),vmvn_u8(a01)));
    uint8x8_t r23=vadd_u8(s23,scaled(vget_high_u8(d),vmvn_u8(a23)));
    vst1q_u8((uint8_t *)dst,vcombine_u8(r01,r23));
}

/* Fused NEON bilinear horizontal sampler + Porter-Duff OVER (exact Q24 coords).
 * Keeps fx in NEON lanes, pre-blends vertical rows on upscales (bit-exact), and
 * bypasses dst reads / OVER blending when the source rows are opaque. */
static void neon_blend_scaled_row(uint32_t *dst,const uint32_t *src,int32_t sw,int32_t sh,
                                  size_t sstride,int32_t count,int64_t uq,int64_t duq,int64_t vq,
                                  uint8_t opacity)
{
    int64_t max_u=((int64_t)(sw-1))<<24;
    int64_t max_v=((int64_t)(sh-1))<<24;
    int64_t cv=vq<0?0:(vq>max_v?max_v:vq);
    size_t iy=(size_t)(cv>>24);
    uint16_t fy=(uint16_t)((cv>>17)&127);
    uint8x8_t v_fy8=vdup_n_u8((uint8_t)fy), v_ify8=vdup_n_u8((uint8_t)(128u-fy));
    const uint32_t *row0=src+iy*sstride;
    const uint32_t *row1=src+(fy?iy+1:iy)*sstride;
    static const uint8_t a_tbl[8]={3,3,3,3,7,7,7,7};
    uint8x8_t a_idx=vld1_u8(a_tbl);
    bool opaque=opacity==255u && count>=8 && neon_row_opaque(row0,sw) && (!fy || neon_row_opaque(row1,sw));
    int32_t i=0;
    if(duq>0){
        while(i<count && uq<0){
            uint32_t p=fy?roman_bilinear(row0[0],row0[0],row1[0],row1[0],0,fy):row0[0];
            if(opacity<255u)p=roman_scale(p,opacity);
            if(p){uint32_t inv=255u-(p>>24); dst[i]=inv?p+roman_scale(dst[i],inv):p;}
            i++; uq+=duq;
        }
        int64_t limit=max_u-3*duq;
        if(sw<=255 && uq>=0 && uq<limit && duq<(1LL<<31)){
            uint32_t u32=(uint32_t)uq, du32=(uint32_t)duq, lim32=(uint32_t)limit;
            uint32_t u_init[4]={u32,u32+du32,u32+2*du32,u32+3*du32};
            uint32x4_t vu=vld1q_u32(u_init), vdu4=vdupq_n_u32(4*du32), vmask=vdupq_n_u32(127);
            if(!fy){
                if(opaque){
                    while(i+4<=count && u32<lim32){
                        size_t x0=u32>>24; u32+=du32;
                        size_t x1=u32>>24; u32+=du32;
                        size_t x2=u32>>24; u32+=du32;
                        size_t x3=u32>>24; u32+=du32;
                        int16x4_t vfx=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,17),vmask)));
                        vu=vaddq_u32(vu,vdu4);
                        uint16x4_t p0=neon_bilerp_h_lane(row0+x0,vfx,0);
                        uint16x4_t p1=neon_bilerp_h_lane(row0+x1,vfx,1);
                        uint16x4_t p2=neon_bilerp_h_lane(row0+x2,vfx,2);
                        uint16x4_t p3=neon_bilerp_h_lane(row0+x3,vfx,3);
                        vst1q_u8((uint8_t *)(dst+i),vcombine_u8(vmovn_u16(vcombine_u16(p0,p1)),vmovn_u16(vcombine_u16(p2,p3))));
                        i+=4;
                    }
                }else{
                    while(i+4<=count && u32<lim32){
                        size_t x0=u32>>24; u32+=du32;
                        size_t x1=u32>>24; u32+=du32;
                        size_t x2=u32>>24; u32+=du32;
                        size_t x3=u32>>24; u32+=du32;
                        int16x4_t vfx=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,17),vmask)));
                        vu=vaddq_u32(vu,vdu4);
                        uint16x4_t p0=neon_bilerp_h_lane(row0+x0,vfx,0);
                        uint16x4_t p1=neon_bilerp_h_lane(row0+x1,vfx,1);
                        uint16x4_t p2=neon_bilerp_h_lane(row0+x2,vfx,2);
                        uint16x4_t p3=neon_bilerp_h_lane(row0+x3,vfx,3);
                        neon_over4_px(dst+i,vmovn_u16(vcombine_u16(p0,p1)),vmovn_u16(vcombine_u16(p2,p3)),a_idx,opacity);
                        i+=4;
                    }
                }
            }else if(count-i>=sw*2){
                int16_t vrow[256*4];
                int32_t sx=0;
                for(;sx+2<=sw;sx+=2){
                    uint16x8_t v=vmlal_u8(vmull_u8(vld1_u8((const uint8_t *)(row0+sx)),v_ify8),
                                          vld1_u8((const uint8_t *)(row1+sx)),v_fy8);
                    vst1q_s16(vrow+sx*4,vreinterpretq_s16_u16(v));
                }
                if(sx<sw){
                    uint8x8_t a0=vreinterpret_u8_u32(vdup_n_u32(row0[sx]));
                    uint8x8_t a1=vreinterpret_u8_u32(vdup_n_u32(row1[sx]));
                    uint16x8_t v=vmlal_u8(vmull_u8(a0,v_ify8),a1,v_fy8);
                    vst1_s16(vrow+sx*4,vreinterpret_s16_u16(vget_low_u16(v)));
                }
                if(opaque){
                    while(i+4<=count && u32<lim32){
                        size_t x0=(u32>>24)*4; u32+=du32;
                        size_t x1=(u32>>24)*4; u32+=du32;
                        size_t x2=(u32>>24)*4; u32+=du32;
                        size_t x3=(u32>>24)*4; u32+=du32;
                        int16x4_t vfx=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,17),vmask)));
                        vu=vaddq_u32(vu,vdu4);
                        uint16x4_t p0=neon_bilerp_vrow_lane(vrow+x0,vfx,0);
                        uint16x4_t p1=neon_bilerp_vrow_lane(vrow+x1,vfx,1);
                        uint16x4_t p2=neon_bilerp_vrow_lane(vrow+x2,vfx,2);
                        uint16x4_t p3=neon_bilerp_vrow_lane(vrow+x3,vfx,3);
                        vst1q_u8((uint8_t *)(dst+i),vcombine_u8(vmovn_u16(vcombine_u16(p0,p1)),vmovn_u16(vcombine_u16(p2,p3))));
                        i+=4;
                    }
                }else{
                    while(i+4<=count && u32<lim32){
                        size_t x0=(u32>>24)*4; u32+=du32;
                        size_t x1=(u32>>24)*4; u32+=du32;
                        size_t x2=(u32>>24)*4; u32+=du32;
                        size_t x3=(u32>>24)*4; u32+=du32;
                        int16x4_t vfx=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,17),vmask)));
                        vu=vaddq_u32(vu,vdu4);
                        uint16x4_t p0=neon_bilerp_vrow_lane(vrow+x0,vfx,0);
                        uint16x4_t p1=neon_bilerp_vrow_lane(vrow+x1,vfx,1);
                        uint16x4_t p2=neon_bilerp_vrow_lane(vrow+x2,vfx,2);
                        uint16x4_t p3=neon_bilerp_vrow_lane(vrow+x3,vfx,3);
                        neon_over4_px(dst+i,vmovn_u16(vcombine_u16(p0,p1)),vmovn_u16(vcombine_u16(p2,p3)),a_idx,opacity);
                        i+=4;
                    }
                }
            }else if(opaque){
                while(i+4<=count && u32<lim32){
                    size_t x0=u32>>24; u32+=du32;
                    size_t x1=u32>>24; u32+=du32;
                    size_t x2=u32>>24; u32+=du32;
                    size_t x3=u32>>24; u32+=du32;
#if !defined(__aarch64__)
                    __builtin_prefetch(row0+x3+8,0,0);
                    __builtin_prefetch(row1+x3+8,0,0);
#endif
                    int16x4_t vfx=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,17),vmask)));
                    vu=vaddq_u32(vu,vdu4);
                    uint16x4_t p0=neon_bilerp_lane(row0+x0,row1+x0,vfx,0,v_fy8,v_ify8);
                    uint16x4_t p1=neon_bilerp_lane(row0+x1,row1+x1,vfx,1,v_fy8,v_ify8);
                    uint16x4_t p2=neon_bilerp_lane(row0+x2,row1+x2,vfx,2,v_fy8,v_ify8);
                    uint16x4_t p3=neon_bilerp_lane(row0+x3,row1+x3,vfx,3,v_fy8,v_ify8);
                    vst1q_u8((uint8_t *)(dst+i),vcombine_u8(vmovn_u16(vcombine_u16(p0,p1)),vmovn_u16(vcombine_u16(p2,p3))));
                    i+=4;
                }
            }else{
                while(i+4<=count && u32<lim32){
                    size_t x0=u32>>24; u32+=du32;
                    size_t x1=u32>>24; u32+=du32;
                    size_t x2=u32>>24; u32+=du32;
                    size_t x3=u32>>24; u32+=du32;
#if !defined(__aarch64__)
                    __builtin_prefetch(row0+x3+8,0,0);
                    __builtin_prefetch(row1+x3+8,0,0);
                    __builtin_prefetch(dst+i+16,1,0);
#endif
                    int16x4_t vfx=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,17),vmask)));
                    vu=vaddq_u32(vu,vdu4);
                    uint16x4_t p0=neon_bilerp_lane(row0+x0,row1+x0,vfx,0,v_fy8,v_ify8);
                    uint16x4_t p1=neon_bilerp_lane(row0+x1,row1+x1,vfx,1,v_fy8,v_ify8);
                    uint16x4_t p2=neon_bilerp_lane(row0+x2,row1+x2,vfx,2,v_fy8,v_ify8);
                    uint16x4_t p3=neon_bilerp_lane(row0+x3,row1+x3,vfx,3,v_fy8,v_ify8);
                    neon_over4_px(dst+i,vmovn_u16(vcombine_u16(p0,p1)),vmovn_u16(vcombine_u16(p2,p3)),a_idx,opacity);
                    i+=4;
                }
            }
            uq=(int64_t)u32;
        }else if(uq>=0 && uq<limit){
            uint32_t f_init[4]={(uint32_t)uq,(uint32_t)(uq+duq),(uint32_t)(uq+2*duq),(uint32_t)(uq+3*duq)};
            uint32x4_t vu=vld1q_u32(f_init), vdu4=vdupq_n_u32((uint32_t)(4*duq)), vmask=vdupq_n_u32(127);
            if(opaque){
                while(i+4<=count && uq<limit){
                    size_t x0=(size_t)(uq>>24); uq+=duq;
                    size_t x1=(size_t)(uq>>24); uq+=duq;
                    size_t x2=(size_t)(uq>>24); uq+=duq;
                    size_t x3=(size_t)(uq>>24); uq+=duq;
                    int16x4_t vfx=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,17),vmask)));
                    vu=vaddq_u32(vu,vdu4);
                    uint16x4_t p0=fy?neon_bilerp_lane(row0+x0,row1+x0,vfx,0,v_fy8,v_ify8):neon_bilerp_h_lane(row0+x0,vfx,0);
                    uint16x4_t p1=fy?neon_bilerp_lane(row0+x1,row1+x1,vfx,1,v_fy8,v_ify8):neon_bilerp_h_lane(row0+x1,vfx,1);
                    uint16x4_t p2=fy?neon_bilerp_lane(row0+x2,row1+x2,vfx,2,v_fy8,v_ify8):neon_bilerp_h_lane(row0+x2,vfx,2);
                    uint16x4_t p3=fy?neon_bilerp_lane(row0+x3,row1+x3,vfx,3,v_fy8,v_ify8):neon_bilerp_h_lane(row0+x3,vfx,3);
                    vst1q_u8((uint8_t *)(dst+i),vcombine_u8(vmovn_u16(vcombine_u16(p0,p1)),vmovn_u16(vcombine_u16(p2,p3))));
                    i+=4;
                }
            }else{
                while(i+4<=count && uq<limit){
                    size_t x0=(size_t)(uq>>24); uq+=duq;
                    size_t x1=(size_t)(uq>>24); uq+=duq;
                    size_t x2=(size_t)(uq>>24); uq+=duq;
                    size_t x3=(size_t)(uq>>24); uq+=duq;
                    int16x4_t vfx=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,17),vmask)));
                    vu=vaddq_u32(vu,vdu4);
                    uint16x4_t p0=fy?neon_bilerp_lane(row0+x0,row1+x0,vfx,0,v_fy8,v_ify8):neon_bilerp_h_lane(row0+x0,vfx,0);
                    uint16x4_t p1=fy?neon_bilerp_lane(row0+x1,row1+x1,vfx,1,v_fy8,v_ify8):neon_bilerp_h_lane(row0+x1,vfx,1);
                    uint16x4_t p2=fy?neon_bilerp_lane(row0+x2,row1+x2,vfx,2,v_fy8,v_ify8):neon_bilerp_h_lane(row0+x2,vfx,2);
                    uint16x4_t p3=fy?neon_bilerp_lane(row0+x3,row1+x3,vfx,3,v_fy8,v_ify8):neon_bilerp_h_lane(row0+x3,vfx,3);
                    neon_over4_px(dst+i,vmovn_u16(vcombine_u16(p0,p1)),vmovn_u16(vcombine_u16(p2,p3)),a_idx,opacity);
                    i+=4;
                }
            }
        }
    }
    for(;i<count;i++){
        int64_t cu=uq<0?0:(uq>max_u?max_u:uq);
        size_t ix=(size_t)(cu>>24);
        uint32_t fx=(uint32_t)((cu>>17)&127);
        size_t ix1=fx?ix+1:ix;
        uint32_t p=roman_bilinear(row0[ix],row0[ix1],row1[ix],row1[ix1],fx,fy);
        if(opacity<255u)p=roman_scale(p,opacity);
        if(p){uint32_t inv=255u-(p>>24); dst[i]=inv?p+roman_scale(dst[i],inv):p;}
        uq+=duq;
    }
}
