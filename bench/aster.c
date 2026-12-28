// Shared Aster workload. Output is checked outside the timed region.
#include "gfx_internal.h"
#include "native_pixels.h"
#include "test_memory.h"
#include "canvas/pattern.h"
#include "image/bitmap_internal.h"
#include <time.h>
#include <math.h>

#ifdef OLD_PIXMAN
#define aster_pixels_pattern aster_pixman_pattern
#endif
AsterStatus aster_pixels_pattern(Aster *,const CanvasPattern *,CanvasMatrix,uint8_t,bool,AsterDrawTarget,uint32_t,uint32_t);

enum { W=192,H=112,N=W*H };
#ifdef ESP_PLATFORM
#define FRAME_RAM EXT_RAM_BSS_ATTR
#else
#define FRAME_RAM
#endif
static FRAME_RAM uint32_t src[N],dest[N],initial[N],mask[N],work[N];
static FRAME_RAM uint8_t ink[(W+4)*(H+1)];
static AsterGraphics *g;
static Aster *owner;
static AsterBitmap bitmap;
static AsterColor color={212,82,36,189};
static AsterDrawTarget target={dest,W,H,W};
static TestMemory mem;
static size_t peak;
static void *tracked(void *ctx,size_t n){
    void *p=test_allocate(ctx,n);
    if(mem.bytes>peak)peak=mem.bytes;
    return p;
}
static double now(void){
#ifdef ESP_PLATFORM
    return (double)esp_timer_get_time();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return ts.tv_sec*1e6+ts.tv_nsec*1e-3;
#endif
}
static AsterPath *roundbox(void){
    AsterPath *p;
    OK(aster_path_create(g,&p));
    OK(aster_path_round_rect(p,16,16,160,80,16));
    return p;
}
static AsterDrawNode *draw(AsterDrawNode *parent,AsterPath *path,AsterPathStyle style){
    AsterDrawNode *n;
    OK(aster_draw_path(g,path,&style,&n));
    OK(aster_draw_append(parent,n));
    return n;
}
static AsterDrawNode *image_node(AsterDrawNode *parent,AsterImage *img,float x,float y){
    AsterDrawNode *n;
    OK(aster_draw_image(g,img,&n));
    OK(aster_draw_transform(n,(AsterTransform){1,0,0,1,x,y}));
    OK(aster_draw_append(parent,n));
    return n;
}
enum { MASKED=13, CLIPPED, GLYPH, GLYPH8, EXTRACT, TINT, SHADOW, GAUSS8, GAUSS, BOX,
       REPEAT, FINITE, GLYPH_ROW, BILINEAR, RECT, ROUND, BORDER, PHOTO, CARD, GROUP, GRADIENT, PERSPECTIVE, BACKDROP, HORIZONTAL, PHOTO_BORDER, SHADOW_PHOTO, MIX, END=MIX+16 };
static const char *names[]={"over","in","out","atop","dst_over","dst_in","dst_out","dst_atop",
    "add","copy","xor","multiply","screen","masked_copy","clip_in","glyph","glyph_a8",
    "extract","tint","shadow_bilinear","gaussian_a8","gaussian_argb","box_argb","repeat","finite","glyph_row","bilinear",
    "rect","round","round_border","round_photo","shadow_card","group","gradient","perspective","backdrop",
    "round_gradient_x","round_photo_border","shadow_photo","blend_multiply","blend_screen","blend_overlay","blend_darken",
    "blend_lighten","blend_add","blend_color_dodge","blend_color_burn","blend_hard_light","blend_soft_light",
    "blend_difference","blend_exclusion","blend_hue","blend_saturation","blend_color","blend_luminosity"};
static void build(int kind){
    aster_graphics_reset(g);
    AsterDrawNode *root=aster_graphics_root(g);
    AsterPathStyle fill={.fill={.kind=ASTER_BRUSH_SOLID,.color=color}};
    if(kind==GROUP || kind==PERSPECTIVE){
        AsterDrawNode *group;OK(aster_draw_group(g,&group));OK(aster_draw_append(root,group));root=group;
        if(kind==GROUP)OK(aster_draw_opacity(group,152));
        else{
            double h[]={1,.09,1,-.05,1,8,.0007,.00025,1};
            OK(aster_draw_perspective(root,h,(AsterRect){0,0,W,H}));
        }
    }
    if(kind==CARD || kind==SHADOW_PHOTO){
        AsterImage *shadow;float x,y;
        OK(aster_image_round_rect_shadow(g,160,80,16,6,0,(AsterColor){12,29,65,125},&shadow,&x,&y));
        image_node(root,shadow,16+x,19+y);
    }
    if(kind>=MIX){
        AsterDrawNode *layer;OK(aster_draw_group(g,&layer));OK(aster_draw_append(root,layer));
        int index=kind-MIX;
        OK(aster_draw_blend_mode(layer,(AsterBlendMode)(index+1+(index>=6))));
        AsterImage *img;OK(aster_image_create(g,W,H,&img));OK(aster_image_update(img,src,W));
        image_node(layer,img,0,0);
        return;
    }
    if(kind==PHOTO || kind==PHOTO_BORDER || kind==SHADOW_PHOTO || kind==BACKDROP){
        AsterImage *img;OK(aster_image_create(g,W,H,&img));OK(aster_image_update(img,src,W));
        AsterDrawNode *n=image_node(root,img,0,0);
        if(kind!=BACKDROP){
            AsterPath *clip=roundbox();
            OK(aster_draw_clip(n,clip,ASTER_FILL_NONZERO));
            if(kind==PHOTO_BORDER || kind==SHADOW_PHOTO){
                draw(root,clip,(AsterPathStyle){.stroke={.kind=ASTER_BRUSH_SOLID,.color={15,42,70,255}},.stroke_width=2});
            }
        }
        else{
            AsterFilterOp filters[]={{.kind=ASTER_FILTER_BLUR,.amount=2},{.kind=ASTER_FILTER_BRIGHTNESS,.amount=1.1}};
            unsigned pad;OK(aster_filter_halo(filters,2,&pad));
            OK(aster_draw_backdrop(g,(AsterRect){16,16,160,80},roundbox(),filters,2,1,pad,&n));
            OK(aster_draw_append(root,n));
        }
        return;
    }
    AsterPath *p=roundbox();
    if(kind==RECT)OK(aster_path_round_rect(p,16,16,160,80,0));
    if(kind==BORDER || kind==CARD){
        fill.stroke=(AsterBrush){.kind=ASTER_BRUSH_SOLID,.color={15,42,70,255}};
        fill.stroke_width=2;
    }
    AsterColorStop stops[]={{0,{40,50,200,255}},{1,{240,40,145,90}}};
    if(kind==GRADIENT || kind==HORIZONTAL)fill.fill=(AsterBrush){.kind=ASTER_BRUSH_LINEAR,.x1=16,.x2=176,.y1=16,.y2=kind==GRADIENT?96:16,.stops=stops,.stop_count=2};
    draw(root,p,fill);
    if(kind==GROUP || kind==PERSPECTIVE){
        fill.fill.color=(AsterColor){18,170,235,170};
        OK(aster_draw_transform(draw(root,p,fill),(AsterTransform){.65,0,0,.65,32,14}));
    }
}
static void run(int k,int rebuild){
    if(k>=RECT){
        if(rebuild)build(k);
        if(rebuild!=2)OK(aster_graphics_render(g,(AsterColor){31,46,72,255}));
    }else if(k<=CLIPPED){
        CanvasCompositeTile t={.src={src,W,H,W},.dst=target,.clip={0,0,W,H},.op=k};
        if(k==MASKED){t.op=CANVAS_COPY;t.mask=mask;}
        if(k==CLIPPED){t.op=CANVAS_SOURCE_IN;t.clip=(AsterRect){2.25,3.5,W-5.5,H-9.25};}
        OK(aster_pixels_composite(g,&t));
    }else if(k>=GAUSS8 && k<=BOX){
        AsterBlurPlan plan; OK(aster_blur_plan(k==BOX?8:2,&plan));
        OK(aster_backend_blur(owner,&plan,(uint8_t *)dest,(uint8_t *)work,W,H,k==GAUSS8?1:4));
    }else if(k==REPEAT || k==FINITE){
        CanvasPattern p={.owner=owner,.bitmap=&bitmap,.width=W,.height=H,.repeat=k==REPEAT?3:0};
        CanvasMatrix m={.a=.93,.b=.15,.c=-.15,.d=.93,.e=6.25,.f=-8.75};
        OK(aster_pixels_pattern(owner,&p,m,201,true,target,0,0));
    }else{
        AsterPixelScope scope;OK(aster_pixel_scope_open(&scope,owner));
        if(k==GLYPH_ROW)for(int y=0;y<H;y++)aster_pixel_ink_row(ink+y*(W+4),W,dest+y*W,NULL,color);
        if(k==BILINEAR)for(int i=0;i<N;i++)dest[i]=aster_pixel_bilinear(src+(i%(N-3)),(i%32)/32.f,(i%7)/7.f);
        if(k==EXTRACT)aster_pixel_extract_alpha(src,(uint8_t *)dest,N);
        if(k==TINT)for(int y=0;y<H;y++)aster_pixel_tint_row(dest+y*W,W,ink+y*(W+4),W+4,.25,.625,true,color);
        if(k==SHADOW)OK(aster_pixel_shadow_tile(dest,W,H,ink,W+1,H+1,W+4,0,.25,.625,color));
        if(k==GLYPH || k==GLYPH8){
            AsterInkTarget out={k==GLYPH?dest:NULL,k==GLYPH8?(uint8_t*)dest:NULL,W,H};
            AsterInkMask in={ink,W,H,W+4};
            aster_pixel_ink_mask(&out,&in,0,0,0,0,W,H,color);
        }
        OK(aster_pixel_scope_close(&scope,ASTER_OK));
    }
}
#ifdef ESP_PLATFORM
static void benchmark(int cycles){
    (void)test_instance;
#else
int main(int argc,char **argv){
    (void)test_instance;CHECK(argc==3);
    const int cycles=atoi(argv[2]);CHECK(cycles>0);
#endif
    for(unsigned i=0;i<N;i++){
        unsigned a=(i*109+57)%256,b=(i*77+83)%256;
        src[i]=a<<24 | (a*3/4)<<16 | (a/2)<<8 | (i% (a+1));
        initial[i]=b<<24 | (b/2)<<16 | (b*4/5)<<8 | b/3;
        mask[i]=(i*39)<<24;
    }
    for(size_t i=0;i<sizeof ink;i++)ink[i]=(i*37+51)&255;
    AsterConfig cfg;aster_config_init(&cfg);cfg.platform=aster_posix_platform();
    cfg.platform.context=&mem;cfg.platform.allocate=tracked;cfg.platform.deallocate=test_free;
    OK(aster_create(&cfg,&owner));
    bitmap=(AsterBitmap){.width=W,.height=H,.pixels=src,.owner=owner,.natural_width=W,.natural_height=H};
    for(int k=0;k<END;k++){
#ifdef OLD_PIXMAN
        if(k==PERSPECTIVE || k==BACKDROP || k>=MIX)continue;
#endif
        for(int rebuild=0;rebuild<=(k==ROUND?2:(k==PHOTO||k==BORDER||k==CARD||k==PHOTO_BORDER||k==SHADOW_PHOTO));rebuild++){
            OK(aster_graphics_create(owner,BACKEND,&g));OK(aster_graphics_target(g,target));
            if(k>=RECT)build(k);
            AsterVendorScope *saved=aster_vendor_enter(&g->scope);
            for(int warm=0;warm<3;warm++){memcpy(dest,initial,sizeof dest);run(k,rebuild);}
            size_t live=mem.bytes,base=mem.calls;
            peak=live;
            const int iterations=rebuild==2?cycles*100:cycles;
            double us=0;
            if(k>=RECT){
                double start=now();
                for(int i=0;i<iterations;i++)run(k,rebuild);
                us=now()-start;
            }else for(int i=0;i<cycles;i++){
                if(k<RECT)memcpy(dest,initial,sizeof dest);
                double start=now();run(k,rebuild);us+=now()-start;
            }
            size_t extra=peak-live,calls=mem.calls-base;
            if(rebuild==2)run(k,0);
            const char *suffix=rebuild==2?"_build_only":rebuild?"_rebuild":"";
            size_t bytes=(k==GAUSS8||k==GLYPH8||k==EXTRACT)?N:sizeof dest;
#ifdef ESP_PLATFORM
            report(names[k],suffix,us/iterations,extra,calls/(double)iterations,dest,bytes);
#else
            char path[1024];snprintf(path,sizeof path,"%s/%s%s.bin",argv[1],names[k],suffix);
            FILE *f=fopen(path,"wb");CHECK(f);CHECK(fwrite(dest,1,bytes,f)==bytes);fclose(f);
            printf("%s%s,%.6f,%zu,%.3f\n",names[k],suffix,us/iterations,extra,calls/(double)iterations);
            fflush(stdout);
#endif
            aster_vendor_leave(saved);
            aster_graphics_destroy(g);
        }
    }
    OK(aster_destroy(owner));CHECK(!mem.bytes);
}
