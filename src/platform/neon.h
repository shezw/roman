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
            /* ARMv7 GPR opaque/zero check avoids 40-cycle NEON->ARM vget_lane stalls on Cortex-A7. */
            const uint32_t *sp=src+x;
            uint32_t p0=sp[0],p1=sp[1],p2=sp[2],p3=sp[3],p4=sp[4],p5=sp[5],p6=sp[6],p7=sp[7];
            if(((p0&p1&p2&p3&p4&p5&p6&p7)&0xff000000u)==0xff000000u){
                vst1q_u32(dst+x,vld1q_u32(sp));
                vst1q_u32(dst+x+4,vld1q_u32(sp+4));
                continue;
            }
            if((p0|p1|p2|p3|p4|p5|p6|p7)==0u)continue;
            __builtin_prefetch(dst+x+32,1,0);
#else
            uint32x4_t s0=vld1q_u32(src+x), s1=vld1q_u32(src+x+4);
            uint32x4_t aand=vandq_u32(s0,s1);
            uint32x2_t ap=vand_u32(vget_low_u32(aand),vget_high_u32(aand));
            if(((vget_lane_u32(ap,0)&vget_lane_u32(ap,1))&0xff000000u)==0xff000000u){
                vst1q_u32(dst+x,s0);
                vst1q_u32(dst+x+4,s1);
                continue;
            }
            uint32x4_t aor=vorrq_u32(s0,s1);
            uint32x2_t op=vorr_u32(vget_low_u32(aor),vget_high_u32(aor));
            if((vget_lane_u32(op,0)|vget_lane_u32(op,1))==0u)continue;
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
        if(mask){
#if !defined(__aarch64__)
            const uint32_t *mp=mask+x;
            uint32_t m0=mp[0],m1=mp[1],m2=mp[2],m3=mp[3],m4=mp[4],m5=mp[5],m6=mp[6],m7=mp[7];
            if(((m0|m1|m2|m3|m4|m5|m6|m7)&0xff000000u)==0u)continue;
            if(opacity==255 && ((m0&m1&m2&m3&m4&m5&m6&m7)&0xff000000u)==0xff000000u){
                const uint32_t *sp=src+x;
                uint32_t p0=sp[0],p1=sp[1],p2=sp[2],p3=sp[3],p4=sp[4],p5=sp[5],p6=sp[6],p7=sp[7];
                if((p0|p1|p2|p3|p4|p5|p6|p7)==0u)continue;
                if(((p0&p1&p2&p3&p4&p5&p6&p7)&0xff000000u)==0xff000000u){
                    vst1q_u32(dst+x,vld1q_u32(sp));
                    vst1q_u32(dst+x+4,vld1q_u32(sp+4));
                    continue;
                }
            }
#else
            uint32x4_t mor=vorrq_u32(vld1q_u32(mask+x),vld1q_u32(mask+x+4));
            uint32x2_t mp=vorr_u32(vget_low_u32(mor),vget_high_u32(mor));
            if(((vget_lane_u32(mp,0)|vget_lane_u32(mp,1))&0xff000000u)==0u)continue;
#endif
        }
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
        uint32x4_t vink=vdupq_n_u32(ink);
        for(;i<=count-8;i+=8){
#if !defined(__aarch64__)
            __builtin_prefetch(mask+i+32,0,0);
            __builtin_prefetch(dst+i+16,1,0);
#endif
            uint64_t m8;
            __builtin_memcpy(&m8,mask+i,8);
            if(!m8)continue;
            if(m8==UINT64_MAX && ia==255u){
                vst1q_u32(dst+i,vink);
                vst1q_u32(dst+i+4,vink);
                continue;
            }
            uint8x8_t m=vld1_u8(mask+i);
            uint8x8x4_t d=vld4_u8((const uint8_t *)(dst+i));
            uint8x8_t a=ia==255u?m:scaled(sa,m);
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
                uint64_t z0,z1,z2,z3;
                __builtin_memcpy(&z0,mask+i,8); __builtin_memcpy(&z1,mask+i+8,8);
                __builtin_memcpy(&z2,mask+i+16,8); __builtin_memcpy(&z3,mask+i+24,8);
                if(!(z0|z1|z2|z3))continue;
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
                uint64_t z0,z1;
                __builtin_memcpy(&z0,mask+i,8); __builtin_memcpy(&z1,mask+i+8,8);
                if(!(z0|z1))continue;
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
                uint64_t z0,z1,z2,z3;
                __builtin_memcpy(&z0,mask+i,8); __builtin_memcpy(&z1,mask+i+8,8);
                __builtin_memcpy(&z2,mask+i+16,8); __builtin_memcpy(&z3,mask+i+24,8);
                if(!(z0|z1|z2|z3))continue;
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
                uint64_t z0,z1;
                __builtin_memcpy(&z0,mask+i,8); __builtin_memcpy(&z1,mask+i+8,8);
                if(!(z0|z1))continue;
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
    uint32x4_t z=vdupq_n_u32(0u);
    int32_t i=0;
    for(;i<=count-8;i+=8){
        uint32_t m0=mask[i],m1=mask[i+1],m2=mask[i+2],m3=mask[i+3];
        uint32_t m4=mask[i+4],m5=mask[i+5],m6=mask[i+6],m7=mask[i+7];
        if((m0&m1&m2&m3&m4&m5&m6&m7)>=0xff000000u)continue;
        if(((m0|m1|m2|m3|m4|m5|m6|m7)&0xff000000u)==0u){
            vst1q_u32(row+i,z); vst1q_u32(row+i+4,z);
            continue;
        }
        uint8x8x4_t p=vld4_u8((const uint8_t *)(row+i));
        uint8x8_t m=vld4_u8((const uint8_t *)(mask+i)).val[3];
        for(int k=0;k<4;k++)p.val[k]=scaled(p.val[k],m);
        vst4_u8((uint8_t *)(row+i),p);
    }
    if(i<count)roman_scalar_mask_row(row+i,mask+i,count-i);
}

void roman_extract_alpha(uint32_t *src,uint8_t *dst,size_t count)
{
    size_t i=0;
    for(;i+16<=count;i+=16){
        uint8x8_t a0=vld4_u8((const uint8_t *)(src+i)).val[3];
        uint8x8_t a1=vld4_u8((const uint8_t *)(src+i+8)).val[3];
        vst1q_u8(dst+i,vcombine_u8(a0,a1));
    }
    for(;i+8<=count;i+=8){
        uint8x8_t a0=vld4_u8((const uint8_t *)(src+i)).val[3];
        vst1_u8(dst+i,a0);
    }
    for(;i<count;i++)dst[i]=(uint8_t)(src[i]>>24);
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
static inline void neon_load4_rgba(const uint8_t *p,uint32x4_t *a,uint32x4_t *b,
                                   uint32x4_t *c,uint32x4_t *d)
{
    uint8x16_t raw=vld1q_u8(p);
    uint16x8_t lo=vmovl_u8(vget_low_u8(raw)), hi=vmovl_u8(vget_high_u8(raw));
    *a=vmovl_u16(vget_low_u16(lo));
    *b=vmovl_u16(vget_high_u16(lo));
    *c=vmovl_u16(vget_low_u16(hi));
    *d=vmovl_u16(vget_high_u16(hi));
}
static inline uint32x4_t neon_mulhi_u32(uint32x4_t s,uint32_t inv)
{
    uint64x2_t lo=vmull_n_u32(vget_low_u32(s),inv);
    uint64x2_t hi=vmull_n_u32(vget_high_u32(s),inv);
    return vcombine_u32(vshrn_n_u64(lo,32),vshrn_n_u64(hi,32));
}
static inline void neon_store4_rgba_div(uint8_t *dst,uint32x4_t s0,uint32x4_t s1,
                                        uint32x4_t s2,uint32x4_t s3,uint32_t inv)
{
    uint16x8_t q0=vcombine_u16(vmovn_u32(neon_mulhi_u32(s0,inv)),
                               vmovn_u32(neon_mulhi_u32(s1,inv)));
    uint16x8_t q1=vcombine_u16(vmovn_u32(neon_mulhi_u32(s2,inv)),
                               vmovn_u32(neon_mulhi_u32(s3,inv)));
    vst1q_u8(dst,vcombine_u8(vmovn_u16(q0),vmovn_u16(q1)));
}

/* 4-pixel-wide vertical box pass: contiguous 16-byte loads/stores, zero NEON<->GPR stalls. */
static void box_vert4(uint8_t *d,const uint8_t *s,size_t w,size_t h,size_t r)
{
    uint32_t inv=(uint32_t)((UINT64_C(0x100000000)+2*r)/(2*r+1));
    size_t stride=w*4;
    size_t x=0;
    for(;x+4<=w;x+=4){
        const uint8_t *sc=s+x*4;
        uint8_t *dc=d+x*4;
        uint32x4_t s0=vdupq_n_u32((uint32_t)r), s1=s0, s2=s0, s3=s0;
        for(size_t i=0;i<r && i<h;i++){
            uint32x4_t a,b,c,e;
            neon_load4_rgba(sc+i*stride,&a,&b,&c,&e);
            s0=vaddq_u32(s0,a); s1=vaddq_u32(s1,b); s2=vaddq_u32(s2,c); s3=vaddq_u32(s3,e);
        }
        if(h>2*r){
            size_t mid_e=h-r;
            for(size_t i=0;i<r;i++){
                uint32x4_t a,b,c,e;
                neon_load4_rgba(sc+(i+r)*stride,&a,&b,&c,&e);
                s0=vaddq_u32(s0,a); s1=vaddq_u32(s1,b); s2=vaddq_u32(s2,c); s3=vaddq_u32(s3,e);
                neon_store4_rgba_div(dc+i*stride,s0,s1,s2,s3,inv);
            }
            for(size_t i=r;i<mid_e;i++){
                uint32x4_t a,b,c,e,u,v,p,q;
                neon_load4_rgba(sc+(i+r)*stride,&a,&b,&c,&e);
                s0=vaddq_u32(s0,a); s1=vaddq_u32(s1,b); s2=vaddq_u32(s2,c); s3=vaddq_u32(s3,e);
                neon_store4_rgba_div(dc+i*stride,s0,s1,s2,s3,inv);
                neon_load4_rgba(sc+(i-r)*stride,&u,&v,&p,&q);
                s0=vsubq_u32(s0,u); s1=vsubq_u32(s1,v); s2=vsubq_u32(s2,p); s3=vsubq_u32(s3,q);
            }
            for(size_t i=mid_e;i<h;i++){
                neon_store4_rgba_div(dc+i*stride,s0,s1,s2,s3,inv);
                uint32x4_t u,v,p,q;
                neon_load4_rgba(sc+(i-r)*stride,&u,&v,&p,&q);
                s0=vsubq_u32(s0,u); s1=vsubq_u32(s1,v); s2=vsubq_u32(s2,p); s3=vsubq_u32(s3,q);
            }
        }else{
            for(size_t i=0;i<h;i++){
                if(r<h-i){
                    uint32x4_t a,b,c,e;
                    neon_load4_rgba(sc+(i+r)*stride,&a,&b,&c,&e);
                    s0=vaddq_u32(s0,a); s1=vaddq_u32(s1,b); s2=vaddq_u32(s2,c); s3=vaddq_u32(s3,e);
                }
                neon_store4_rgba_div(dc+i*stride,s0,s1,s2,s3,inv);
                if(i>=r){
                    uint32x4_t u,v,p,q;
                    neon_load4_rgba(sc+(i-r)*stride,&u,&v,&p,&q);
                    s0=vsubq_u32(s0,u); s1=vsubq_u32(s1,v); s2=vsubq_u32(s2,p); s3=vsubq_u32(s3,q);
                }
            }
        }
    }
    for(;x<w;x++){
        const uint8_t *sc=s+x*4;
        uint8_t *dc=d+x*4;
        uint32_t s0=(uint32_t)r,s1=s0,s2=s0,s3=s0;
        for(size_t i=0;i<r && i<h;i++){
            const uint8_t *p=sc+i*stride;
            s0+=p[0]; s1+=p[1]; s2+=p[2]; s3+=p[3];
        }
        for(size_t i=0;i<h;i++){
            if(r<h-i){
                const uint8_t *p=sc+(i+r)*stride;
                s0+=p[0]; s1+=p[1]; s2+=p[2]; s3+=p[3];
            }
            uint8_t *o=dc+i*stride;
            o[0]=(uint8_t)(((uint64_t)s0*inv)>>32);
            o[1]=(uint8_t)(((uint64_t)s1*inv)>>32);
            o[2]=(uint8_t)(((uint64_t)s2*inv)>>32);
            o[3]=(uint8_t)(((uint64_t)s3*inv)>>32);
            if(i>=r){
                const uint8_t *p=sc+(i-r)*stride;
                s0-=p[0]; s1-=p[1]; s2-=p[2]; s3-=p[3];
            }
        }
    }
}

/* 4-pixel-wide vertical edge-clamped box pass: contiguous 16-byte loads/stores, zero stalls. */
static void box_vert_clamp4(uint8_t *d,const uint8_t *s,size_t w,size_t h,size_t r)
{
    uint32_t inv=(uint32_t)((UINT64_C(0x100000000)+2*r)/(2*r+1));
    size_t stride=w*4, last=h-1;
    size_t x=0;
    for(;x+4<=w;x+=4){
        const uint8_t *sc=s+x*4;
        uint8_t *dc=d+x*4;
        uint32x4_t p0a,p0b,p0c,p0d, pna,pnb,pnc,pnd;
        neon_load4_rgba(sc,&p0a,&p0b,&p0c,&p0d);
        neon_load4_rgba(sc+last*stride,&pna,&pnb,&pnc,&pnd);
        uint32x4_t vr=vdupq_n_u32((uint32_t)r);
        uint32_t w0=(uint32_t)(r+1);
        uint32x4_t s0=vmlaq_n_u32(vr,p0a,w0), s1=vmlaq_n_u32(vr,p0b,w0);
        uint32x4_t s2=vmlaq_n_u32(vr,p0c,w0), s3=vmlaq_n_u32(vr,p0d,w0);
        for(size_t k=1;k<=r;k++){
            if(k<=last){
                uint32x4_t a,b,c,e;
                neon_load4_rgba(sc+k*stride,&a,&b,&c,&e);
                s0=vaddq_u32(s0,a); s1=vaddq_u32(s1,b); s2=vaddq_u32(s2,c); s3=vaddq_u32(s3,e);
            }else{
                s0=vaddq_u32(s0,pna); s1=vaddq_u32(s1,pnb); s2=vaddq_u32(s2,pnc); s3=vaddq_u32(s3,pnd);
            }
        }
        if(h>2*r+1){
            size_t mid_e=last-r;
            for(size_t i=0;i<r;i++){
                neon_store4_rgba_div(dc+i*stride,s0,s1,s2,s3,inv);
                uint32x4_t a,b,c,e;
                neon_load4_rgba(sc+(i+r+1)*stride,&a,&b,&c,&e);
                s0=vsubq_u32(vaddq_u32(s0,a),p0a); s1=vsubq_u32(vaddq_u32(s1,b),p0b);
                s2=vsubq_u32(vaddq_u32(s2,c),p0c); s3=vsubq_u32(vaddq_u32(s3,e),p0d);
            }
            for(size_t i=r;i<mid_e;i++){
                neon_store4_rgba_div(dc+i*stride,s0,s1,s2,s3,inv);
                uint32x4_t a,b,c,e,u,v,p,q;
                neon_load4_rgba(sc+(i+r+1)*stride,&a,&b,&c,&e);
                neon_load4_rgba(sc+(i-r)*stride,&u,&v,&p,&q);
                s0=vsubq_u32(vaddq_u32(s0,a),u); s1=vsubq_u32(vaddq_u32(s1,b),v);
                s2=vsubq_u32(vaddq_u32(s2,c),p); s3=vsubq_u32(vaddq_u32(s3,e),q);
            }
            for(size_t i=mid_e;i<h;i++){
                neon_store4_rgba_div(dc+i*stride,s0,s1,s2,s3,inv);
                uint32x4_t u,v,p,q;
                neon_load4_rgba(sc+(i-r)*stride,&u,&v,&p,&q);
                s0=vsubq_u32(vaddq_u32(s0,pna),u); s1=vsubq_u32(vaddq_u32(s1,pnb),v);
                s2=vsubq_u32(vaddq_u32(s2,pnc),p); s3=vsubq_u32(vaddq_u32(s3,pnd),q);
            }
        }else{
            for(size_t i=0;i<h;i++){
                neon_store4_rgba_div(dc+i*stride,s0,s1,s2,s3,inv);
                uint32x4_t a=pna,b=pnb,c=pnc,e=pnd;
                if(i+r+1<=last)neon_load4_rgba(sc+(i+r+1)*stride,&a,&b,&c,&e);
                uint32x4_t u=p0a,v=p0b,p=p0c,q=p0d;
                if(i>=r)neon_load4_rgba(sc+(i-r)*stride,&u,&v,&p,&q);
                s0=vsubq_u32(vaddq_u32(s0,a),u); s1=vsubq_u32(vaddq_u32(s1,b),v);
                s2=vsubq_u32(vaddq_u32(s2,c),p); s3=vsubq_u32(vaddq_u32(s3,e),q);
            }
        }
    }
    for(;x<w;x++){
        const uint8_t *sc=s+x*4;
        uint8_t *dc=d+x*4;
        const uint8_t *pn=sc+last*stride;
        uint32_t w0=(uint32_t)(r+1);
        uint32_t s0=(uint32_t)r+sc[0]*w0, s1=(uint32_t)r+sc[1]*w0;
        uint32_t s2=(uint32_t)r+sc[2]*w0, s3=(uint32_t)r+sc[3]*w0;
        for(size_t k=1;k<=r;k++){
            const uint8_t *p=k<=last?sc+k*stride:pn;
            s0+=p[0]; s1+=p[1]; s2+=p[2]; s3+=p[3];
        }
        for(size_t i=0;i<h;i++){
            uint8_t *o=dc+i*stride;
            o[0]=(uint8_t)(((uint64_t)s0*inv)>>32);
            o[1]=(uint8_t)(((uint64_t)s1*inv)>>32);
            o[2]=(uint8_t)(((uint64_t)s2*inv)>>32);
            o[3]=(uint8_t)(((uint64_t)s3*inv)>>32);
            const uint8_t *pa=i+r+1<=last?sc+(i+r+1)*stride:pn;
            const uint8_t *ps=i>=r?sc+(i-r)*stride:sc;
            s0=s0+pa[0]-ps[0]; s1=s1+pa[1]-ps[1]; s2=s2+pa[2]-ps[2]; s3=s3+pa[3]-ps[3];
        }
    }
}

#if !defined(__aarch64__)
static void box_horiz_scalar(uint8_t *d,const uint8_t *s,size_t h,size_t w,size_t r)
{
    uint32_t inv=(uint32_t)((UINT64_C(0x100000000)+2*r)/(2*r+1));
    size_t pitch=w*4;
    for(size_t row=0;row<h;row++){
        const uint8_t *sr=s+row*pitch;
        uint8_t *dr=d+row*pitch;
        uint32_t s0=(uint32_t)r,s1=s0,s2=s0,s3=s0;
        for(size_t i=0;i<r && i<w;i++){
            const uint8_t *p=sr+i*4;
            s0+=p[0]; s1+=p[1]; s2+=p[2]; s3+=p[3];
        }
        if(w>2*r){
            size_t mid_e=w-r;
            for(size_t i=0;i<r;i++){
                const uint8_t *pa=sr+(i+r)*4;
                s0+=pa[0]; s1+=pa[1]; s2+=pa[2]; s3+=pa[3];
                uint8_t *o=dr+i*4;
                o[0]=(uint8_t)(((uint64_t)s0*inv)>>32); o[1]=(uint8_t)(((uint64_t)s1*inv)>>32);
                o[2]=(uint8_t)(((uint64_t)s2*inv)>>32); o[3]=(uint8_t)(((uint64_t)s3*inv)>>32);
            }
            for(size_t i=r;i<mid_e;i++){
                const uint8_t *pa=sr+(i+r)*4, *ps=sr+(i-r)*4;
                s0+=pa[0]; s1+=pa[1]; s2+=pa[2]; s3+=pa[3];
                uint8_t *o=dr+i*4;
                o[0]=(uint8_t)(((uint64_t)s0*inv)>>32); o[1]=(uint8_t)(((uint64_t)s1*inv)>>32);
                o[2]=(uint8_t)(((uint64_t)s2*inv)>>32); o[3]=(uint8_t)(((uint64_t)s3*inv)>>32);
                s0-=ps[0]; s1-=ps[1]; s2-=ps[2]; s3-=ps[3];
            }
            for(size_t i=mid_e;i<w;i++){
                const uint8_t *ps=sr+(i-r)*4;
                uint8_t *o=dr+i*4;
                o[0]=(uint8_t)(((uint64_t)s0*inv)>>32); o[1]=(uint8_t)(((uint64_t)s1*inv)>>32);
                o[2]=(uint8_t)(((uint64_t)s2*inv)>>32); o[3]=(uint8_t)(((uint64_t)s3*inv)>>32);
                s0-=ps[0]; s1-=ps[1]; s2-=ps[2]; s3-=ps[3];
            }
        }else{
            for(size_t i=0;i<w;i++){
                if(r<w-i){ const uint8_t *p=sr+(i+r)*4; s0+=p[0]; s1+=p[1]; s2+=p[2]; s3+=p[3]; }
                uint8_t *o=dr+i*4;
                o[0]=(uint8_t)(((uint64_t)s0*inv)>>32); o[1]=(uint8_t)(((uint64_t)s1*inv)>>32);
                o[2]=(uint8_t)(((uint64_t)s2*inv)>>32); o[3]=(uint8_t)(((uint64_t)s3*inv)>>32);
                if(i>=r){ const uint8_t *p=sr+(i-r)*4; s0-=p[0]; s1-=p[1]; s2-=p[2]; s3-=p[3]; }
            }
        }
    }
}

static void box_horiz_clamp_scalar(uint8_t *d,const uint8_t *s,size_t h,size_t w,size_t r)
{
    uint32_t inv=(uint32_t)((UINT64_C(0x100000000)+2*r)/(2*r+1));
    size_t pitch=w*4, last=w-1;
    uint32_t w0=(uint32_t)(r+1);
    for(size_t row=0;row<h;row++){
        const uint8_t *sr=s+row*pitch, *pn=sr+last*4;
        uint8_t *dr=d+row*pitch;
        uint32_t a0=sr[0],a1=sr[1],a2=sr[2],a3=sr[3];
        uint32_t b0=pn[0],b1=pn[1],b2=pn[2],b3=pn[3];
        uint32_t s0=(uint32_t)r+a0*w0, s1=(uint32_t)r+a1*w0;
        uint32_t s2=(uint32_t)r+a2*w0, s3=(uint32_t)r+a3*w0;
        for(size_t k=1;k<=r;k++){
            const uint8_t *p=k<=last?sr+k*4:pn;
            s0+=p[0]; s1+=p[1]; s2+=p[2]; s3+=p[3];
        }
        if(w>2*r+1){
            size_t mid_e=last-r;
            for(size_t i=0;i<r;i++){
                uint8_t *o=dr+i*4;
                o[0]=(uint8_t)(((uint64_t)s0*inv)>>32); o[1]=(uint8_t)(((uint64_t)s1*inv)>>32);
                o[2]=(uint8_t)(((uint64_t)s2*inv)>>32); o[3]=(uint8_t)(((uint64_t)s3*inv)>>32);
                const uint8_t *pa=sr+(i+r+1)*4;
                s0=s0+pa[0]-a0; s1=s1+pa[1]-a1; s2=s2+pa[2]-a2; s3=s3+pa[3]-a3;
            }
            for(size_t i=r;i<mid_e;i++){
                uint8_t *o=dr+i*4;
                o[0]=(uint8_t)(((uint64_t)s0*inv)>>32); o[1]=(uint8_t)(((uint64_t)s1*inv)>>32);
                o[2]=(uint8_t)(((uint64_t)s2*inv)>>32); o[3]=(uint8_t)(((uint64_t)s3*inv)>>32);
                const uint8_t *pa=sr+(i+r+1)*4, *ps=sr+(i-r)*4;
                s0=s0+pa[0]-ps[0]; s1=s1+pa[1]-ps[1]; s2=s2+pa[2]-ps[2]; s3=s3+pa[3]-ps[3];
            }
            for(size_t i=mid_e;i<w;i++){
                uint8_t *o=dr+i*4;
                o[0]=(uint8_t)(((uint64_t)s0*inv)>>32); o[1]=(uint8_t)(((uint64_t)s1*inv)>>32);
                o[2]=(uint8_t)(((uint64_t)s2*inv)>>32); o[3]=(uint8_t)(((uint64_t)s3*inv)>>32);
                const uint8_t *ps=sr+(i-r)*4;
                s0=s0+b0-ps[0]; s1=s1+b1-ps[1]; s2=s2+b2-ps[2]; s3=s3+b3-ps[3];
            }
        }else{
            for(size_t i=0;i<w;i++){
                uint8_t *o=dr+i*4;
                o[0]=(uint8_t)(((uint64_t)s0*inv)>>32); o[1]=(uint8_t)(((uint64_t)s1*inv)>>32);
                o[2]=(uint8_t)(((uint64_t)s2*inv)>>32); o[3]=(uint8_t)(((uint64_t)s3*inv)>>32);
                const uint8_t *pa=i+r+1<=last?sr+(i+r+1)*4:pn;
                const uint8_t *ps=i>=r?sr+(i-r)*4:sr;
                s0=s0+pa[0]-ps[0]; s1=s1+pa[1]-ps[1]; s2=s2+pa[2]-ps[2]; s3=s3+pa[3]-ps[3];
            }
        }
    }
}
#endif

bool roman_filter(uint8_t *p,uint8_t *tmp,size_t w,size_t h,size_t channels,size_t r,uint32_t *weights)
{
    if(channels!=4 || !r)return roman_scalar_filter(p,tmp,w,h,channels,r,weights);
    if(!p || !tmp || p==tmp || !w || !h || w>SIZE_MAX/4/h || r>1024)return false;
    if(weights){
#if !defined(__aarch64__)
        return roman_scalar_filter(p,tmp,w,h,channels,r,weights);
#else
        uint32_t left=65536;
        for(size_t i=0;i<=2*r;i++){
            if(weights[i]>left)return false;
            left-=weights[i];
        }
        if(left)return false;
        gaussian_axis(tmp,p,h,w,w*4,4,r,weights);
        gaussian_axis(p,tmp,w,h,4,w*4,r,weights);
        return true;
#endif
    }
#if !defined(__aarch64__)
    box_horiz_scalar(tmp,p,h,w,r);
#else
    box_axis(tmp,p,h,w,w*4,4,r);
#endif
    box_vert4(p,tmp,w,h,r);
    return true;
}

#if defined(__aarch64__)
static void box_axis_clamp(uint8_t *d,const uint8_t *s,size_t lines,size_t n,size_t pitch,size_t step,size_t r)
{
    uint32_t inv=(uint32_t)((UINT64_C(0x100000000)+2*r)/(2*r+1));
    size_t last=n-1;
    for(size_t l=0;l<lines;l++){
        if(l){s+=pitch;d+=pitch;}
        uint32x4_t p0=rgba_lanes(s), pn=rgba_lanes(s+last*step);
        uint32x4_t sum=vmlaq_n_u32(vdupq_n_u32((uint32_t)r),p0,(uint32_t)(r+1));
        for(size_t k=1;k<=r;k++)
            sum=vaddq_u32(sum,k<=last?rgba_lanes(s+k*step):pn);
        if(n>2*r+1){
            size_t mid_e=last-r;
            for(size_t i=0;i<r;i++){
                store_rgba(d+i*step,neon_mulhi_u32(sum,inv));
                sum=vsubq_u32(vaddq_u32(sum,rgba_lanes(s+(i+r+1)*step)),p0);
            }
            for(size_t i=r;i<mid_e;i++){
                store_rgba(d+i*step,neon_mulhi_u32(sum,inv));
                sum=vsubq_u32(vaddq_u32(sum,rgba_lanes(s+(i+r+1)*step)),rgba_lanes(s+(i-r)*step));
            }
            for(size_t i=mid_e;i<n;i++){
                store_rgba(d+i*step,neon_mulhi_u32(sum,inv));
                sum=vsubq_u32(vaddq_u32(sum,pn),rgba_lanes(s+(i-r)*step));
            }
        }else{
            for(size_t i=0;i<n;i++){
                store_rgba(d+i*step,neon_mulhi_u32(sum,inv));
                uint32x4_t add_v=(i+r+1<=last)?rgba_lanes(s+(i+r+1)*step):pn;
                uint32x4_t sub_v=(i>=r)?rgba_lanes(s+(i-r)*step):p0;
                sum=vsubq_u32(vaddq_u32(sum,add_v),sub_v);
            }
        }
    }
}
#endif

bool roman_filter_clamp(uint8_t *p,uint8_t *tmp,size_t w,size_t h,size_t channels,size_t r)
{
    if(channels!=4 || !r)return roman_scalar_filter_clamp(p,tmp,w,h,channels,r);
    if(!p || !tmp || p==tmp || !w || !h || w>SIZE_MAX/4/h || r>1024)return false;
#if !defined(__aarch64__)
    box_horiz_clamp_scalar(tmp,p,h,w,r);
#else
    box_axis_clamp(tmp,p,h,w,w*4,4,r);
#endif
    box_vert_clamp4(p,tmp,w,h,r);
    return true;
}

static inline float32x4_t neon_clamp_f32(float32x4_t v,float32x4_t lo,float32x4_t hi)
{
    return vminq_f32(vmaxq_f32(v,lo),hi);
}

void roman_matrix(uint32_t *pixels,size_t count,float *m)
{
    static const float inv255=1.0f/255.0f;
    float32x4_t zero=vdupq_n_f32(0.0f), max255=vdupq_n_f32(255.0f), half=vdupq_n_f32(0.5f);
    float32x4_t vinv255=vdupq_n_f32(inv255);
    float32x4_t b0=vdupq_n_f32(m[4]*255.0f), b1=vdupq_n_f32(m[9]*255.0f);
    float32x4_t b2=vdupq_n_f32(m[14]*255.0f), b3=vdupq_n_f32(m[19]*255.0f);
    size_t i=0;
    for(;i+8<=count;i+=8){
        uint8x8x4_t ch=vld4_u8((const uint8_t *)(pixels+i));
        uint16x8_t b16=vmovl_u8(ch.val[0]), g16=vmovl_u8(ch.val[1]);
        uint16x8_t r16=vmovl_u8(ch.val[2]), a16=vmovl_u8(ch.val[3]);
        uint16x4_t or_hi, og_hi, ob_hi, oa_hi, or_lo, og_lo, ob_lo, oa_lo;
        for(int half_idx=0;half_idx<2;half_idx++){
            uint32x4_t bu=half_idx?vmovl_u16(vget_high_u16(b16)):vmovl_u16(vget_low_u16(b16));
            uint32x4_t gu=half_idx?vmovl_u16(vget_high_u16(g16)):vmovl_u16(vget_low_u16(g16));
            uint32x4_t ru=half_idx?vmovl_u16(vget_high_u16(r16)):vmovl_u16(vget_low_u16(r16));
            uint32x4_t au=half_idx?vmovl_u16(vget_high_u16(a16)):vmovl_u16(vget_low_u16(a16));
            float32x4_t bf=vcvtq_f32_u32(bu), gf=vcvtq_f32_u32(gu);
            float32x4_t rf=vcvtq_f32_u32(ru), af=vcvtq_f32_u32(au);
            const uint32_t *hp=pixels+i+(size_t)(half_idx*4);
            if((hp[0]&hp[1]&hp[2]&hp[3])<0xff000000u){
                float inva[4];
                for(int k=0;k<4;k++){
                    uint32_t av=hp[k]>>24;
                    inva[k]=av?255.0f/(float)av:0.0f;
                }
                float32x4_t f=vld1q_f32(inva);
                rf=vmulq_f32(rf,f); gf=vmulq_f32(gf,f); bf=vmulq_f32(bf,f);
            }
            float32x4_t oa=vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(b3,rf,m[15]),gf,m[16]),bf,m[17]),af,m[18]);
            oa=neon_clamp_f32(oa,zero,max255);
            uint32x4_t a_int=vcvtq_u32_f32(vaddq_f32(oa,half));
            float32x4_t cap=vcvtq_f32_u32(a_int);
            float32x4_t k=vmulq_f32(cap,vinv255);
            float32x4_t nr=vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(b0,rf,m[0]),gf,m[1]),bf,m[2]),af,m[3]);
            float32x4_t ng=vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(b1,rf,m[5]),gf,m[6]),bf,m[7]),af,m[8]);
            float32x4_t nb=vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(b2,rf,m[10]),gf,m[11]),bf,m[12]),af,m[13]);
            uint32x4_t r_int=vcvtq_u32_f32(vaddq_f32(neon_clamp_f32(vmulq_f32(nr,k),zero,cap),half));
            uint32x4_t g_int=vcvtq_u32_f32(vaddq_f32(neon_clamp_f32(vmulq_f32(ng,k),zero,cap),half));
            uint32x4_t b_int=vcvtq_u32_f32(vaddq_f32(neon_clamp_f32(vmulq_f32(nb,k),zero,cap),half));
            if(!half_idx){
                or_lo=vmovn_u32(r_int); og_lo=vmovn_u32(g_int);
                ob_lo=vmovn_u32(b_int); oa_lo=vmovn_u32(a_int);
            }else{
                or_hi=vmovn_u32(r_int); og_hi=vmovn_u32(g_int);
                ob_hi=vmovn_u32(b_int); oa_hi=vmovn_u32(a_int);
            }
        }
        uint8x8x4_t res;
        res.val[0]=vmovn_u16(vcombine_u16(ob_lo,ob_hi));
        res.val[1]=vmovn_u16(vcombine_u16(og_lo,og_hi));
        res.val[2]=vmovn_u16(vcombine_u16(or_lo,or_hi));
        res.val[3]=vmovn_u16(vcombine_u16(oa_lo,oa_hi));
        vst4_u8((uint8_t *)(pixels+i),res);
    }
    if(i<count)roman_scalar_matrix(pixels+i,count-i,m);
}

void roman_argb_to_rgb565(uint16_t *dst,const uint32_t *src,int32_t count,
                          int32_t x,int32_t y,bool swap_bytes,bool dither)
{
    if(count<8 || !dst || !src){
        roman_scalar_argb_to_rgb565(dst,src,count,x,y,swap_bytes,dither);
        return;
    }
    int32_t i=0;
    if(!dither){
        for(;i+8<=count;i+=8){
            uint8x8x4_t ch=vld4_u8((const uint8_t *)(src+i));
            uint16x8_t b=vshrq_n_u16(vmovl_u8(ch.val[0]),3);
            uint16x8_t g=vshlq_n_u16(vshrq_n_u16(vmovl_u8(ch.val[1]),2),5);
            uint16x8_t r=vshlq_n_u16(vshrq_n_u16(vmovl_u8(ch.val[2]),3),11);
            uint16x8_t v=vorrq_u16(vorrq_u16(r,g),b);
            if(swap_bytes)v=vreinterpretq_u16_u8(vrev16q_u8(vreinterpretq_u8_u16(v)));
            vst1q_u16(dst+i,v);
        }
    }else{
        static const uint8_t bayer[4][4]={
            {0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}
        };
        const uint8_t *brow=bayer[y&3];
        uint8_t d5a[8], d6a[8];
        for(int k=0;k<8;k++){
            uint8_t t=brow[(x+k)&3];
            d5a[k]=(uint8_t)(t>>1);
            d6a[k]=(uint8_t)(t>>2);
        }
        uint8x8_t vd5=vld1_u8(d5a), vd6=vld1_u8(d6a);
        for(;i+8<=count;i+=8){
            uint8x8x4_t ch=vld4_u8((const uint8_t *)(src+i));
            uint8x8_t b8=vqadd_u8(ch.val[0],vd5);
            uint8x8_t g8=vqadd_u8(ch.val[1],vd6);
            uint8x8_t r8=vqadd_u8(ch.val[2],vd5);
            uint16x8_t b=vshrq_n_u16(vmovl_u8(b8),3);
            uint16x8_t g=vshlq_n_u16(vshrq_n_u16(vmovl_u8(g8),2),5);
            uint16x8_t r=vshlq_n_u16(vshrq_n_u16(vmovl_u8(r8),3),11);
            uint16x8_t v=vorrq_u16(vorrq_u16(r,g),b);
            if(swap_bytes)v=vreinterpretq_u16_u8(vrev16q_u8(vreinterpretq_u8_u16(v)));
            vst1q_u16(dst+i,v);
        }
    }
    if(i<count)roman_scalar_argb_to_rgb565(dst+i,src+i,count-i,x+i,y,swap_bytes,dither);
}

void roman_rgb565_to_argb(uint32_t *dst,const uint16_t *src,int32_t count,bool swap_bytes)
{
    if(count<8 || !dst || !src){
        roman_scalar_rgb565_to_argb(dst,src,count,swap_bytes);
        return;
    }
    uint16x8_t m6=vdupq_n_u16(63u), m5=vdupq_n_u16(31u);
    uint8x8_t ff=vdup_n_u8(255u);
    int32_t i=0;
    for(;i+8<=count;i+=8){
        uint16x8_t v=vld1q_u16(src+i);
        if(swap_bytes)v=vreinterpretq_u16_u8(vrev16q_u8(vreinterpretq_u8_u16(v)));
        uint16x8_t r5=vshrq_n_u16(v,11);
        uint16x8_t g6=vandq_u16(vshrq_n_u16(v,5),m6);
        uint16x8_t b5=vandq_u16(v,m5);
        uint8x8x4_t out;
        out.val[0]=vmovn_u16(vorrq_u16(vshlq_n_u16(b5,3),vshrq_n_u16(b5,2)));
        out.val[1]=vmovn_u16(vorrq_u16(vshlq_n_u16(g6,2),vshrq_n_u16(g6,4)));
        out.val[2]=vmovn_u16(vorrq_u16(vshlq_n_u16(r5,3),vshrq_n_u16(r5,2)));
        out.val[3]=ff;
        vst4_u8((uint8_t *)(dst+i),out);
    }
    if(i<count)roman_scalar_rgb565_to_argb(dst+i,src+i,count-i,swap_bytes);
}

void roman_argb_to_rgba8888(uint8_t *dst,const uint32_t *src,int32_t count,bool unpremultiply)
{
    if(count<8 || !dst || !src){
        roman_scalar_argb_to_rgba8888(dst,src,count,unpremultiply);
        return;
    }
    int32_t i=0;
    if(!unpremultiply){
        for(;i+8<=count;i+=8){
            uint8x8x4_t ch=vld4_u8((const uint8_t *)(src+i));
            uint8x8_t tmp=ch.val[0];
            ch.val[0]=ch.val[2];
            ch.val[2]=tmp;
            vst4_u8(dst+(size_t)i*4,ch);
        }
    }else{
        uint32x4_t z=vdupq_n_u32(0u);
        for(;i+8<=count;i+=8){
            uint32_t s0=src[i],s1=src[i+1],s2=src[i+2],s3=src[i+3];
            uint32_t s4=src[i+4],s5=src[i+5],s6=src[i+6],s7=src[i+7];
            if((s0&s1&s2&s3&s4&s5&s6&s7)>=0xff000000u){
                uint8x8x4_t ch=vld4_u8((const uint8_t *)(src+i));
                uint8x8_t tmp=ch.val[0];
                ch.val[0]=ch.val[2];
                ch.val[2]=tmp;
                vst4_u8(dst+(size_t)i*4,ch);
            }else if(((s0|s1|s2|s3|s4|s5|s6|s7)&0xff000000u)==0u){
                vst1q_u8(dst+(size_t)i*4,vreinterpretq_u8_u32(z));
                vst1q_u8(dst+(size_t)i*4+16,vreinterpretq_u8_u32(z));
            }else{
                roman_scalar_argb_to_rgba8888(dst+(size_t)i*4,src+i,8,true);
            }
        }
    }
    if(i<count)roman_scalar_argb_to_rgba8888(dst+(size_t)i*4,src+i,count-i,unpremultiply);
}

void roman_over_row(uint32_t *dst,const uint32_t *src,int32_t count,uint32_t opacity)
{
    if(!opacity || count<=0)return;
    int32_t x=0;
    if(opacity==255u && count>=8){
        x=blend_over8(dst,src,NULL,count,255u);
    }else if(count>=8){
        x=blend_over8(dst,src,NULL,count,(uint8_t)opacity);
    }
    if(x<count)roman_scalar_over_row(dst+x,src+x,count-x,opacity);
}

void roman_tint_row(uint32_t *dst,int32_t count,uint8_t *mask,size_t stride,
                    uint32_t fx,uint32_t fy,bool inverse,bool behind,uint32_t argb)
{
    if(count<8 || !dst || !mask){
        roman_scalar_tint_row(dst,count,mask,stride,fx,fy,inverse,behind,argb);
        return;
    }
    uint32_t ink=roman_premultiply(argb);
    uint8x8_t sb=vdup_n_u8((uint8_t)ink);
    uint8x8_t sg=vdup_n_u8((uint8_t)(ink>>8));
    uint8x8_t sr=vdup_n_u8((uint8_t)(ink>>16));
    uint8x8_t sa=vdup_n_u8((uint8_t)(ink>>24));
    bool interp=(fx!=0u || fy!=0u);
    size_t dx=fx?1:0, dy=fy?stride:0;
    uint16x8_t vfx=vdupq_n_u16((uint16_t)fx), vifx=vdupq_n_u16((uint16_t)(128u-fx));
    uint16x4_t vfy=vdup_n_u16((uint16_t)fy), vify=vdup_n_u16((uint16_t)(128u-fy));
    int32_t i=0;
    for(;i<=count-8;i+=8){
        if(behind){
            if((dst[i]&dst[i+1]&dst[i+2]&dst[i+3]&dst[i+4]&dst[i+5]&dst[i+6]&dst[i+7])>=0xff000000u)
                continue;
            if(!interp && !inverse){
                uint64_t m8;
                __builtin_memcpy(&m8,mask+i,8);
                if(!m8)continue;
            }
        }
        uint8x8_t m;
        if(!interp){
            m=vld1_u8(mask+i);
        }else{
            uint16x8_t m00=vmovl_u8(vld1_u8(mask+i));
            uint16x8_t m01=vmovl_u8(vld1_u8(mask+i+dx));
            uint16x8_t m10=vmovl_u8(vld1_u8(mask+i+dy));
            uint16x8_t m11=vmovl_u8(vld1_u8(mask+i+dy+dx));
            uint16x8_t top=vmlaq_u16(vmulq_u16(m00,vifx),m01,vfx);
            uint16x8_t bot=vmlaq_u16(vmulq_u16(m10,vifx),m11,vfx);
            uint32x4_t lo=vmlal_u16(vmull_u16(vget_low_u16(top),vify),vget_low_u16(bot),vfy);
            uint32x4_t hi=vmlal_u16(vmull_u16(vget_high_u16(top),vify),vget_high_u16(bot),vfy);
            m=vmovn_u16(vcombine_u16(vshrn_n_u32(lo,14),vshrn_n_u32(hi,14)));
        }
        if(inverse)m=vmvn_u8(m);
#if defined(__aarch64__)
        if(behind && vget_lane_u64(vreinterpret_u64_u8(m),0)==0u)continue;
#endif
        uint8x8x4_t s;
        s.val[0]=scaled(sb,m);
        s.val[1]=scaled(sg,m);
        s.val[2]=scaled(sr,m);
        s.val[3]=scaled(sa,m);
        if(!behind){
            vst4_u8((uint8_t *)(dst+i),s);
        }else{
            uint8x8x4_t d=vld4_u8((const uint8_t *)(dst+i));
            uint8x8_t inv_da=vmvn_u8(d.val[3]);
            for(int k=0;k<4;k++)d.val[k]=vadd_u8(d.val[k],scaled(s.val[k],inv_da));
            vst4_u8((uint8_t *)(dst+i),d);
        }
    }
    if(i<count)roman_scalar_tint_row(dst+i,count-i,mask+i,stride,fx,fy,inverse,behind,argb);
}

static inline float32x4_t neon_sqrt_ramp_f32(float32x4_t x)
{
#if defined(__aarch64__)
    return vsqrtq_f32(x);
#else
    /* ARMv7 NEON: 1 Newton-Raphson step gives ~16-bit accuracy (>64x finer than 512-entry ramp). */
    uint32x4_t nz=vcgtq_f32(x,vdupq_n_f32(1e-12f));
    float32x4_t safe=vbslq_f32(nz,x,vdupq_n_f32(1.0f));
    float32x4_t r=vrsqrteq_f32(safe);
    r=vmulq_f32(r,vrsqrtsq_f32(vmulq_f32(safe,r),r));
    return vbslq_f32(nz,vmulq_f32(safe,r),vdupq_n_f32(0.0f));
#endif
}

static inline void neon_fill_u32(uint32_t *dst,int32_t n,uint32_t col)
{
    uint32x4_t vc=vdupq_n_u32(col);
    int32_t i=0;
    for(;i+16<=n;i+=16){
        vst1q_u32(dst+i,vc); vst1q_u32(dst+i+4,vc);
        vst1q_u32(dst+i+8,vc); vst1q_u32(dst+i+12,vc);
    }
    for(;i+4<=n;i+=4)vst1q_u32(dst+i,vc);
    for(;i<n;i++)dst[i]=col;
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

static __attribute__((noinline)) void neon_over_radial_d2_row(uint32_t *dst,const uint32_t *d2_lut,
                                    float u0,float du,float v0,float dv,
                                    float r0_sq,float inv_dr2,int32_t count)
{
    int32_t s_begin=0, s_end=count;
    uint32_t edge_col=d2_lut[1024];
    if(dv==0.0f){
        float v2=v0*v0;
        if(v2>=1.0f){
            if(edge_col)roman_span(dst,0,count,edge_col,256);
            return;
        }
        if(du>0.0f){
            float u_out=__builtin_sqrtf(1.0f-v2);
            if(u0<-u_out){
                float lead_f=(-u_out-u0)/du;
                int32_t lead=lead_f>=(float)count?count:(lead_f>0.0f?(int32_t)lead_f:0);
                if(lead>0){
                    if(edge_col)roman_span(dst,0,lead,edge_col,256);
                    s_begin=lead;
                }
            }
            float u_last=u0+du*(float)(count-1);
            if(u_last>u_out){
                float keep_f=(u_out-u0)/du+2.0f;
                int32_t keep=keep_f>=(float)count?count:(keep_f<=(float)s_begin?s_begin:(int32_t)keep_f);
                if(keep<count){
                    if(edge_col)roman_span(dst,keep,count,edge_col,256);
                    s_end=keep;
                }
            }
        }
    }
    static const uint8_t a_tbl[8]={3,3,3,3,7,7,7,7};
    uint8x8_t a_idx=vld1_u8(a_tbl);
    float sc=1024.0f*inv_dr2;
    float bs=0.5f-r0_sq*sc;
    float32x4_t vscale=vdupq_n_f32(sc), vbias=vdupq_n_f32(bs);
    float32x4_t vhalf=vdupq_n_f32(0.5f), vmax=vdupq_n_f32(1024.5f);
    int32_t idx_buf[256];
    int32_t pos=s_begin;
    while(pos+4<=s_end){
        int32_t chunk=(s_end-pos)&~3;
        if(chunk>256)chunk=256;
        float cu=u0+du*(float)pos;
        float u_init[4]={cu,cu+du,cu+2*du,cu+3*du};
        float32x4_t vu=vld1q_f32(u_init), vdu4=vdupq_n_f32(4.0f*du);
        float32x4_t vu2=vaddq_f32(vu,vdu4), vdu8=vdupq_n_f32(8.0f*du);
        int32_t k=0;
        if(dv==0.0f){
            float32x4_t vv2=vdupq_n_f32(v0*v0);
            for(;k+8<=chunk;k+=8){
                float32x4_t d2a=vmlaq_f32(vv2,vu,vu);
                float32x4_t d2b=vmlaq_f32(vv2,vu2,vu2);
                vst1q_s32(idx_buf+k,  vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,d2a,vscale),vhalf),vmax)));
                vst1q_s32(idx_buf+k+4,vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,d2b,vscale),vhalf),vmax)));
                vu=vaddq_f32(vu,vdu8); vu2=vaddq_f32(vu2,vdu8);
            }
            for(;k+4<=chunk;k+=4){
                float32x4_t d2=vmlaq_f32(vv2,vu,vu);
                vst1q_s32(idx_buf+k,vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,d2,vscale),vhalf),vmax)));
                vu=vaddq_f32(vu,vdu4);
            }
        }else{
            float cv=v0+dv*(float)pos;
            float v_init[4]={cv,cv+dv,cv+2*dv,cv+3*dv};
            float32x4_t vv=vld1q_f32(v_init), vdv4=vdupq_n_f32(4.0f*dv);
            float32x4_t vv2=vaddq_f32(vv,vdv4), vdv8=vdupq_n_f32(8.0f*dv);
            for(;k+8<=chunk;k+=8){
                float32x4_t d2a=vmlaq_f32(vmulq_f32(vu,vu),vv,vv);
                float32x4_t d2b=vmlaq_f32(vmulq_f32(vu2,vu2),vv2,vv2);
                vst1q_s32(idx_buf+k,  vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,d2a,vscale),vhalf),vmax)));
                vst1q_s32(idx_buf+k+4,vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,d2b,vscale),vhalf),vmax)));
                vu=vaddq_f32(vu,vdu8); vv=vaddq_f32(vv,vdv8);
                vu2=vaddq_f32(vu2,vdu8); vv2=vaddq_f32(vv2,vdv8);
            }
            for(;k+4<=chunk;k+=4){
                float32x4_t d2=vmlaq_f32(vmulq_f32(vu,vu),vv,vv);
                vst1q_s32(idx_buf+k,vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,d2,vscale),vhalf),vmax)));
                vu=vaddq_f32(vu,vdu4); vv=vaddq_f32(vv,vdv4);
            }
        }
        uint32_t *dst_p=dst+pos;
        for(int32_t j=0;j<chunk;j+=4){
#if !defined(__aarch64__)
            __builtin_prefetch(dst_p+j+32,1,0);
#endif
            uint32_t s0=d2_lut[idx_buf[j  ]];
            uint32_t s1=d2_lut[idx_buf[j+1]];
            uint32_t s2=d2_lut[idx_buf[j+2]];
            uint32_t s3=d2_lut[idx_buf[j+3]];
            uint32_t sor=s0|s1|s2|s3;
            if(!sor)continue;
            if(((s0&s1&s2&s3)&0xff000000u)==0xff000000u ||
               (dst_p[j]|dst_p[j+1]|dst_p[j+2]|dst_p[j+3])==0u){
                dst_p[j  ]=s0; dst_p[j+1]=s1; dst_p[j+2]=s2; dst_p[j+3]=s3;
                continue;
            }
            uint32x2_t p01=vset_lane_u32(s1,vdup_n_u32(s0),1);
            uint32x2_t p23=vset_lane_u32(s3,vdup_n_u32(s2),1);
            neon_over4_px(dst_p+j,vreinterpret_u8_u32(p01),vreinterpret_u8_u32(p23),a_idx,255u);
        }
        pos+=chunk;
    }
    for(;pos<s_end;pos++){
        float u=u0+du*(float)pos, v=v0+dv*(float)pos;
        float t=(u*u+v*v)*sc+bs;
        int32_t idx=t<=0.5f?0:(t>=1024.5f?1024:(int32_t)t);
        uint32_t s=d2_lut[idx];
        if(s){
            uint32_t inv=255u-(s>>24);
            dst[pos]=inv?s+roman_scale(dst[pos],inv):s;
        }
    }
}

static __attribute__((noinline)) void neon_sample_radial_d2_row(uint32_t *row,const uint32_t *d2_lut,
                                      float u0,float du,float v0,float dv,
                                      float r0_sq,float inv_dr2,int32_t count)
{
    int32_t s_begin=0, s_end=count;
    if(dv==0.0f){
        float v2=v0*v0;
        if(v2>=1.0f){
            neon_fill_u32(row,count,d2_lut[1024]);
            return;
        }
        if(du>0.0f){
            float u_out=__builtin_sqrtf(1.0f-v2);
            if(u0<-u_out){
                float lead_f=(-u_out-u0)/du;
                int32_t lead=lead_f>=(float)count?count:(lead_f>0.0f?(int32_t)lead_f:0);
                if(lead>0){
                    neon_fill_u32(row,lead,d2_lut[1024]);
                    s_begin=lead;
                }
            }
            float u_last=u0+du*(float)(count-1);
            if(u_last>u_out){
                float keep_f=(u_out-u0)/du+2.0f;
                int32_t keep=keep_f>=(float)count?count:(keep_f<=(float)s_begin?s_begin:(int32_t)keep_f);
                if(keep<count){
                    neon_fill_u32(row+keep,count-keep,d2_lut[1024]);
                    s_end=keep;
                }
            }
        }
    }
    float sc=1024.0f*inv_dr2;
    float bs=0.5f-r0_sq*sc;
    float32x4_t vscale=vdupq_n_f32(sc), vbias=vdupq_n_f32(bs);
    float32x4_t vhalf=vdupq_n_f32(0.5f), vmax=vdupq_n_f32(1024.5f);
    int32_t idx_buf[256];
    int32_t pos=s_begin;
    while(pos+4<=s_end){
        int32_t chunk=(s_end-pos)&~3;
        if(chunk>256)chunk=256;
        float cu=u0+du*(float)pos;
        float u_init[4]={cu,cu+du,cu+2*du,cu+3*du};
        float32x4_t vu=vld1q_f32(u_init), vdu4=vdupq_n_f32(4.0f*du);
        float32x4_t vu2=vaddq_f32(vu,vdu4), vdu8=vdupq_n_f32(8.0f*du);
        int32_t k=0;
        if(dv==0.0f){
            float32x4_t vv2=vdupq_n_f32(v0*v0);
            for(;k+8<=chunk;k+=8){
                float32x4_t d2a=vmlaq_f32(vv2,vu,vu);
                float32x4_t d2b=vmlaq_f32(vv2,vu2,vu2);
                vst1q_s32(idx_buf+k,  vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,d2a,vscale),vhalf),vmax)));
                vst1q_s32(idx_buf+k+4,vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,d2b,vscale),vhalf),vmax)));
                vu=vaddq_f32(vu,vdu8); vu2=vaddq_f32(vu2,vdu8);
            }
            for(;k+4<=chunk;k+=4){
                float32x4_t d2=vmlaq_f32(vv2,vu,vu);
                vst1q_s32(idx_buf+k,vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,d2,vscale),vhalf),vmax)));
                vu=vaddq_f32(vu,vdu4);
            }
        }else{
            float cv=v0+dv*(float)pos;
            float v_init[4]={cv,cv+dv,cv+2*dv,cv+3*dv};
            float32x4_t vv=vld1q_f32(v_init), vdv4=vdupq_n_f32(4.0f*dv);
            float32x4_t vv2=vaddq_f32(vv,vdv4), vdv8=vdupq_n_f32(8.0f*dv);
            for(;k+8<=chunk;k+=8){
                float32x4_t d2a=vmlaq_f32(vmulq_f32(vu,vu),vv,vv);
                float32x4_t d2b=vmlaq_f32(vmulq_f32(vu2,vu2),vv2,vv2);
                vst1q_s32(idx_buf+k,  vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,d2a,vscale),vhalf),vmax)));
                vst1q_s32(idx_buf+k+4,vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,d2b,vscale),vhalf),vmax)));
                vu=vaddq_f32(vu,vdu8); vv=vaddq_f32(vv,vdv8);
                vu2=vaddq_f32(vu2,vdu8); vv2=vaddq_f32(vv2,vdv8);
            }
            for(;k+4<=chunk;k+=4){
                float32x4_t d2=vmlaq_f32(vmulq_f32(vu,vu),vv,vv);
                vst1q_s32(idx_buf+k,vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,d2,vscale),vhalf),vmax)));
                vu=vaddq_f32(vu,vdu4); vv=vaddq_f32(vv,vdv4);
            }
        }
        uint32_t *dst_p=row+pos;
        for(int32_t j=0;j<chunk;j+=4){
            dst_p[j  ]=d2_lut[idx_buf[j  ]];
            dst_p[j+1]=d2_lut[idx_buf[j+1]];
            dst_p[j+2]=d2_lut[idx_buf[j+2]];
            dst_p[j+3]=d2_lut[idx_buf[j+3]];
        }
        pos+=chunk;
    }
    for(;pos<s_end;pos++){
        float u=u0+du*(float)pos, v=v0+dv*(float)pos;
        float t=(u*u+v*v)*sc+bs;
        int32_t idx=t<=0.5f?0:(t>=1024.5f?1024:(int32_t)t);
        row[pos]=d2_lut[idx];
    }
}

void roman_sample_strip_ramp(const RomanInk *ink,uint32_t *ramp,uint32_t *row,
                             int32_t x,int32_t y,int32_t count)
{
    if(count<=0)return;
    if(ink->texture.width>0 || ink->stop_count==0 || ink->conic || ink->dither){
        roman_scalar_sample_strip_ramp(ink,ramp,row,x,y,count);
        return;
    }
    if(ink->radial && ramp && ink->spread==0 && count>=4){
        float fx=(float)x+0.5f, fy=(float)y+0.5f;
        float u0=ink->a*fx+ink->c*fy+ink->e-ink->fx;
        float v0=ink->b*fx+ink->d*fy+ink->f-ink->fy;
        float du=ink->a, dv=ink->b;
        float32x4_t vzero=vdupq_n_f32(0.0f), vone=vdupq_n_f32(1.0f);
        float32x4_t v512=vdupq_n_f32(512.0f), vhalf=vdupq_n_f32(0.5f);
        if(ink->fx==0.0f && ink->fy==0.0f && ink->fr>=0.0f && ink->fr<1.0f){
            /* Analytic outer/inner circle chord skip when dv == 0 (axis-aligned radial):
             * skips sqrt on all pixels outside the circle and uses stack-buffered vst1q_s32
             * to avoid 20-cycle NEON->ARM vgetq_lane_s32 pipeline stalls on Cortex-A7. */
            int32_t s_begin=0, s_end=count;
            if(dv==0.0f){
                float v2=v0*v0;
                if(v2>=1.0f){
                    neon_fill_u32(row,count,ramp[512]);
                    return;
                }
                if(du>0.0f){
                    float u_out=__builtin_sqrtf(1.0f-v2);
                    if(u0<-u_out){
                        float lead_f=(-u_out-u0)/du;
                        int32_t lead=lead_f>=(float)count?count:(lead_f>0.0f?(int32_t)lead_f:0);
                        if(lead>0){
                            neon_fill_u32(row,lead,ramp[512]);
                            s_begin=lead;
                        }
                    }
                    float u_last=u0+du*(float)(count-1);
                    if(u_last>u_out){
                        float keep_f=(u_out-u0)/du+2.0f;
                        int32_t keep=keep_f>=(float)count?count:(keep_f<=(float)s_begin?s_begin:(int32_t)keep_f);
                        if(keep<count){
                            neon_fill_u32(row+keep,count-keep,ramp[512]);
                            s_end=keep;
                        }
                    }
                }
            }
            int32_t idx_buf[256];
            int32_t pos=s_begin;
            float vscale_f=ink->fr==0.0f?512.0f:(512.0f/(1.0f-ink->fr));
            float vbias_f=ink->fr==0.0f?0.5f:(0.5f-ink->fr*vscale_f);
            float32x4_t vscale=vdupq_n_f32(vscale_f), vbias=vdupq_n_f32(vbias_f);
            float32x4_t vmax512=vdupq_n_f32(512.5f);
            while(pos+4<=s_end){
                int32_t chunk=(s_end-pos)&~3;
                if(chunk>256)chunk=256;
                float cu=u0+du*(float)pos, cv=v0+dv*(float)pos;
                float u_init[4]={cu,cu+du,cu+2*du,cu+3*du};
                float v_init[4]={cv,cv+dv,cv+2*dv,cv+3*dv};
                float32x4_t vu=vld1q_f32(u_init), vdu4=vdupq_n_f32(4.0f*du);
                float32x4_t vv=vld1q_f32(v_init), vdv4=vdupq_n_f32(4.0f*dv);
                float32x4_t vu2=vaddq_f32(vu,vdu4), vv2=vaddq_f32(vv,vdv4);
                float32x4_t vdu8=vdupq_n_f32(8.0f*du), vdv8=vdupq_n_f32(8.0f*dv);
                int32_t k=0;
                if(ink->fr==0.0f){
                    for(;k+8<=chunk;k+=8){
                        float32x4_t d2a=vmlaq_f32(vmulq_f32(vu,vu),vv,vv);
                        float32x4_t d2b=vmlaq_f32(vmulq_f32(vu2,vu2),vv2,vv2);
                        float32x4_t ra=neon_sqrt_ramp_f32(vminq_f32(d2a,vone));
                        float32x4_t rb=neon_sqrt_ramp_f32(vminq_f32(d2b,vone));
                        vst1q_s32(idx_buf+k,  vcvtq_s32_f32(vmlaq_f32(vhalf,ra,v512)));
                        vst1q_s32(idx_buf+k+4,vcvtq_s32_f32(vmlaq_f32(vhalf,rb,v512)));
                        vu=vaddq_f32(vu,vdu8); vv=vaddq_f32(vv,vdv8);
                        vu2=vaddq_f32(vu2,vdu8); vv2=vaddq_f32(vv2,vdv8);
                    }
                    for(;k+4<=chunk;k+=4){
                        float32x4_t d2=vmlaq_f32(vmulq_f32(vu,vu),vv,vv);
                        float32x4_t r=neon_sqrt_ramp_f32(vminq_f32(d2,vone));
                        vst1q_s32(idx_buf+k,vcvtq_s32_f32(vmlaq_f32(vhalf,r,v512)));
                        vu=vaddq_f32(vu,vdu4); vv=vaddq_f32(vv,vdv4);
                    }
                }else{
                    for(;k+8<=chunk;k+=8){
                        float32x4_t d2a=vmlaq_f32(vmulq_f32(vu,vu),vv,vv);
                        float32x4_t d2b=vmlaq_f32(vmulq_f32(vu2,vu2),vv2,vv2);
                        float32x4_t ra=neon_sqrt_ramp_f32(vminq_f32(d2a,vone));
                        float32x4_t rb=neon_sqrt_ramp_f32(vminq_f32(d2b,vone));
                        vst1q_s32(idx_buf+k,  vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,ra,vscale),vhalf),vmax512)));
                        vst1q_s32(idx_buf+k+4,vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,rb,vscale),vhalf),vmax512)));
                        vu=vaddq_f32(vu,vdu8); vv=vaddq_f32(vv,vdv8);
                        vu2=vaddq_f32(vu2,vdu8); vv2=vaddq_f32(vv2,vdv8);
                    }
                    for(;k+4<=chunk;k+=4){
                        float32x4_t d2=vmlaq_f32(vmulq_f32(vu,vu),vv,vv);
                        float32x4_t r=neon_sqrt_ramp_f32(vminq_f32(d2,vone));
                        vst1q_s32(idx_buf+k,vcvtq_s32_f32(vminq_f32(vmaxq_f32(vmlaq_f32(vbias,r,vscale),vhalf),vmax512)));
                        vu=vaddq_f32(vu,vdu4); vv=vaddq_f32(vv,vdv4);
                    }
                }
                uint32_t *dst_p=row+pos;
                for(int32_t j=0;j<chunk;j+=4){
                    dst_p[j  ]=ramp[idx_buf[j  ]];
                    dst_p[j+1]=ramp[idx_buf[j+1]];
                    dst_p[j+2]=ramp[idx_buf[j+2]];
                    dst_p[j+3]=ramp[idx_buf[j+3]];
                }
                pos+=chunk;
            }
            if(pos<s_end)roman_scalar_sample_strip_ramp(ink,ramp,row+pos,x+pos,y,s_end-pos);
            return;
        }
        float u_init[4]={u0,u0+du,u0+2*du,u0+3*du};
        float v_init[4]={v0,v0+dv,v0+2*dv,v0+3*dv};
        float32x4_t vu=vld1q_f32(u_init), vdu4=vdupq_n_f32(4.0f*du);
        float32x4_t vv=vld1q_f32(v_init), vdv4=vdupq_n_f32(4.0f*dv);
        float dr=1.0f-ink->fr;
        float a=ink->fx*ink->fx+ink->fy*ink->fy-dr*dr;
        if(ink->fr>=0.0f && ink->fr<1.0f && a<-0.00001f){
            float inv_a=1.0f/a, fr2=ink->fr*ink->fr;
            float b0=u0*ink->fx+v0*ink->fy-ink->fr*dr;
            float db=du*ink->fx+dv*ink->fy;
            float b_init[4]={b0,b0+db,b0+2*db,b0+3*db};
            float32x4_t vb=vld1q_f32(b_init), vdb4=vdupq_n_f32(4.0f*db);
            float32x4_t va=vdupq_n_f32(a), vinva=vdupq_n_f32(inv_a), vfr2=vdupq_n_f32(fr2);
            int32_t idx_buf[256];
            int32_t pos=0;
            while(pos+4<=count){
                int32_t chunk=(count-pos)&~3;
                if(chunk>256)chunk=256;
                for(int32_t k=0;k<chunk;k+=4){
                    float32x4_t vc=vsubq_f32(vmlaq_f32(vmulq_f32(vu,vu),vv,vv),vfr2);
                    float32x4_t vdet=vmaxq_f32(vmlsq_f32(vmulq_f32(vb,vb),va,vc),vzero);
                    float32x4_t vt=vmulq_f32(vnegq_f32(vaddq_f32(vb,neon_sqrt_ramp_f32(vdet))),vinva);
                    vt=vminq_f32(vmaxq_f32(vt,vzero),vone);
                    vst1q_s32(idx_buf+k,vcvtq_s32_f32(vmlaq_f32(vhalf,vt,v512)));
                    vu=vaddq_f32(vu,vdu4);
                    vv=vaddq_f32(vv,vdv4);
                    vb=vaddq_f32(vb,vdb4);
                }
                uint32_t *dst_p=row+pos;
                for(int32_t j=0;j<chunk;j+=4){
                    dst_p[j  ]=ramp[idx_buf[j  ]];
                    dst_p[j+1]=ramp[idx_buf[j+1]];
                    dst_p[j+2]=ramp[idx_buf[j+2]];
                    dst_p[j+3]=ramp[idx_buf[j+3]];
                }
                pos+=chunk;
            }
            if(pos<count)roman_scalar_sample_strip_ramp(ink,ramp,row+pos,x+pos,y,count-pos);
            return;
        }
    }
    if(!ink->radial && ink->spread==0 && ramp && count>=4){
        float t0=ink->a*((float)x+0.5f)+ink->c*((float)y+0.5f)+ink->e;
        float dt=ink->a;
        if(dt==0.0f){
            float tc=t0<0.0f?0.0f:(t0>1.0f?1.0f:t0);
            neon_fill_u32(row,count,ramp[(int32_t)(tc*512.0f+0.5f)]);
            return;
        }
        float s0=t0*512.0f+0.5f, ds=dt*512.0f;
        float s_init[4]={s0,s0+ds,s0+2*ds,s0+3*ds};
        float32x4_t vs=vld1q_f32(s_init), vds4=vdupq_n_f32(4.0f*ds);
        float32x4_t vs2=vaddq_f32(vs,vds4), vds8=vdupq_n_f32(8.0f*ds);
        float32x4_t vhalf=vdupq_n_f32(0.5f), vmax512=vdupq_n_f32(512.5f);
        int32_t idx_buf[256];
        int32_t pos=0;
        while(pos+4<=count){
            int32_t chunk=(count-pos)&~3;
            if(chunk>256)chunk=256;
            int32_t k=0;
            for(;k+8<=chunk;k+=8){
                vst1q_s32(idx_buf+k,  vcvtq_s32_f32(vminq_f32(vmaxq_f32(vs,vhalf),vmax512)));
                vst1q_s32(idx_buf+k+4,vcvtq_s32_f32(vminq_f32(vmaxq_f32(vs2,vhalf),vmax512)));
                vs=vaddq_f32(vs,vds8); vs2=vaddq_f32(vs2,vds8);
            }
            for(;k+4<=chunk;k+=4){
                vst1q_s32(idx_buf+k,vcvtq_s32_f32(vminq_f32(vmaxq_f32(vs,vhalf),vmax512)));
                vs=vaddq_f32(vs,vds4); vs2=vaddq_f32(vs,vds4);
            }
            uint32_t *dst_p=row+pos;
            for(int32_t j=0;j<chunk;j+=4){
                dst_p[j  ]=ramp[idx_buf[j  ]];
                dst_p[j+1]=ramp[idx_buf[j+1]];
                dst_p[j+2]=ramp[idx_buf[j+2]];
                dst_p[j+3]=ramp[idx_buf[j+3]];
            }
            pos+=chunk;
        }
        if(pos<count)roman_scalar_sample_strip_ramp(ink,ramp,row+pos,x+pos,y,count-pos);
        return;
    }
    if(!ink->radial && !ramp && ink->spread==0 && ink->stop_count==2 &&
       ink->stops[0].offset==0.0f && ink->stops[1].offset==1.0f && count>=4){
        uint32_t ca=ink->stops[0].color, cb=ink->stops[1].color;
        if((ca>>24)==255u && (cb>>24)==255u){
            float t0=ink->a*((float)x+0.5f)+ink->c*((float)y+0.5f)+ink->e;
            float dt=ink->a;
            if(dt>=-1.0f && dt<=1.0f && count<=256 &&
               t0>=-64.0f && t0<=64.0f && t0+dt*(float)count>=-64.0f && t0+dt*(float)count<=64.0f){
                int32_t tq=(int32_t)(t0*16777216.0f+(t0>=0.0f?0.5f:-0.5f));
                int32_t dtq=(int32_t)(dt*16777216.0f+(dt>=0.0f?0.5f:-0.5f));
                int32_t i=0;
                if(dtq>0){ while(i<count && tq<=0){ row[i]=ca; tq+=dtq; i++; } }
                else if(dtq<0){ while(i<count && tq>=16777216){ row[i]=cb; tq+=dtq; i++; } }
                int32_t mid_end=i;
                if(dtq>0 && i<count && tq<16777216){
                    int32_t steps=(16777215-tq)/dtq+1;
                    mid_end=i+steps<count?i+steps:count;
                }else if(dtq<0 && i<count && tq>0){
                    int32_t steps=(tq-1)/(-dtq)+1;
                    mid_end=i+steps<count?i+steps:count;
                }else if(dtq==0 && tq>0 && tq<16777216){
                    mid_end=count;
                }
                if(i<mid_end){
                    int32_t r0=(int32_t)((ca>>16)&255u), g0=(int32_t)((ca>>8)&255u), b0=(int32_t)(ca&255u);
                    int32_t dr=(int32_t)((cb>>16)&255u)-r0, dg=(int32_t)((cb>>8)&255u)-g0, db=(int32_t)(cb&255u)-b0;
                    float t_start=t0+dt*(float)i;
                    float dr_f=(float)dr*dt*1048576.0f, dg_f=(float)dg*dt*1048576.0f, db_f=(float)db*dt*1048576.0f;
                    int32_t drq=(int32_t)(dr_f+(dr_f>=0.0f?0.5f:-0.5f));
                    int32_t dgq=(int32_t)(dg_f+(dg_f>=0.0f?0.5f:-0.5f));
                    int32_t dbq=(int32_t)(db_f+(db_f>=0.0f?0.5f:-0.5f));
                    float dr0_f=(float)dr*t_start*1048576.0f, dg0_f=(float)dg*t_start*1048576.0f, db0_f=(float)db*t_start*1048576.0f;
                    int32_t rq=(r0<<20)+524288+(int32_t)(dr0_f+(dr0_f>=0.0f?0.5f:-0.5f));
                    int32_t gq=(g0<<20)+524288+(int32_t)(dg0_f+(dg0_f>=0.0f?0.5f:-0.5f));
                    int32_t bq=(b0<<20)+524288+(int32_t)(db0_f+(db0_f>=0.0f?0.5f:-0.5f));
                    int32_t r_init[4]={rq,rq+drq,rq+2*drq,rq+3*drq};
                    int32_t g_init[4]={gq,gq+dgq,gq+2*dgq,gq+3*dgq};
                    int32_t b_init[4]={bq,bq+dbq,bq+2*dbq,bq+3*dbq};
                    int32x4_t vr=vld1q_s32(r_init), vdr4=vdupq_n_s32(4*drq);
                    int32x4_t vg=vld1q_s32(g_init), vdg4=vdupq_n_s32(4*dgq);
                    int32x4_t vb=vld1q_s32(b_init), vdb4=vdupq_n_s32(4*dbq);
                    uint32x4_t alpha=vdupq_n_u32(0xff000000u);
                    for(;i+4<=mid_end;i+=4){
                        uint32x4_t rr=vshlq_n_u32(vreinterpretq_u32_s32(vshrq_n_s32(vr,20)),16);
                        uint32x4_t gg=vshlq_n_u32(vreinterpretq_u32_s32(vshrq_n_s32(vg,20)),8);
                        uint32x4_t bb=vreinterpretq_u32_s32(vshrq_n_s32(vb,20));
                        vst1q_u32(row+i,vorrq_u32(vorrq_u32(alpha,rr),vorrq_u32(gg,bb)));
                        vr=vaddq_s32(vr,vdr4); vg=vaddq_s32(vg,vdg4); vb=vaddq_s32(vb,vdb4);
                    }
                    rq=vgetq_lane_s32(vr,0); gq=vgetq_lane_s32(vg,0); bq=vgetq_lane_s32(vb,0);
                    for(;i<mid_end;i++){
                        row[i]=0xff000000u|((uint32_t)(rq>>20)<<16)|((uint32_t)(gq>>20)<<8)|(uint32_t)(bq>>20);
                        rq+=drq; gq+=dgq; bq+=dbq;
                    }
                }
                uint32_t tail_col=(dtq>0 || (dtq==0 && tq>=16777216))?cb:ca;
                while(i<count){ row[i]=tail_col; i++; }
                return;
            }
        }
    }
    roman_scalar_sample_strip_ramp(ink,ramp,row,x,y,count);
}

#if defined(__aarch64__)
static inline uint32_t neon_proj_blend(uint32_t a,uint32_t b,uint32_t c,uint32_t d,
                                       uint32_t wa,uint32_t wb,uint32_t wc,uint32_t wd)
{
    uint32_t m=0x00ff00ffu;
    uint32_t lo=(((a&m)*wa+(b&m)*wb+(c&m)*wc+(d&m)*wd+0x00800080u)>>8)&m;
    uint32_t hi=((((a>>8)&m)*wa+((b>>8)&m)*wb+((c>>8)&m)*wc+((d>>8)&m)*wd+0x00800080u)>>8)&m;
    return lo|(hi<<8);
}

void roman_project_row(uint32_t *row,int32_t count,uint32_t *source,int32_t width,int32_t height,
                       size_t pitch,double *inverse,int32_t x,int32_t y)
{
    if(count<4 || !row || !source || !inverse){
        roman_scalar_project_row(row,count,source,width,height,pitch,inverse,x,y);
        return;
    }
    double cy=(double)y+0.5, cx0=(double)x+0.5;
    float un0=(float)(inverse[0]*cx0+inverse[1]*cy+inverse[2]);
    float vn0=(float)(inverse[3]*cx0+inverse[4]*cy+inverse[5]);
    float w0 =(float)(inverse[6]*cx0+inverse[7]*cy+inverse[8]);
    float du=(float)inverse[0], dv=(float)inverse[3], dw=(float)inverse[6];
    float max_u=(float)width*256.0f+256.0f, max_v=(float)height*256.0f+256.0f;
    float fi_init[4]={0.0f,1.0f,2.0f,3.0f};
    float32x4_t vfi=vld1q_f32(fi_init), vstep4=vdupq_n_f32(4.0f);
    float32x4_t vun0=vdupq_n_f32(un0), vdu=vdupq_n_f32(du);
    float32x4_t vvn0=vdupq_n_f32(vn0), vdv=vdupq_n_f32(dv);
    float32x4_t vw0 =vdupq_n_f32(w0),  vdw=vdupq_n_f32(dw);
    float32x4_t v256=vdupq_n_f32(256.0f), v128=vdupq_n_f32(128.0f), vhalf=vdupq_n_f32(0.5f);
    float32x4_t vzero=vdupq_n_f32(0.0f), vmaxu=vdupq_n_f32(max_u), vmaxv=vdupq_n_f32(max_v);
    int32_t i=0;
    for(;i+4<=count;i+=4){
        float32x4_t vun=vaddq_f32(vun0,vmulq_f32(vfi,vdu));
        float32x4_t vvn=vaddq_f32(vvn0,vmulq_f32(vfi,vdv));
        float32x4_t vw =vaddq_f32(vw0, vmulq_f32(vfi,vdw));
        uint32x4_t wpos=vcgtq_f32(vw,vzero);
        float32x4_t safe_w=vbslq_f32(wpos,vw,v256);
        float32x4_t scale=vdivq_f32(v256,safe_w);
        float32x4_t vu=vaddq_f32(vmulq_f32(vun,scale),v128);
        float32x4_t vv=vaddq_f32(vmulq_f32(vvn,scale),v128);
        uint32x4_t ok=vandq_u32(wpos,vandq_u32(
            vandq_u32(vcgeq_f32(vu,vzero),vcltq_f32(vu,vmaxu)),
            vandq_u32(vcgeq_f32(vv,vzero),vcltq_f32(vv,vmaxv))));
        uint32x4_t vix=vcvtq_u32_f32(vaddq_f32(vu,vhalf));
        uint32x4_t viy=vcvtq_u32_f32(vaddq_f32(vv,vhalf));
        uint32_t ok0=vgetq_lane_u32(ok,0), ok1=vgetq_lane_u32(ok,1);
        uint32_t ok2=vgetq_lane_u32(ok,2), ok3=vgetq_lane_u32(ok,3);
        uint32_t ix0=vgetq_lane_u32(vix,0), ix1=vgetq_lane_u32(vix,1);
        uint32_t ix2=vgetq_lane_u32(vix,2), ix3=vgetq_lane_u32(vix,3);
        uint32_t iy0=vgetq_lane_u32(viy,0), iy1=vgetq_lane_u32(viy,1);
        uint32_t iy2=vgetq_lane_u32(viy,2), iy3=vgetq_lane_u32(viy,3);
        uint32_t oks[4]={ok0,ok1,ok2,ok3};
        uint32_t ixs[4]={ix0,ix1,ix2,ix3};
        uint32_t iys[4]={iy0,iy1,iy2,iy3};
        for(int k=0;k<4;k++){
            if(!oks[k]){ row[i+k]=0u; continue; }
            int32_t l=(int32_t)(ixs[k]>>8)-1, t=(int32_t)(iys[k]>>8)-1;
            if(l>=width || t>=height){ row[i+k]=0u; continue; }
            uint32_t fx=ixs[k]&255u, fy=iys[k]&255u;
            uint32_t wa=((256u-fx)*(256u-fy))>>8;
            uint32_t wb=(fx*(256u-fy))>>8;
            uint32_t wc=((256u-fx)*fy)>>8;
            uint32_t wd=256u-wa-wb-wc;
            if(l>=0 && l+1<width && t>=0 && t+1<height){
                size_t p=(size_t)t*pitch+(size_t)l;
                size_t q=p+pitch;
                row[i+k]=neon_proj_blend(source[p],source[p+1],source[q],source[q+1],wa,wb,wc,wd);
            }else{
                uint32_t a=0,b=0,c=0,d=0;
                if(t>=0){
                    size_t p=(size_t)t*pitch;
                    if(l>=0)a=source[p+(size_t)l];
                    if(l+1<width)b=source[p+(size_t)(l+1)];
                }
                if(t+1<height){
                    size_t q=(size_t)(t+1)*pitch;
                    if(l>=0)c=source[q+(size_t)l];
                    if(l+1<width)d=source[q+(size_t)(l+1)];
                }
                row[i+k]=neon_proj_blend(a,b,c,d,wa,wb,wc,wd);
            }
        }
        vfi=vaddq_f32(vfi,vstep4);
    }
    if(i<count)roman_scalar_project_row(row+i,count-i,source,width,height,pitch,inverse,x+i,y);
}
#else
void roman_project_row(uint32_t *row,int32_t count,uint32_t *source,int32_t width,int32_t height,
                       size_t pitch,double *inverse,int32_t x,int32_t y)
{
    roman_scalar_project_row(row,count,source,width,height,pitch,inverse,x,y);
}
#endif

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

static inline uint8x16_t neon_bilerp_vrow4_fx8(const int16_t *vrow,size_t x0,size_t x1,
                                               size_t x2,size_t x3,int16x4_t vfx8)
{
    /* Exact identity: ((lo<<7) + (hi-lo)*fx) >> 14 == (lo + floor((hi-lo)*fx/128)) >> 7.
     * VQDMULH computes (2 * (hi-lo) * (fx<<8)) >> 16 == floor((hi-lo)*fx/128) in 16-bit,
     * processing 2 pixels (8 channels) per instruction with zero 32-bit widening. */
    int16x8_t w01=vcombine_s16(vdup_lane_s16(vfx8,0),vdup_lane_s16(vfx8,1));
    int16x8_t w23=vcombine_s16(vdup_lane_s16(vfx8,2),vdup_lane_s16(vfx8,3));
    if(x0==x3){
        int16x8_t v=vld1q_s16(vrow+x0);
        int16x4_t lo=vget_low_s16(v), diff=vsub_s16(vget_high_s16(v),lo);
        int16x8_t lo2=vcombine_s16(lo,lo), diff2=vcombine_s16(diff,diff);
        uint8x8_t p01=vshrn_n_u16(vreinterpretq_u16_s16(vaddq_s16(lo2,vqdmulhq_s16(diff2,w01))),7);
        uint8x8_t p23=vshrn_n_u16(vreinterpretq_u16_s16(vaddq_s16(lo2,vqdmulhq_s16(diff2,w23))),7);
        return vcombine_u8(p01,p23);
    }
    int16x8_t a0=vld1q_s16(vrow+x0), a1=vld1q_s16(vrow+x1);
    int16x8_t a2=vld1q_s16(vrow+x2), a3=vld1q_s16(vrow+x3);
    int16x8_t lo01=vcombine_s16(vget_low_s16(a0),vget_low_s16(a1));
    int16x8_t hi01=vcombine_s16(vget_high_s16(a0),vget_high_s16(a1));
    int16x8_t lo23=vcombine_s16(vget_low_s16(a2),vget_low_s16(a3));
    int16x8_t hi23=vcombine_s16(vget_high_s16(a2),vget_high_s16(a3));
    uint8x8_t p01=vshrn_n_u16(vreinterpretq_u16_s16(vaddq_s16(lo01,vqdmulhq_s16(vsubq_s16(hi01,lo01),w01))),7);
    uint8x8_t p23=vshrn_n_u16(vreinterpretq_u16_s16(vaddq_s16(lo23,vqdmulhq_s16(vsubq_s16(hi23,lo23),w23))),7);
    return vcombine_u8(p01,p23);
}

static inline bool neon_row_opaque(const uint32_t *row,int32_t n)
{
    int32_t i=0;
#if !defined(__aarch64__)
    for(;i+8<=n;i+=8){
        const uint32_t *p=row+i;
        if(((p[0]&p[1]&p[2]&p[3]&p[4]&p[5]&p[6]&p[7])&0xff000000u)!=0xff000000u)return false;
    }
#else
    for(;i+8<=n;i+=8){
        uint32x4_t a=vandq_u32(vld1q_u32(row+i),vld1q_u32(row+i+4));
        uint32x2_t p=vand_u32(vget_low_u32(a),vget_high_u32(a));
        if(((vget_lane_u32(p,0)&vget_lane_u32(p,1))&0xff000000u)!=0xff000000u)return false;
    }
#endif
    uint32_t m=0xff000000u;
    for(;i<n;i++)m&=row[i];
    return (m&0xff000000u)==0xff000000u;
}

/* Fused NEON bilinear horizontal sampler + Porter-Duff OVER (exact Q24 coords).
 * Keeps fx in NEON lanes, pre-blends vertical rows on upscales (bit-exact), and
 * bypasses dst reads / OVER blending when the source rows are opaque. */
static inline uint8x16_t neon_bilerp_vrow4_down(const int16_t *vrow,size_t x0,size_t x1,
                                                size_t x2,size_t x3,int16x4_t vfx8)
{
    int16x8_t w01=vcombine_s16(vdup_lane_s16(vfx8,0),vdup_lane_s16(vfx8,1));
    int16x8_t w23=vcombine_s16(vdup_lane_s16(vfx8,2),vdup_lane_s16(vfx8,3));
    int16x8_t lo01=vcombine_s16(vld1_s16(vrow+x0),vld1_s16(vrow+x1));
    int16x8_t hi01=vcombine_s16(vld1_s16(vrow+x0+4),vld1_s16(vrow+x1+4));
    int16x8_t lo23=vcombine_s16(vld1_s16(vrow+x2),vld1_s16(vrow+x3));
    int16x8_t hi23=vcombine_s16(vld1_s16(vrow+x2+4),vld1_s16(vrow+x3+4));
    uint8x8_t p01=vshrn_n_u16(vreinterpretq_u16_s16(vaddq_s16(lo01,vqdmulhq_s16(vsubq_s16(hi01,lo01),w01))),7);
    uint8x8_t p23=vshrn_n_u16(vreinterpretq_u16_s16(vaddq_s16(lo23,vqdmulhq_s16(vsubq_s16(hi23,lo23),w23))),7);
    return vcombine_u8(p01,p23);
}

static __attribute__((noinline)) void neon_vrow_bilerp_copy_up(uint32_t *dst,const int16_t *vrow,
                                                               int32_t n,uint32_t u32,uint32_t du32)
{
    uint32_t u_init[4]={u32,u32+du32,u32+2*du32,u32+3*du32};
    uint32x4_t vu=vld1q_u32(u_init), vdu4=vdupq_n_u32(4*du32), vmask8=vdupq_n_u32(0x7f00u);
    uint32_t *end=dst+n;
    for(;dst<end;dst+=4){
        size_t x0=(u32>>24)*4; u32+=du32;
        size_t x1=(u32>>24)*4; u32+=du32;
        size_t x2=(u32>>24)*4; u32+=du32;
        size_t x3=(u32>>24)*4; u32+=du32;
        int16x4_t vfx8=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,9),vmask8)));
        vu=vaddq_u32(vu,vdu4);
        vst1q_u8((uint8_t *)dst,neon_bilerp_vrow4_fx8(vrow,x0,x1,x2,x3,vfx8));
    }
}

static __attribute__((noinline)) void neon_vrow_bilerp_copy_down(uint32_t *dst,const int16_t *vrow,
                                                                 int32_t n,uint32_t u32,uint32_t du32)
{
    uint32_t u_init[4]={u32,u32+du32,u32+2*du32,u32+3*du32};
    uint32x4_t vu=vld1q_u32(u_init), vdu4=vdupq_n_u32(4*du32), vmask8=vdupq_n_u32(0x7f00u);
    uint32_t *end=dst+n;
    for(;dst<end;dst+=4){
        size_t x0=(u32>>24)*4; u32+=du32;
        size_t x1=(u32>>24)*4; u32+=du32;
        size_t x2=(u32>>24)*4; u32+=du32;
        size_t x3=(u32>>24)*4; u32+=du32;
        int16x4_t vfx8=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,9),vmask8)));
        vu=vaddq_u32(vu,vdu4);
        vst1q_u8((uint8_t *)dst,neon_bilerp_vrow4_down(vrow,x0,x1,x2,x3,vfx8));
    }
}

static __attribute__((noinline)) void neon_vrow_bilerp_over_up(uint32_t *dst,const int16_t *vrow,
                                                               int32_t n,uint32_t u32,uint32_t du32,
                                                               uint8_t opacity)
{
    static const uint8_t a_tbl[8]={3,3,3,3,7,7,7,7};
    uint8x8_t a_idx=vld1_u8(a_tbl);
    uint32_t u_init[4]={u32,u32+du32,u32+2*du32,u32+3*du32};
    uint32x4_t vu=vld1q_u32(u_init), vdu4=vdupq_n_u32(4*du32), vmask8=vdupq_n_u32(0x7f00u);
    uint32_t *end=dst+n;
    if(opacity==255u){
        for(;dst<end;dst+=4){
#if !defined(__aarch64__)
            __builtin_prefetch(dst+32,1,0);
#endif
            size_t x0=(u32>>24)*4; u32+=du32;
            size_t x1=(u32>>24)*4; u32+=du32;
            size_t x2=(u32>>24)*4; u32+=du32;
            size_t x3=(u32>>24)*4; u32+=du32;
            int16x4_t vfx8=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,9),vmask8)));
            vu=vaddq_u32(vu,vdu4);
            uint8x16_t p=neon_bilerp_vrow4_fx8(vrow,x0,x1,x2,x3,vfx8);
            neon_over4_px(dst,vget_low_u8(p),vget_high_u8(p),a_idx,255u);
        }
    }else{
        for(;dst<end;dst+=4){
#if !defined(__aarch64__)
            __builtin_prefetch(dst+32,1,0);
#endif
            size_t x0=(u32>>24)*4; u32+=du32;
            size_t x1=(u32>>24)*4; u32+=du32;
            size_t x2=(u32>>24)*4; u32+=du32;
            size_t x3=(u32>>24)*4; u32+=du32;
            int16x4_t vfx8=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,9),vmask8)));
            vu=vaddq_u32(vu,vdu4);
            uint8x16_t p=neon_bilerp_vrow4_fx8(vrow,x0,x1,x2,x3,vfx8);
            neon_over4_px(dst,vget_low_u8(p),vget_high_u8(p),a_idx,opacity);
        }
    }
}

static __attribute__((noinline)) void neon_vrow_bilerp_over_down(uint32_t *dst,const int16_t *vrow,
                                                                 int32_t n,uint32_t u32,uint32_t du32,
                                                                 uint8_t opacity)
{
    static const uint8_t a_tbl[8]={3,3,3,3,7,7,7,7};
    uint8x8_t a_idx=vld1_u8(a_tbl);
    uint32_t u_init[4]={u32,u32+du32,u32+2*du32,u32+3*du32};
    uint32x4_t vu=vld1q_u32(u_init), vdu4=vdupq_n_u32(4*du32), vmask8=vdupq_n_u32(0x7f00u);
    uint32_t *end=dst+n;
    if(opacity==255u){
        for(;dst<end;dst+=4){
#if !defined(__aarch64__)
            __builtin_prefetch(dst+32,1,0);
#endif
            size_t x0=(u32>>24)*4; u32+=du32;
            size_t x1=(u32>>24)*4; u32+=du32;
            size_t x2=(u32>>24)*4; u32+=du32;
            size_t x3=(u32>>24)*4; u32+=du32;
            int16x4_t vfx8=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,9),vmask8)));
            vu=vaddq_u32(vu,vdu4);
            uint8x16_t p=neon_bilerp_vrow4_down(vrow,x0,x1,x2,x3,vfx8);
            neon_over4_px(dst,vget_low_u8(p),vget_high_u8(p),a_idx,255u);
        }
    }else{
        for(;dst<end;dst+=4){
#if !defined(__aarch64__)
            __builtin_prefetch(dst+32,1,0);
#endif
            size_t x0=(u32>>24)*4; u32+=du32;
            size_t x1=(u32>>24)*4; u32+=du32;
            size_t x2=(u32>>24)*4; u32+=du32;
            size_t x3=(u32>>24)*4; u32+=du32;
            int16x4_t vfx8=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,9),vmask8)));
            vu=vaddq_u32(vu,vdu4);
            uint8x16_t p=neon_bilerp_vrow4_down(vrow,x0,x1,x2,x3,vfx8);
            neon_over4_px(dst,vget_low_u8(p),vget_high_u8(p),a_idx,opacity);
        }
    }
}

static __attribute__((noinline)) void neon_blend_scaled_row(uint32_t *dst,const uint32_t *src,int32_t sw,int32_t sh,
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
    bool opaque=false;
    if(opacity==255u && count>=8){
        int32_t s0=0, s1=sw-1;
        if(duq>0){
            int64_t u_first=uq<0?0:(uq>max_u?max_u:uq);
            int64_t u_last=uq+(int64_t)(count-1)*duq;
            if(u_last<0)u_last=0; else if(u_last>max_u)u_last=max_u;
            s0=(int32_t)(u_first>>24);
            s1=(int32_t)(u_last>>24)+1;
            if(s1>=sw)s1=sw-1;
        }
        int32_t slen=s1-s0+1;
        opaque=neon_row_opaque(row0+s0,slen) && (!fy || neon_row_opaque(row1+s0,slen));
    }
    int32_t i=0;
    if(duq>0){
        while(i<count && uq<0){
            uint32_t p=fy?roman_bilinear(row0[0],row0[0],row1[0],row1[0],0,fy):row0[0];
            if(opacity<255u)p=roman_scale(p,opacity);
            if(p){uint32_t inv=255u-(p>>24); dst[i]=inv?p+roman_scale(dst[i],inv):p;}
            i++; uq+=duq;
        }
        int64_t limit=max_u-3*duq;
        if(duq==(1LL<<24) && uq>=0 && uq<limit){
            /* 1:1 width with fractional (fx, fy) offset: contiguous NEON loads, zero scatter! */
            size_t ix=(size_t)(uq>>24);
            uint8_t fx8=(uint8_t)((uq>>17)&127);
            uint8x8_t v_fx8=vdup_n_u8(fx8), v_ifx8=vdup_n_u8((uint8_t)(128u-fx8));
            uint16x4_t v_fy16=vdup_n_u16(fy), v_ify16=vdup_n_u16((uint16_t)(128u-fy));
            size_t max_ix=(size_t)(sw-1);
            if(fx8==0 && fy==0){
                int32_t avail=(int32_t)(max_ix+1-ix);
                int32_t run=count-i<avail?count-i:avail;
                if(opaque){
                    __builtin_memcpy(dst+i,row0+ix,(size_t)run*4);
                }else{
                    roman_over_row(dst+i,(uint32_t *)(row0+ix),run,opacity);
                }
                i+=run; uq+=(int64_t)run<<24;
            }else if(fx8==0){
                while(i+4<=count && ix+4<=max_ix+1){
                    uint8x16_t r0=vld1q_u8((const uint8_t *)(row0+ix));
                    uint8x16_t r1=vld1q_u8((const uint8_t *)(row1+ix));
                    uint8x8_t p01=vshrn_n_u16(vmlal_u8(vmull_u8(vget_low_u8(r0),v_ify8),vget_low_u8(r1),v_fy8),7);
                    uint8x8_t p23=vshrn_n_u16(vmlal_u8(vmull_u8(vget_high_u8(r0),v_ify8),vget_high_u8(r1),v_fy8),7);
                    if(opaque)vst1q_u8((uint8_t *)(dst+i),vcombine_u8(p01,p23));
                    else neon_over4_px(dst+i,p01,p23,a_idx,opacity);
                    i+=4; ix+=4; uq+=4LL<<24;
                }
            }else if(fy==0){
                while(i+4<=count && ix+4<=max_ix){
                    uint8x16_t a=vld1q_u8((const uint8_t *)(row0+ix));
                    uint8x16_t b=vld1q_u8((const uint8_t *)(row0+ix+1));
                    uint8x8_t p01=vshrn_n_u16(vmlal_u8(vmull_u8(vget_low_u8(a),v_ifx8),vget_low_u8(b),v_fx8),7);
                    uint8x8_t p23=vshrn_n_u16(vmlal_u8(vmull_u8(vget_high_u8(a),v_ifx8),vget_high_u8(b),v_fx8),7);
                    if(opaque)vst1q_u8((uint8_t *)(dst+i),vcombine_u8(p01,p23));
                    else neon_over4_px(dst+i,p01,p23,a_idx,opacity);
                    i+=4; ix+=4; uq+=4LL<<24;
                }
            }else{
                while(i+4<=count && ix+4<=max_ix){
                    uint8x16_t a=vld1q_u8((const uint8_t *)(row0+ix));
                    uint8x16_t b=vld1q_u8((const uint8_t *)(row0+ix+1));
                    uint8x16_t c=vld1q_u8((const uint8_t *)(row1+ix));
                    uint8x16_t d=vld1q_u8((const uint8_t *)(row1+ix+1));
                    uint16x8_t t01=vmlal_u8(vmull_u8(vget_low_u8(a),v_ifx8),vget_low_u8(b),v_fx8);
                    uint16x8_t b01=vmlal_u8(vmull_u8(vget_low_u8(c),v_ifx8),vget_low_u8(d),v_fx8);
                    uint16x8_t t23=vmlal_u8(vmull_u8(vget_high_u8(a),v_ifx8),vget_high_u8(b),v_fx8);
                    uint16x8_t b23=vmlal_u8(vmull_u8(vget_high_u8(c),v_ifx8),vget_high_u8(d),v_fx8);
                    uint16x4_t q0=vshrn_n_u32(vmlal_u16(vmull_u16(vget_low_u16(t01),v_ify16),vget_low_u16(b01),v_fy16),14);
                    uint16x4_t q1=vshrn_n_u32(vmlal_u16(vmull_u16(vget_high_u16(t01),v_ify16),vget_high_u16(b01),v_fy16),14);
                    uint16x4_t q2=vshrn_n_u32(vmlal_u16(vmull_u16(vget_low_u16(t23),v_ify16),vget_low_u16(b23),v_fy16),14);
                    uint16x4_t q3=vshrn_n_u32(vmlal_u16(vmull_u16(vget_high_u16(t23),v_ify16),vget_high_u16(b23),v_fy16),14);
                    uint8x8_t p01=vmovn_u16(vcombine_u16(q0,q1)), p23=vmovn_u16(vcombine_u16(q2,q3));
                    if(opaque)vst1q_u8((uint8_t *)(dst+i),vcombine_u8(p01,p23));
                    else neon_over4_px(dst+i,p01,p23,a_idx,opacity);
                    i+=4; ix+=4; uq+=4LL<<24;
                }
            }
        }else if(sw<=255 && uq>=0 && uq<limit && duq<(1LL<<31) && (!fy || (opaque && count-i>=sw*2))){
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
            }else{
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
                int32_t n_whole=((count-i)&~3);
                int32_t max_w=(int32_t)((lim32-1u-u32)/(4u*du32)+1u)*4;
                if(max_w<n_whole)n_whole=max_w;
                if(n_whole>0){
                    if(du32<(1u<<24))neon_vrow_bilerp_copy_up(dst+i,vrow,n_whole,u32,du32);
                    else neon_vrow_bilerp_copy_down(dst+i,vrow,n_whole,u32,du32);
                    u32+=(uint32_t)n_whole*du32;
                    i+=n_whole;
                }
            }
            uq=(int64_t)u32;
        }else if(uq>=0 && uq<limit){
            /* Pure 32-bit split (ui, uf) Q24 stepper: bit-exact for any sw, zero 64-bit math on ARMv7. */
            int64_t max_steps=(limit-1-uq)/(4*duq)+1;
            int32_t steps=(count-i)>>2;
            if(max_steps<(int64_t)steps)steps=(int32_t)max_steps;
            int32_t loop_end=i+steps*4;
            uint32_t ui=(uint32_t)(uq>>24), uf=(uint32_t)(uq&0xffffffu);
            uint32_t dui=(uint32_t)(duq>>24), duf=(uint32_t)(duq&0xffffffu);
            uint32_t f_init[4]={(uint32_t)uq,(uint32_t)(uq+duq),(uint32_t)(uq+2*duq),(uint32_t)(uq+3*duq)};
            uint32x4_t vu=vld1q_u32(f_init), vdu4=vdupq_n_u32((uint32_t)(4*duq)), vmask=vdupq_n_u32(127);
            if(!fy){
                if(opaque){
                    for(;i<loop_end;i+=4){
                        size_t x0=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
                        size_t x1=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
                        size_t x2=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
                        size_t x3=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
#if !defined(__aarch64__)
                        __builtin_prefetch(row0+x3+8,0,0);
#endif
                        int16x4_t vfx=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,17),vmask)));
                        vu=vaddq_u32(vu,vdu4);
                        uint16x4_t p0=neon_bilerp_h_lane(row0+x0,vfx,0);
                        uint16x4_t p1=neon_bilerp_h_lane(row0+x1,vfx,1);
                        uint16x4_t p2=neon_bilerp_h_lane(row0+x2,vfx,2);
                        uint16x4_t p3=neon_bilerp_h_lane(row0+x3,vfx,3);
                        vst1q_u8((uint8_t *)(dst+i),vcombine_u8(vmovn_u16(vcombine_u16(p0,p1)),vmovn_u16(vcombine_u16(p2,p3))));
                    }
                }else{
                    for(;i<loop_end;i+=4){
                        size_t x0=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
                        size_t x1=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
                        size_t x2=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
                        size_t x3=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
#if !defined(__aarch64__)
                        __builtin_prefetch(row0+x3+8,0,0);
                        __builtin_prefetch(dst+i+16,1,0);
#endif
                        int16x4_t vfx=vreinterpret_s16_u16(vmovn_u32(vandq_u32(vshrq_n_u32(vu,17),vmask)));
                        vu=vaddq_u32(vu,vdu4);
                        uint16x4_t p0=neon_bilerp_h_lane(row0+x0,vfx,0);
                        uint16x4_t p1=neon_bilerp_h_lane(row0+x1,vfx,1);
                        uint16x4_t p2=neon_bilerp_h_lane(row0+x2,vfx,2);
                        uint16x4_t p3=neon_bilerp_h_lane(row0+x3,vfx,3);
                        neon_over4_px(dst+i,vmovn_u16(vcombine_u16(p0,p1)),vmovn_u16(vcombine_u16(p2,p3)),a_idx,opacity);
                    }
                }
            }else if(steps>0 && duq<=(2LL<<24)){
                /* Rebase each L1-sized chunk to local uint32_t Q24 (vlen<=255, fits in 2 KB L1).
                 * For translucent rows, do a zero-stall GPR alpha scan in 32-px chunks BEFORE
                 * building vrow so transparent chunks skip all NEON work and opaque chunks direct-store. */
                int16_t vrow[256*4];
                uint32_t du32=(uint32_t)duq;
                bool is_down=duq>=(1LL<<24);
                int32_t chunk_px=opaque?120:64;
                int64_t u_cur=uq;
                while(i<loop_end){
                    int32_t chunk_end=i+chunk_px;
                    if(chunk_end>loop_end)chunk_end=loop_end;
                    int32_t sx0=(int32_t)(u_cur>>24);
                    int64_t u_end=u_cur+(int64_t)(chunk_end-i-1)*duq;
                    int32_t sx1=(int32_t)(u_end>>24)+1;
                    if(sx1>=sw)sx1=sw-1;
                    int32_t vlen=sx1-sx0+1;
                    if(vlen>256)break;
                    const uint32_t *r0p=row0+sx0, *r1p=row1+sx0;
                    uint32_t u32=(uint32_t)(u_cur&0xffffffLL);
                    int32_t n_chunk=chunk_end-i;
                    bool chunk_copy=opaque;
                    if(!opaque){
                        int32_t mid=vlen>>1, last=vlen-1;
                        uint32_t q_or =r0p[0]|r1p[0]|r0p[mid]|r1p[mid]|r0p[last]|r1p[last];
                        uint32_t q_and=r0p[0]&r1p[0]&r0p[mid]&r1p[mid]&r0p[last]&r1p[last];
                        if(!q_or){
                            bool all_zero=true;
                            for(int32_t s=0;s<vlen;s++){
                                if((r0p[s]|r1p[s])!=0u){all_zero=false;break;}
                            }
                            if(all_zero){
                                i=chunk_end;
                                u_cur+=(int64_t)n_chunk*duq;
                                continue;
                            }
                        }else if((q_and&0xff000000u)==0xff000000u && opacity==255u){
                            bool all_opq=true;
                            for(int32_t s=0;s<vlen;s++){
                                if(((r0p[s]&r1p[s])&0xff000000u)!=0xff000000u){all_opq=false;break;}
                            }
                            chunk_copy=all_opq;
                        }
                    }
                    int32_t sx=0;
                    for(;sx+2<=vlen;sx+=2){
#if !defined(__aarch64__)
                        if((sx&15)==0){
                            __builtin_prefetch(r0p+sx+16,0,0);
                            __builtin_prefetch(r1p+sx+16,0,0);
                        }
#endif
                        uint16x8_t v=vmlal_u8(vmull_u8(vld1_u8((const uint8_t *)(r0p+sx)),v_ify8),
                                              vld1_u8((const uint8_t *)(r1p+sx)),v_fy8);
                        vst1q_s16(vrow+sx*4,vreinterpretq_s16_u16(v));
                    }
                    if(sx<vlen){
                        uint8x8_t a0=vreinterpret_u8_u32(vdup_n_u32(r0p[sx]));
                        uint8x8_t a1=vreinterpret_u8_u32(vdup_n_u32(r1p[sx]));
                        uint16x8_t v=vmlal_u8(vmull_u8(a0,v_ify8),a1,v_fy8);
                        vst1_s16(vrow+sx*4,vreinterpret_s16_u16(vget_low_u16(v)));
                    }
                    if(chunk_copy){
                        if(is_down)neon_vrow_bilerp_copy_down(dst+i,vrow,n_chunk,u32,du32);
                        else neon_vrow_bilerp_copy_up(dst+i,vrow,n_chunk,u32,du32);
                    }else{
                        if(is_down)neon_vrow_bilerp_over_down(dst+i,vrow,n_chunk,u32,du32,opacity);
                        else neon_vrow_bilerp_over_up(dst+i,vrow,n_chunk,u32,du32,opacity);
                    }
                    i=chunk_end;
                    u_cur+=(int64_t)n_chunk*duq;
                }
                ui=(uint32_t)(u_cur>>24); uf=(uint32_t)(u_cur&0xffffffLL);
            }else if(opaque){
                for(;i<loop_end;i+=4){
                    size_t x0=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
                    size_t x1=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
                    size_t x2=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
                    size_t x3=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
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
                }
            }else{
                for(;i<loop_end;i+=4){
                    size_t x0=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
                    size_t x1=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
                    size_t x2=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
                    size_t x3=ui; uf+=duf; ui+=dui+(uf>>24); uf&=0xffffffu;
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
                }
            }
            uq=((int64_t)ui<<24)|(int64_t)uf;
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
