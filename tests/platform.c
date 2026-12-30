/* Compare the dispatched SIMD kernels with the C11 scalar core in the same
 * translation unit, and verify parallel bands, accel hooks, and regression cases. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/roman.c"

#ifdef ROMAN_SIMD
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
            uint32_t col=j==0?0xff123456u:j==1?0x00abcdefu:j==2?0x80336699u:next_word();
            for(int i=0;i<N;i++){
                if(j==3) m8[i]=0;
                else if(j==4) m8[i]=255;
                else m8[i]=(uint8_t)(next_word()>>24);
                a[i]=b[i]=roman_premultiply(next_word());
                a8[i]=b8[i]=(uint8_t)(next_word()>>24);
                if(j==3) mask[i]=0x00123456u;
                else if(j==4) mask[i]=0xff123456u;
                else mask[i]=next_word();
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
        /* roman_extract_alpha: out-of-place and in-place compaction. */
        uint32_t esrc[N], einp[N];
        uint8_t ea[N], eb[N];
        memset(ea,0x5a,sizeof ea); memset(eb,0x5a,sizeof eb);
        for(int i=0;i<N;i++)esrc[i]=einp[i]=next_word();
        roman_extract_alpha(esrc+1,ea+1,(size_t)n);
        roman_scalar_extract_alpha(esrc+1,eb+1,(size_t)n);
        assert(!memcmp(ea,eb,sizeof ea));
        roman_extract_alpha(einp,(uint8_t *)einp,(size_t)n);
        roman_scalar_extract_alpha(esrc,eb,(size_t)n);
        assert(!memcmp(einp,eb,(size_t)n));
    }
    /* Verify split SIMD box fill matches scalar roman_canvas_fill bit-for-bit. */
    uint32_t ba[48*40],bb[48*40];
    for(unsigned t=0;t<16;t++){
        for(size_t i=0;i<48*40;i++)ba[i]=bb[i]=roman_premultiply(next_word());
        RomanShape box={.bounds={3.25f+(t&3)*0.5f,2.5f+(t&1)*0.25f,44.75f,37.25f},
                        .rx={t<8?0:7.5f,t<8?0:6.0f,t<8?0:5.5f,t<8?0:8.0f},
                        .ry={t<8?0:6.5f,t<8?0:7.0f,t<8?0:5.0f,t<8?0:8.5f}};
        RomanWindow clip={1.5f,1.25f,46.25f,38.75f};
        uint32_t col=t==0?0xff224466u:next_word();
        roman_fill_box((RomanTarget){ba,48,40,48},clip,&box,NULL,col);
        RomanCanvas view=view_of((RomanTarget){bb,48,40,48},clip);
        RomanBox shape=shape_of(&box);
        roman_canvas_fill(&view,&shape,col);
        assert(!memcmp(ba,bb,sizeof ba));
    }
    /* Verify scaled bilinear image draw SIMD vs scalar bit-for-bit (both sw<=255 and sw>255). */
    uint32_t isrc[24*18], ia[64*48], ib[64*48];
    for(size_t i=0;i<24*18;i++)isrc[i]=roman_premultiply((i&3)?(0xff000000u|(next_word()&0xffffffu)):next_word());
    for(int t=0;t<4;t++){
        for(size_t i=0;i<64*48;i++)ia[i]=ib[i]=roman_premultiply(next_word());
        RomanWindow clip={2.0f,1.5f,61.5f,46.0f};
        RomanWindow area=t<2?(RomanWindow){3.25f,2.75f,58.5f,43.25f}
                            :(RomanWindow){3.25f,2.75f,27.25f,20.75f};
        uint8_t opq=(t&1)?173:255;
        roman_draw_image((RomanTarget){ia,64,48,64},clip,(RomanTarget){isrc,24,18,24},area,opq,false);
        RomanCanvas view=view_of((RomanTarget){ib,64,48,64},clip);
        RomanImage im={0};
        roman_image_attach(&im,isrc,24*18,24,18,24);
        roman_canvas_image(&view,&im,area.left,area.top,area.right-area.left,area.bottom-area.top,opq,false);
        assert(!memcmp(ia,ib,sizeof ia));
    }
    static uint32_t wsrc[300*8], wa[160*12], wb[160*12];
    for(size_t i=0;i<300*8;i++)wsrc[i]=roman_premultiply((i&7)?(0xff000000u|(next_word()&0xffffffu)):next_word());
    for(int t=0;t<2;t++){
        for(size_t i=0;i<160*12;i++)wa[i]=wb[i]=roman_premultiply(next_word());
        RomanWindow clip={1.0f,1.0f,158.0f,11.0f};
        RomanWindow area={2.25f,t?1.0f:1.35f,154.5f,t?9.0f:10.65f};
        uint8_t opq=t?255:190;
        roman_draw_image((RomanTarget){wa,160,12,160},clip,(RomanTarget){wsrc,300,8,300},area,opq,false);
        RomanCanvas view=view_of((RomanTarget){wb,160,12,160},clip);
        RomanImage im={0};
        roman_image_attach(&im,wsrc,300*8,300,8,300);
        roman_canvas_image(&view,&im,area.left,area.top,area.right-area.left,area.bottom-area.top,opq,false);
        assert(!memcmp(wa,wb,sizeof wa));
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
    /* Edge-clamped box blur NEON vs scalar. */
    for(unsigned r=0;r<=32;r=r<8?r+1:2*r){
        for(size_t i=0;i<sizeof a;i++)a[i]=b[i]=next_word()>>24;
        assert(roman_filter_clamp(a,tmp,19,27,4,r));
        assert(roman_scalar_filter_clamp(b,tmp,19,27,4,r));
        assert(!memcmp(a,b,sizeof a));
    }
    /* Color matrix NEON vs scalar (opaque + translucent + tail). */
    float mat[20]={
        1.25f,-0.15f,-0.10f,0.0f,0.02f,
       -0.10f, 1.20f,-0.10f,0.0f,0.01f,
       -0.12f,-0.08f, 1.30f,0.0f,-0.01f,
        0.0f,  0.0f,  0.0f, 0.9f, 0.05f
    };
    uint32_t ma[53],mb[53];
    for(int n=1;n<53;n++){
        for(int i=0;i<53;i++)ma[i]=mb[i]=roman_premultiply((i&3)?(0xff000000u|(next_word()&0xffffffu)):next_word());
        roman_matrix(ma,n,mat);
        roman_scalar_matrix(mb,n,mat);
        for(int i=0;i<53;i++){
            for(int s=0;s<32;s+=8){
                int d=(int)((ma[i]>>s)&255u)-(int)((mb[i]>>s)&255u);
                assert(d>=-1 && d<=1);
            }
        }
    }
    /* RGB565 <-> ARGB32 SIMD vs scalar (little-endian + byte-swapped, dither=false & dither=true). */
    uint16_t r5a[53],r5b[53];
    for(int sw=0;sw<2;sw++){
        for(int dith=0;dith<2;dith++){
            for(int n=1;n<53;n++){
                for(int i=0;i<53;i++)ma[i]=next_word();
                roman_argb_to_rgb565(r5a,ma,n,n&3,(n>>1)&3,sw!=0,dith!=0);
                roman_scalar_argb_to_rgb565(r5b,ma,n,n&3,(n>>1)&3,sw!=0,dith!=0);
                assert(!memcmp(r5a,r5b,(size_t)n*sizeof(uint16_t)));
            }
        }
        for(int n=1;n<53;n++){
            for(int i=0;i<53;i++)r5a[i]=(uint16_t)next_word();
            roman_rgb565_to_argb(ma,r5a,n,sw!=0);
            roman_scalar_rgb565_to_argb(mb,r5a,n,sw!=0);
            assert(!memcmp(ma,mb,(size_t)n*4));
        }
    }
    /* RGBA8888 SIMD vs scalar (premul + unpremul on opaque, all-zero, and translucent rows). */
    uint8_t ra8[53*4], rb8[53*4];
    for(int unpre=0;unpre<2;unpre++){
        for(int n=1;n<53;n++){
            for(int i=0;i<53;i++)ma[i]=(n%3==0)?0u:roman_premultiply((i&7)?(0xff000000u|(next_word()&0xffffffu)):next_word());
            roman_argb_to_rgba8888(ra8,ma,n,unpre!=0);
            roman_scalar_argb_to_rgba8888(rb8,ma,n,unpre!=0);
            assert(!memcmp(ra8,rb8,(size_t)n*4));
        }
    }
    /* roman_over_row SIMD vs scalar (opaque, transparent, translucent, opacity<255). */
    uint32_t oa[53], ob[53], os[53];
    for(int n=1;n<53;n++){
        for(int mode=0;mode<4;mode++){
            uint32_t opq=mode==3?173u:255u;
            for(int i=0;i<53;i++){
                oa[i]=ob[i]=roman_premultiply(next_word());
                os[i]=mode==0?(0xff000000u|(next_word()&0xffffffu)):mode==1?0u:roman_premultiply(next_word());
            }
            roman_over_row(oa,os,n,opq);
            roman_scalar_over_row(ob,os,n,opq);
            assert(!memcmp(oa,ob,(size_t)n*4));
        }
    }
    /* roman_tint_row SIMD vs scalar (behind, inverse, integer and subpixel phases). */
    uint8_t tm[(53+2)*3];
    for(size_t i=0;i<sizeof tm;i++)tm[i]=(uint8_t)(next_word()>>24);
    for(int behind=0;behind<2;behind++)for(int inv=0;inv<2;inv++)for(int sub=0;sub<2;sub++){
        uint32_t fx=sub?37u:0u, fy=sub?53u:0u;
        for(int n=1;n<53;n++){
            for(int i=0;i<53;i++)oa[i]=ob[i]=roman_premultiply(next_word());
            uint32_t col=0x9a336699u;
            roman_tint_row(oa,n,tm,55,fx,fy,inv!=0,behind!=0,col);
            roman_scalar_tint_row(ob,n,tm,55,fx,fy,inv!=0,behind!=0,col);
            assert(!memcmp(oa,ob,(size_t)n*4));
        }
    }
    /* roman_sample_strip_ramp SIMD vs scalar (radial fr=0/fr>0/2-circle, linear 3-stop, vertical linear, 2-stop). */
    RomanStop gstops[3]={{0.0f,0xffff5f6du},{0.5f,0x99ffc371u},{1.0f,0xff38bdf8u}};
    RomanStop lstops[2]={{0.0f,0xff112233u},{1.0f,0xffeef4ffu}};
    uint32_t gramp[513];
    for(int kind=0;kind<6;kind++){
        RomanInk ink={0};
        if(kind<3){
            ink.stops=gstops; ink.stop_count=3;
            ink.radial=true;
            ink.a=1.0f/40.0f; ink.d=1.0f/40.0f; ink.e=-0.6f; ink.f=-0.4f;
            if(kind==1){ ink.fr=0.25f; }
            if(kind==2){ ink.fx=0.25f; ink.fy=-0.15f; ink.fr=0.2f; }
            assert(roman_gradient_ramp(&ink,gramp));
        }else if(kind<5){
            ink.stops=gstops; ink.stop_count=3;
            ink.a=kind==3?(1.0f/45.0f):0.0f; ink.c=1.0f/60.0f; ink.e=-0.1f;
            assert(roman_gradient_ramp(&ink,gramp));
        }else{
            ink.stops=lstops; ink.stop_count=2;
            ink.a=1.0f/45.0f; ink.c=1.0f/60.0f; ink.e=-0.1f;
        }
        uint32_t *rmp=kind<5?gramp:NULL;
        for(int n=1;n<53;n++){
            roman_sample_strip_ramp(&ink,rmp,oa,3,7,n);
            roman_scalar_sample_strip_ramp(&ink,rmp,ob,3,7,n);
            for(int i=0;i<n;i++){
                for(int s=0;s<32;s+=8){
                    int d=(int)((oa[i]>>s)&255u)-(int)((ob[i]>>s)&255u);
                    assert(d>=-1 && d<=1);
                }
            }
        }
    }
    /* roman_project_row SIMD vs scalar (3D homography with interior + boundary + outside). */
    uint32_t psrc[32*24];
    for(size_t i=0;i<32*24;i++)psrc[i]=roman_premultiply(next_word());
    double pinv[9]={0.92,0.08,-2.0,-0.06,0.94,-1.5,0.002,-0.001,1.0};
    for(int n=1;n<53;n++){
        roman_project_row(oa,n,psrc,32,24,32,pinv,0,10);
        roman_scalar_project_row(ob,n,psrc,32,24,32,pinv,0,10);
        assert(!memcmp(oa,ob,(size_t)n*4));
    }
#if defined(ROMAN_NEON) && defined(__aarch64__)
    for(int t=0;t<256;t++){
        float dx=(float)(t%33)/32.0f, dy=(float)((t*7)%17)/16.0f;
        uint32_t p0=next_word(), p1=next_word(), p2=next_word(), p3=next_word();
        assert(roman_sample4(p0,p1,p2,p3,dx,dy)==roman_scalar_sample4(p0,p1,p2,p3,dx,dy));
    }
#endif
}
#endif

static bool mock_clear_hit(void *u, RomanTarget d, int x, int y, int w, int h, uint32_t p)
{
    int *hits=(int *)u; (*hits)++;
    for(int j=y;j<y+h;j++)for(int i=x;i<x+w;i++)d.pixels[(size_t)j*d.stride+i]=p;
    return true;
}
static bool mock_clear_miss(void *u, RomanTarget d, int x, int y, int w, int h, uint32_t p)
{
    (void)d;(void)x;(void)y;(void)w;(void)h;(void)p;
    int *hits=(int *)u; (*hits)++;
    return false;
}
static bool mock_blit_hit(void *u, RomanTarget d, int dx, int dy,
                          RomanTarget s, int sx, int sy, int w, int h, uint8_t opq)
{
    int *hits=(int *)u; (*hits)++;
    for(int j=0;j<h;j++)
        roman_blend_row(d.pixels+(size_t)(dy+j)*d.stride+dx,
                        s.pixels+(size_t)(sy+j)*s.stride+sx,w,opq);
    return true;
}
static bool mock_blur_hit(void *u, uint8_t *p, uint8_t *t, size_t w, size_t h, size_t ch, size_t r, bool clamp)
{
    int *hits=(int *)u; (*hits)++;
    return clamp ? roman_filter_clamp(p,t,w,h,ch,r) : roman_filter(p,t,w,h,ch,r,NULL);
}

static void parallel_and_accel(void)
{
    /* Lock-free strip partitioning: multi-band render must equal full-frame render bit-for-bit. */
    int32_t covered=0, prev=0;
    for(int32_t i=0;i<5;i++){
        int32_t s=0,e=0;
        assert(roman_slice_band(37,i,5,&s,&e));
        assert(s==prev && e>s);
        covered+=e-s;
        prev=e;
    }
    assert(covered==37);
    int32_t es=0,ee=0;
    assert(!roman_slice_band(2,3,5,&es,&ee));

    uint32_t full[64*48], bands[64*48];
    memset(full,0,sizeof full);
    memset(bands,0,sizeof bands);
    RomanTarget tf={full,64,48,64}, tb={bands,64,48,64};
    RomanWindow clip={3.25f,2.5f,60.75f,45.5f};
    RomanShape box={.bounds={6.0f,5.0f,58.0f,42.0f},.rx={10,10,10,10},.ry={10,10,10,10}};
    roman_fill_box(tf,clip,&box,NULL,0xcc336699u);
    for(int32_t w=0;w<7;w++){
        RomanWindow band;
        if(roman_slice_clip(clip,w,7,&band))
            roman_fill_box(tb,band,&box,NULL,0xcc336699u);
    }
    assert(!memcmp(full,bands,sizeof full));

    /* Hardware delegate hooks: hit and fallback paths. */
    int hits=0;
    RomanAccelOps ops={.user=&hits,.clear_rect=mock_clear_hit,.blit_over=mock_blit_hit,.box_blur=mock_blur_hit};
    roman_clear_rect_ex(tf,0,0,64,48,0xff112233u,&ops);
    assert(hits==1 && full[0]==0xff112233u);
    ops.clear_rect=mock_clear_miss;
    roman_clear_rect_ex(tf,0,0,64,48,0xff445566u,&ops);
    assert(hits==2 && full[0]==0xff445566u);
    /* Verify clear_rect across unaligned sub-rects, uniform-byte and arbitrary colors. */
    uint32_t clear_colors[5]={0x00000000u,0xffffffffu,0x80808080u,0xff112233u,0x7f445566u};
    for(int ci=0;ci<5;ci++){
        uint32_t c=clear_colors[ci], pre=roman_premultiply(c);
        int rx=1+(ci%5), ry=2+(ci%3), rw=27+ci*3, rh=11+ci*2;
        memset(full,0xaa,sizeof full);
        memset(bands,0xaa,sizeof bands);
        roman_clear_rect(tf,rx,ry,rw,rh,c);
        for(int j=ry;j<ry+rh;j++)for(int i=rx;i<rx+rw;i++)bands[(size_t)j*64+i]=pre;
        assert(!memcmp(full,bands,sizeof full));
        roman_clear_rect(tf,0,0,64,48,c);
        for(size_t i=0;i<64*48;i++)bands[i]=pre;
        assert(!memcmp(full,bands,sizeof full));
    }
    uint32_t tile[16*16];
    for(int i=0;i<256;i++)tile[i]=0x80224466u;
    roman_draw_image_ex(tf,(RomanWindow){0,0,64,48},(RomanTarget){tile,16,16,16},
                        (RomanWindow){8,8,24,24},255,false,&ops);
    assert(hits==3);
    uint8_t img[16*16*4], scratch[16*16*4];
    memset(img,0x77,sizeof img);
    assert(roman_filter_ex(img,scratch,16,16,4,2,NULL,true,&ops));
    assert(hits==4 && img[0]==0x77);

    /* Box difference (A \ B): contained hole matches roman_fill_box, disjoint hole matches solid fill,
     * and offset circular crescent matches band-sliced render and leaves covered bottom untouched. */
    uint32_t d1[64*48], d2[64*48];
    for(int i=0;i<64*48;i++)d1[i]=d2[i]=0xff102030u+(uint32_t)(i&31);
    RomanShape outer={.bounds={6.0f,4.0f,46.0f,44.0f},.rx={20,20,20,20},.ry={20,20,20,20}};
    RomanShape inner_in={.bounds={10.0f,8.0f,42.0f,40.0f},.rx={16,16,16,16},.ry={16,16,16,16}};
    RomanShape inner_off={.bounds={6.0f,5.0f,46.0f,45.0f},.rx={20,20,20,20},.ry={20,20,20,20}};
    RomanShape inner_out={.bounds={50.0f,50.0f,60.0f,60.0f}};
    RomanTarget td1={d1,64,48,64}, td2={d2,64,48,64};
    RomanWindow full_w={0,0,64,48};
    roman_fill_box(td1,full_w,&outer,&inner_in,0x99cc8844u);
    roman_fill_box_diff(td2,full_w,&outer,&inner_in,0x99cc8844u);
    assert(!memcmp(d1,d2,sizeof d1));
    memset(d1,0,sizeof d1); memset(d2,0,sizeof d2);
    roman_fill_box(td1,full_w,&outer,NULL,0x88557799u);
    roman_fill_box_diff(td2,full_w,&outer,&inner_out,0x88557799u);
    assert(!memcmp(d1,d2,sizeof d1));
    memset(d1,0,sizeof d1); memset(d2,0,sizeof d2);
    roman_fill_box_diff(td1,full_w,&outer,&inner_off,0xaaeeddccu);
    for(int32_t w=0;w<6;w++){
        RomanWindow band;
        if(roman_slice_clip(full_w,w,6,&band))
            roman_fill_box_diff(td2,band,&outer,&inner_off,0xaaeeddccu);
    }
    assert(!memcmp(d1,d2,sizeof d1));
    assert(d1[4*64+26]!=0u);   /* top crescent painted */
    assert(d1[43*64+26]==0u);  /* covered bottom untouched */

    /* Concentric radial gradient: dst_empty=true must match dst_empty=false bit-for-bit on zero target. */
    uint32_t r1[96*80], r2[96*80];
    memset(r1,0,sizeof r1); memset(r2,0,sizeof r2);
    unsigned char pmem[1024];
    RomanPath *gp=roman_path_begin(pmem,0,3);
    assert(gp && roman_use_stops(gp,3));
    roman_stop(gp,0,0.0f,0xc0ffcc88u);
    roman_stop(gp,1,0.5f,0x60cc6622u);
    roman_stop(gp,2,1.0f,0x00000000u);
    RomanShape gbox={.bounds={0,0,96,80}};
    RomanBrush br={.a=1.0f/48.0f,.d=1.0f/40.0f,.e=-1.0f,.f=-1.0f,.radial=true,.fr=0.18f};
    roman_gradient_box((RomanTarget){r1,96,80,96},(RomanWindow){0,0,96,80},&gbox,gp,0,0,br);
    br.dst_empty=true;
    roman_gradient_box((RomanTarget){r2,96,80,96},(RomanWindow){0,0,96,80},&gbox,gp,0,0,br);
    assert(!memcmp(r1,r2,sizeof r1));
    memset(r1,0,sizeof r1); memset(r2,0,sizeof r2);
    br.fr=0.0f; br.dst_empty=false;
    roman_gradient_box((RomanTarget){r1,96,80,96},(RomanWindow){0,0,96,80},&gbox,gp,0,0,br);
    br.dst_empty=true;
    roman_gradient_box((RomanTarget){r2,96,80,96},(RomanWindow){0,0,96,80},&gbox,gp,0,0,br);
    assert(!memcmp(r1,r2,sizeof r1));

    /* Radial gradient band-slicing parity (2 and 4 bands, wide [0,1] and tight [0.08,0.13] stops). */
    float stop_pairs[2][2]={{0.0f,1.0f},{0.08f,0.13f}};
    for(int sp=0;sp<2;sp++){
        memset(r1,0,sizeof r1); memset(r2,0,sizeof r2);
        RomanPath *rp=roman_path_begin(pmem,0,2);
        assert(rp && roman_use_stops(rp,2));
        roman_stop(rp,0,stop_pairs[sp][0],0xff000000u);
        roman_stop(rp,1,stop_pairs[sp][1],0xffffffffu);
        RomanBrush rbr={.radial=true,.a=2.0f/96.0f,.d=2.0f/80.0f,.e=-1.0f,.f=-1.0f};
        roman_gradient_box((RomanTarget){r1,96,80,96},(RomanWindow){0,0,96,80},&gbox,rp,0,0,rbr);
        for(int w=0;w<4;w++){
            RomanWindow band;
            if(roman_slice_clip((RomanWindow){0,0,96,80},w,4,&band))
                roman_gradient_box((RomanTarget){r2,96,80,96},band,&gbox,rp,0,0,rbr);
        }
        assert(!memcmp(r1,r2,sizeof r1));
    }

    /* Stroke expansion winding parity under polyline reversal (MITER, ROUND, BEVEL). */
    static unsigned char smem1[8192], smem2[8192];
    for(uint8_t join=0;join<3;join++){
        uint32_t j0[32*32]={0}, j1[32*32]={0};
        for(int rev=0;rev<2;rev++){
            RomanPath *p=roman_path_begin(smem1,128,0);
            RomanPath *e=roman_path_begin(smem2,128,0);
            if(!rev){roman_move(p,6,16);roman_line(p,16,16);roman_line(p,16,26);}
            else{roman_move(p,16,26);roman_line(p,16,16);roman_line(p,6,16);}
            roman_move(p,10,14);roman_line(p,24,14);
            assert(roman_finish(p)!=SIZE_MAX);
            assert(roman_stroke_expand(e,p,6.0f,ROMAN_CAP_BUTT,join,4.0f,NULL)<=128);
            roman_draw_path((RomanTarget){rev?j1:j0,32,32,32},(RomanWindow){0,0,32,32},e,0,0,
                            (RomanBrush){.color=0xffffffffu},false,0.0f,false);
        }
        assert(!memcmp(j0,j1,sizeof j0));
        assert(j0[14*32+16]==0xffffffffu);
    }

    /* Closed dashed rectangle preserves seam corner join on expansion. */
    {
        uint32_t c0[32*32]={0}, c1[32*32]={0};
        static unsigned char dmem[8192];
        RomanPath *p=roman_path_begin(smem1,32,0);
        RomanPath *q=roman_path_begin(dmem,32,0);
        RomanPath *e=roman_path_begin(smem2,128,0);
        roman_move(p,8,8);roman_line(p,24,8);roman_line(p,24,24);roman_line(p,8,24);roman_close(p);
        assert(roman_finish(p)!=SIZE_MAX);
        assert(roman_stroke_expand(e,p,6.0f,ROMAN_CAP_BUTT,ROMAN_JOIN_MITER,4.0f,NULL)<=128);
        roman_draw_path((RomanTarget){c0,32,32,32},(RomanWindow){0,0,32,32},e,0,0,
                        (RomanBrush){.color=0xffffffffu},false,0.0f,false);
        double pat[2]={100.0,10.0};
        assert(roman_dash(q,p,pat,2,0.0,1.0)<=32);
        e=roman_path_begin(smem2,128,0);
        assert(roman_stroke_expand(e,q,6.0f,ROMAN_CAP_BUTT,ROMAN_JOIN_MITER,4.0f,NULL)<=128);
        roman_draw_path((RomanTarget){c1,32,32,32},(RomanWindow){0,0,32,32},e,0,0,
                        (RomanBrush){.color=0xffffffffu},false,0.0f,false);
        assert(!memcmp(c0,c1,sizeof c0));
    }

    /* Nested boolean clip: >128 crossings (65 bars), 16-level nesting, and >31 fail-closed. */
    {
        static uint32_t bbuf[256*8];
        static unsigned char bmem[16384];
        memset(bbuf,0,sizeof bbuf);
        RomanPath *p=roman_path_begin(bmem,300,0);
        roman_clip_begin(p,false);
        roman_operand(p,false,false);
        for(int i=0;i<65;i++){
            float x=(float)(3*i+1);
            roman_move(p,x,0);roman_line(p,x+1,0);roman_line(p,x+1,8);roman_line(p,x,8);roman_close(p);
        }
        roman_clip_end(p);
        assert(roman_finish(p)!=SIZE_MAX);
        roman_draw_path((RomanTarget){bbuf,256,8,256},(RomanWindow){0,0,256,8},p,0,0,
                        (RomanBrush){.color=0xffffffffu},false,0.0f,false);
        int painted=0;
        for(int i=0;i<256*8;i++)painted+=bbuf[i]!=0;
        assert(painted==65*8);

        memset(bbuf,0,sizeof bbuf);
        p=roman_path_begin(bmem,128,0);
        for(int i=0;i<16;i++)roman_clip_begin(p,i==15);
        roman_operand(p,false,false);
        roman_move(p,0,0);roman_line(p,20,0);roman_line(p,20,8);roman_line(p,0,8);roman_close(p);
        roman_operand(p,false,false);
        roman_move(p,12,0);roman_line(p,32,0);roman_line(p,32,8);roman_line(p,12,8);roman_close(p);
        for(int i=0;i<16;i++)roman_clip_end(p);
        assert(roman_finish(p)!=SIZE_MAX);
        roman_draw_path((RomanTarget){bbuf,32,8,32},(RomanWindow){0,0,32,8},p,0,0,
                        (RomanBrush){.color=0xffffffffu},false,0.0f,false);
        painted=0;
        for(int i=0;i<32*8;i++)painted+=bbuf[i]!=0;
        assert(painted==64);

        p=roman_path_begin(bmem,128,0);
        for(int i=0;i<32;i++)roman_clip_begin(p,false);
        assert(roman_finish(p)==SIZE_MAX);
    }

    /* Area downsampling 32x32 checkerboard -> 1x1 must average to exact gray for both parities. */
    {
        uint32_t chk[32*32], res=0;
        for(int fl=0;fl<2;fl++){
            for(int y=0;y<32;y++)for(int x=0;x<32;x++)
                chk[y*32+x]=((x+y+fl)&1)?0xff000000u:0xffffffffu;
            res=0;
            roman_draw_image_area((RomanTarget){&res,1,1,1},(RomanWindow){0,0,1,1},
                                  (RomanTarget){chk,32,32,32},(RomanWindow){0,0,1,1},255);
            assert(res==0xff808080u);
        }
    }

    /* Nearest-neighbor scaling phase must not flip on fractional clip. */
    {
        uint32_t s2[4]={0xffffffffu,0xff000000u,0xff000000u,0xffffffffu};
        uint32_t full5[25]={0}, half5[25]={0};
        roman_draw_image((RomanTarget){full5,5,5,5},(RomanWindow){0,0,5,5},
                         (RomanTarget){s2,2,2,2},(RomanWindow){0,0,5,5},255,true);
        roman_draw_image((RomanTarget){half5,5,5,5},(RomanWindow){0,0.5f,5,5},
                         (RomanTarget){s2,2,2,2},(RomanWindow){0,0,5,5},255,true);
        assert(full5[2]==0xff000000u);
        assert(half5[2]==0x80000000u);
    }

    /* Unified roman_draw_line matches roman_draw_path bit-for-bit on fractional clips. */
    {
        RomanVertex v[8];
        for(int i=0;i<8;i++){v[i].x=2.25f+59.5f*i/7.0f;v[i].y=2.25f+43.5f*(i&1);}
        RomanWindow fclip={2.1875f,2.3125f,61.8125f,45.6875f};
        memset(d1,0,sizeof d1); memset(d2,0,sizeof d2);
        roman_draw_line(td1,fclip,v,8,0,0,2.5f,0xee2a83ffu);
        RomanPath *lp=roman_path_begin(smem1,8,0);
        roman_move(lp,v[0].x,v[0].y);
        for(int i=1;i<8;i++)roman_line(lp,v[i].x,v[i].y);
        assert(roman_finish(lp)<=8);
        roman_draw_path(td2,fclip,lp,0,0,(RomanBrush){.color=0xee2a83ffu},false,2.5f,false);
        assert(!memcmp(d1,d2,sizeof d1));
    }

    /* Precomputed RomanGradientCache matches uncached full-frame & 4-band sliced box and path draws. */
    {
        RomanGradientCache cache;
        for(int sp=0;sp<2;sp++){
            memset(r1,0,sizeof r1); memset(r2,0,sizeof r2);
            RomanPath *rp=roman_path_begin(pmem,16,3);
            assert(rp && roman_use_stops(rp,3));
            roman_move(rp,4,4);roman_line(rp,92,4);roman_line(rp,92,76);roman_line(rp,4,76);roman_close(rp);
            assert(roman_finish(rp)!=SIZE_MAX);
            roman_stop(rp,0,sp?0.08f:0.0f,0xc0ffcc88u);
            roman_stop(rp,1,sp?0.13f:0.5f,0x8038bdf8u);
            roman_stop(rp,2,1.0f,0x00000000u);
            RomanBrush rbr={.radial=(sp==0),.conic=(sp==1),.a=2.0f/96.0f,.d=2.0f/80.0f,.e=-1.0f,.f=-1.0f,
                            .fx=0.0f,.fy=sp?6.2831853f:0.0f};
            assert(roman_gradient_prepare(&cache,rp,rbr));
            roman_gradient_box((RomanTarget){r1,96,80,96},(RomanWindow){0,0,96,80},&gbox,rp,0,0,rbr);
            for(int w=0;w<4;w++){
                RomanWindow band;
                if(roman_slice_clip((RomanWindow){0,0,96,80},w,4,&band))
                    roman_gradient_box_cached((RomanTarget){r2,96,80,96},band,&gbox,rp,0,0,rbr,&cache);
            }
            assert(!memcmp(r1,r2,sizeof r1));

            memset(r1,0,sizeof r1); memset(r2,0,sizeof r2);
            roman_draw_path((RomanTarget){r1,96,80,96},(RomanWindow){0,0,96,80},rp,0,0,rbr,false,0.0f,false);
            for(int w=0;w<4;w++){
                RomanWindow band;
                if(roman_slice_clip((RomanWindow){0,0,96,80},w,4,&band))
                    roman_draw_path_cached((RomanTarget){r2,96,80,96},band,rp,0,0,rbr,false,0.0f,false,&cache);
            }
            assert(!memcmp(r1,r2,sizeof r1));
        }
    }

    /* Diagonal 2-stop linear gradient (opaque and translucent): fused ramp fast path vs exact oracle,
     * band-slicing parity, and dst_empty parity. */
    {
        uint32_t colors[2][2]={{0xffff5f6du,0xff38bdf8u},{0xffff5f6du,0x5a38bdf8u}};
        for(int tc=0;tc<2;tc++){
            uint32_t bg=tc?0xff1a2230u:0u;
            for(int i=0;i<96*80;i++)r1[i]=r2[i]=bg;
            RomanPath *lp=roman_path_begin(pmem,0,2);
            assert(lp && roman_use_stops(lp,2));
            roman_stop(lp,0,0.0f,colors[tc][0]);
            roman_stop(lp,1,1.0f,colors[tc][1]);
            RomanBrush lbr={.a=1.0f/96.0f,.c=1.0f/80.0f,.e=-0.25f};
            roman_gradient_box((RomanTarget){r1,96,80,96},(RomanWindow){0,0,96,80},&gbox,lp,0,0,lbr);
            for(int w=0;w<4;w++){
                RomanWindow band;
                if(roman_slice_clip((RomanWindow){0,0,96,80},w,4,&band))
                    roman_gradient_box((RomanTarget){r2,96,80,96},band,&gbox,lp,0,0,lbr);
            }
            assert(!memcmp(r1,r2,sizeof r1));
            RomanStop ref_stops[2]={{0.0f,colors[tc][0]},{1.0f,colors[tc][1]}};
            RomanInk ref_ink={.stops=ref_stops,.stop_count=2,.a=lbr.a,.c=lbr.c,.e=lbr.e};
            for(int y=0;y<80;y++){
                for(int x=0;x<96;x++){
                    uint32_t s=roman_ink_sample(&ref_ink,(float)x+0.5f,(float)y+0.5f);
                    uint32_t exp=bg;
                    roman_over_row(&exp,&s,1,255u);
                    uint32_t got=r1[y*96+x];
                    for(int sh=0;sh<32;sh+=8){
                        int d=(int)((got>>sh)&255u)-(int)((exp>>sh)&255u);
                        assert(d>=-1 && d<=1);
                    }
                }
            }
            if(!tc){
                memset(r2,0,sizeof r2);
                lbr.dst_empty=true;
                roman_gradient_box((RomanTarget){r2,96,80,96},(RomanWindow){0,0,96,80},&gbox,lp,0,0,lbr);
                assert(!memcmp(r1,r2,sizeof r1));
            }
        }
    }
}

int main(void)
{
    parallel_and_accel();
#ifdef ROMAN_NEON
    rows();
    filters();
    puts("PASS NEON vs C11 scalar: 28 operators, alpha, tails, scaled blit, Q16/box/clamp/matrix/RGB565");
#elif defined(ROMAN_SSE2)
    rows();
    filters();
    puts("PASS SSE2 vs C11 scalar: 28 operators, alpha, tails, scaled blit, Q16/box/clamp/matrix/RGB565");
#else
    puts("PASS scalar: parallel bands and accel hooks (SIMD skipped on scalar target)");
#endif
}
