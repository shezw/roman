/* ARM Advanced SIMD. Four associated channels, exact round(x / 255).
 * Never read padding. A remaining partial vector goes to the CX kernel. */
#include <arm_neon.h>

static inline uint8x8_t div255(uint16x8_t n)
{
    uint16x8_t t=vaddq_u16(n,vdupq_n_u16(128));
    return vshrn_n_u16(vaddq_u16(t,vshrq_n_u16(t,8)),8);
}
static inline uint8x8_t scaled(uint8x8_t v,uint8x8_t a)
{
    return div255(vmull_u8(v,a));
}
static int blend8(uint32_t *dst,const uint32_t *src,const uint32_t *mask,int n,uint32_t op,uint8_t opacity)
{
    if(op>ROMAN_LIGHTEN && op!=ROMAN_HARD_LIGHT && op!=ROMAN_DIFFERENCE && op!=ROMAN_EXCLUSION)return 0;
    const uint8x8_t one=vdup_n_u8(255),zero=vdup_n_u8(0);
    int x=0;
    for(;x<=n-8;x+=8){
        uint8x8x4_t s=vld4_u8((const uint8_t *)(src+x));
        uint8x8x4_t d=vld4_u8((const uint8_t *)(dst+x));
        if(mask || opacity!=255){
            // Group alpha rounds once with the coverage before scaling the source.
            uint8x8_t a=vdup_n_u8(opacity);
            if(mask){
                uint8x8_t coverage=vld4_u8((const uint8_t *)(mask+x)).val[3];
                a=opacity==255?coverage:scaled(coverage,a);
            }
            for(int k=0;k<4;k++)s.val[k]=scaled(s.val[k],a);
        }
        uint8x8_t sa=s.val[3],da=d.val[3],fs=one,fd=zero;
        if(op==ROMAN_OVER){
            for(int k=0;k<4;k++)s.val[k]=vadd_u8(s.val[k],scaled(d.val[k],vmvn_u8(sa)));
        }else if(op==ROMAN_ADD){
            for(int k=0;k<4;k++)s.val[k]=vqadd_u8(s.val[k],d.val[k]);
        }else if(op==ROMAN_SCREEN){
            for(int k=0;k<4;k++)s.val[k]=vadd_u8(s.val[k],scaled(d.val[k],vmvn_u8(s.val[k])));
        }else if(op>=ROMAN_MULTIPLY){
            for(int k=0;k<3;k++){
                uint8x8_t a=s.val[k],b=d.val[k];
                uint16x8_t pair=vmull_u8(a,b),ad=vmull_u8(a,da),bs=vmull_u8(b,sa);
                uint16x8_t value=pair;
                if(op==ROMAN_DARKEN)value=vminq_u16(ad,bs);
                if(op==ROMAN_LIGHTEN)value=vmaxq_u16(ad,bs);
                if(op==ROMAN_DIFFERENCE)value=vabdq_u16(ad,bs);
                if(op==ROMAN_EXCLUSION)value=vaddq_u16(vsubq_u16(ad,pair),vsubq_u16(bs,pair));
                if(op==ROMAN_OVERLAY || op==ROMAN_HARD_LIGHT){
                    uint8x8_t ia=vsub_u8(sa,a),ib=vsub_u8(da,b);
                    uint16x8_t high=vsubq_u16(vmull_u8(sa,da),vshlq_n_u16(vmull_u8(ia,ib),1));
                    uint8x8_t low=op==ROMAN_OVERLAY?vcle_u8(b,ib):vcle_u8(a,ia);
                    value=vbslq_u16(vtstq_u16(vmovl_u8(low),vdupq_n_u16(255)),vshlq_n_u16(pair,1),high);
                }
                s.val[k]=div255(vmlal_u8(vmlal_u8(value,a,vmvn_u8(da)),b,vmvn_u8(sa)));
            }
            s.val[3]=vadd_u8(sa,scaled(da,vmvn_u8(sa)));
        }else{
            if(op==ROMAN_CLEAR)fs=zero;
            if(op==ROMAN_DST){fs=zero;fd=one;}
            if(op==ROMAN_DST_OVER){fs=vmvn_u8(da);fd=one;}
            if(op==ROMAN_IN)fs=da;
            if(op==ROMAN_DST_IN){fs=zero;fd=sa;}
            if(op==ROMAN_OUT)fs=vmvn_u8(da);
            if(op==ROMAN_DST_OUT){fs=zero;fd=vmvn_u8(sa);}
            if(op==ROMAN_ATOP){fs=da;fd=vmvn_u8(sa);}
            if(op==ROMAN_DST_ATOP){fs=vmvn_u8(da);fd=sa;}
            if(op==ROMAN_XOR){fs=vmvn_u8(da);fd=vmvn_u8(sa);}
            for(int k=0;k<4;k++)s.val[k]=div255(vmlal_u8(vmull_u8(s.val[k],fs),d.val[k],fd));
        }
        vst4_u8((uint8_t *)(dst+x),s);
    }
    return x;
}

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
            uint64x2_t lo=vmull_n_u32(vget_low_u32(sum),inv),hi=vmull_high_n_u32(sum,inv);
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
}
