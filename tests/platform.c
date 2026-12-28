/* Compare the dispatched kernels with the generated scalar code in the same
 * translation unit. Compile only for tests, with roman-generated.inc on -I. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../c/roman.c"

#ifdef ROMAN_NEON
static uint32_t seed=46327;
static uint32_t next_word(void)
{
    seed=1664525u*seed+1013904223u;
    return seed;
}
static void rows(void)
{
    enum { N=53 };
    uint32_t src[N],mask[N],a[N],b[N];
    for(int n=1;n<N-1;n++)for(unsigned op=0;op<=ROMAN_LUMINOSITY;op++){
        for(unsigned j=0;j<16;j++){
            unsigned opacity=j<2?255*j:next_word()>>24;
            for(int i=0;i<N;i++){
                src[i]=roman_premultiply(next_word());
                mask[i]=next_word();
                a[i]=b[i]=roman_premultiply(next_word());
            }
            roman_layer_row(a+1,src+1,NULL,n,opacity,op);
            roman_scalar_layer_row(b+1,src+1,NULL,n,opacity,op);
            assert(!memcmp(a,b,sizeof a));
            roman_layer_row(a+1,src+1,mask+1,n,opacity,op);
            roman_scalar_layer_row(b+1,src+1,mask+1,n,opacity,op);
            assert(!memcmp(a,b,sizeof a));
            roman_composite_row(a+1,src+1,NULL,n,op,0,n,0,1,false);
            roman_scalar_composite_row(b+1,src+1,NULL,n,op,0,n,0,1,false);
            assert(!memcmp(a,b,sizeof a));
            if(op==ROMAN_SRC){
                roman_composite_row(a+1,src+1,mask+1,n,op,0,n,0,1,false);
                roman_scalar_composite_row(b+1,src+1,mask+1,n,op,0,n,0,1,false);
                assert(!memcmp(a,b,sizeof a));
            }
            if(n>=12 && (op==ROMAN_OVER || op==ROMAN_IN || op==ROMAN_SRC || op==ROMAN_ADD)){
                roman_composite_row(a+1,src+1,NULL,n,op,1.25f,n-1.75f,0,1,false);
                roman_scalar_composite_row(b+1,src+1,NULL,n,op,1.25f,n-1.75f,0,1,false);
                assert(!memcmp(a,b,sizeof a));
            }
        }
    }
    uint8_t m8[N],a8[N],b8[N];
    for(int n=1;n<N-1;n++){
        for(unsigned j=0;j<16;j++){
            uint32_t col=j==0?0xff123456u:j==1?0x00abcdefu:next_word();
            for(int i=0;i<N;i++){
                m8[i]=(uint8_t)(next_word()>>24);
                a[i]=b[i]=roman_premultiply(next_word());
                a8[i]=b8[i]=(uint8_t)(next_word()>>24);
                mask[i]=next_word();
            }
            roman_ink_row(a+1,NULL,m8+1,n,col);
            roman_scalar_ink_row(b+1,NULL,m8+1,n,col);
            assert(!memcmp(a,b,sizeof a));
            roman_ink_row(NULL,a8+1,m8+1,n,col);
            roman_scalar_ink_row(NULL,b8+1,m8+1,n,col);
            assert(!memcmp(a8,b8,sizeof a8));
            roman_mask_row(a+1,mask+1,n);
            roman_scalar_mask_row(b+1,mask+1,n);
            assert(!memcmp(a,b,sizeof a));
            int samples=j<2?256:((next_word()&255)+1);
            uint32_t pre=roman_premultiply(col);
            roman_span(a,1,1+n,pre,samples);
            roman_scalar_span(b,1,1+n,pre,samples);
            assert(!memcmp(a,b,sizeof a));
        }
    }
    /* Verify split NEON box fill matches scalar Cx_Roman__fill bit-for-bit. */
    uint32_t ba[48*40],bb[48*40];
    for(unsigned t=0;t<16;t++){
        for(size_t i=0;i<48*40;i++)ba[i]=bb[i]=roman_premultiply(next_word());
        RomanShape box={.bounds={3.25f+(t&3)*0.5f,2.5f+(t&1)*0.25f,44.75f,37.25f},
                        .rx={t<8?0:7.5f,t<8?0:6.0f,t<8?0:5.5f,t<8?0:8.0f},
                        .ry={t<8?0:6.5f,t<8?0:7.0f,t<8?0:5.0f,t<8?0:8.5f}};
        RomanWindow clip={1.5f,1.25f,46.25f,38.75f};
        uint32_t col=t==0?0xff224466u:next_word();
        roman_fill_box((RomanTarget){ba,48,40,48},clip,&box,NULL,col);
        Cx_Roman view=view_of((RomanTarget){bb,48,40,48},clip);
        Cx_RomanBox shape=shape_of(&box);
        Cx_Roman__fill(&view,&shape,col);
        assert(!memcmp(ba,bb,sizeof ba));
    }
}
static void filters(void)
{
    uint8_t a[19*27*4],b[sizeof a],tmp[sizeof a];
    uint32_t weights[2049]={0};
    for(unsigned r=0;r<=1024;r=r<8?r+1:2*r){
        weights[r]=32768;
        weights[r*2]+=16384;
        weights[0]+=16384;
        for(int pass=0;pass<2;pass++){
            for(size_t i=0;i<sizeof a;i++)a[i]=b[i]=next_word()>>24;
            uint32_t *kernel=pass?weights:NULL;
            assert(roman_filter(a,tmp,19,27,4,r,kernel));
            assert(roman_scalar_filter(b,tmp,19,27,4,r,kernel));
            assert(!memcmp(a,b,sizeof a));
        }
        memset(weights,0,sizeof weights);
    }
    assert(!roman_filter(a,tmp,19,27,4,2,weights));
#ifdef __aarch64__
    for(int t=0;t<256;t++){
        float dx=(float)(t%33)/32.0f, dy=(float)((t*7)%17)/16.0f;
        uint32_t p0=next_word(), p1=next_word(), p2=next_word(), p3=next_word();
        assert(roman_sample4(p0,p1,p2,p3,dx,dy)==roman_scalar_sample4(p0,p1,p2,p3,dx,dy));
    }
#endif
}
#endif
int main(void)
{
#ifdef ROMAN_NEON
    rows();
    filters();
    puts("PASS NEON vs CX scalar: 28 operators, alpha, tails and Q16/box filters");
#else
    puts("NEON comparisons skipped on scalar target");
#endif
}
