/* Keep generated CX names and slice layouts private to this translation unit. */
#include "roman.h"
#if defined(NDEBUG) && !defined(CX_NO_BOUNDS_CHECK)
#define CX_NO_BOUNDS_CHECK 1
#endif
#if defined(__ARM_NEON) && (defined(__AARCH64EL__) || defined(__ARMEL__)) && !defined(ROMAN_FORCE_SCALAR)
#define ROMAN_NEON 1
#define roman_composite_row roman_scalar_composite_row
#define roman_layer_row roman_scalar_layer_row
#define roman_filter roman_scalar_filter
#define roman_ink_row roman_scalar_ink_row
#define roman_mask_row roman_scalar_mask_row
#define roman_span roman_scalar_span
#ifdef __aarch64__
#define roman_sample4 roman_scalar_sample4
#endif
#endif
/* On ARMv7 Cortex-A7, Clang's auto-vectorizer widens 64-bit ellipse loops into
 * NEON-to-GPR vmov stalls and bloats Cx_RomanArcs__draw 8.5x. Keep the CX
 * scalar code on VFPv4 and reserve NEON for platform/neon.h. */
#if defined(__clang__) && defined(__ARMEL__) && !defined(__aarch64__) && defined(__ARM_NEON)
#define ROMAN_ARMV7_SCALAR_GUARD 1
#pragma clang attribute push(__attribute__((target("no-neon"))), apply_to = function)
#endif
#include "roman-generated.inc"
#ifdef ROMAN_ARMV7_SCALAR_GUARD
#pragma clang attribute pop
#endif

#ifdef ROMAN_NEON
#undef roman_composite_row
#undef roman_layer_row
#undef roman_filter
#undef roman_ink_row
#undef roman_mask_row
#undef roman_span
#ifdef __aarch64__
#undef roman_sample4
#endif
#include "platform/neon.h"

void roman_composite_row(uint32_t *dst,uint32_t *src,uint32_t *mask,int32_t count,uint32_t op,
                         float left,float right,float top,float bottom,bool opaque)
{
    if(!opaque && count>=8){
        if(!mask && top<=0 && bottom>=1){
            if(left<=0 && right>=count){
                if(op==ROMAN_DST)return;
                if(op==ROMAN_SRC){__builtin_memmove(dst,src,(size_t)count*4);return;}
                if(op==ROMAN_CLEAR){__builtin_memset(dst,0,(size_t)count*4);return;}
                int x=blend8(dst,src,NULL,count,op,255);
                dst+=x;src+=x;count-=x;left-=x;right-=x;
                if(!count)return;
            }else if(left<right && right>0 && left<count){
                int start=left<=0?0:(int)left;
                int mid_l=left<=0?0:((int)left+(left>(float)(int)left));
                int mid_r=right>=count?count:(int)right;
                int end=right>=count?count:((int)right+(right>(float)(int)right));
                if(end>count)end=count;
                if(mid_r-mid_l>=8){
                    if(start<mid_l)
                        roman_scalar_composite_row(dst+start,src+start,NULL,1,op,left-start,right-start,top,bottom,false);
                    int n=mid_r-mid_l;
                    if(op==ROMAN_SRC)__builtin_memmove(dst+mid_l,src+mid_l,(size_t)n*4);
                    else if(op==ROMAN_CLEAR)__builtin_memset(dst+mid_l,0,(size_t)n*4);
                    else if(op!=ROMAN_DST){
                        int x=blend8(dst+mid_l,src+mid_l,NULL,n,op,255);
                        if(x<n)roman_scalar_composite_row(dst+mid_l+x,src+mid_l+x,NULL,n-x,op,0,(float)(n-x),0,1,false);
                    }
                    if(mid_r<end)
                        roman_scalar_composite_row(dst+mid_r,src+mid_r,NULL,1,op,left-mid_r,right-mid_r,top,bottom,false);
                    return;
                }
            }
        }else if(mask && op==ROMAN_SRC){
            int x=blend_masked_copy8(dst,src,mask,count);
            dst+=x;src+=x;mask+=x;count-=x;left-=x;right-=x;
            if(!count)return;
        }
    }
    roman_scalar_composite_row(dst,src,mask,count,op,left,right,top,bottom,opaque);
}

void roman_layer_row(uint32_t *dst,uint32_t *src,uint32_t *mask,int32_t count,uint32_t opacity,uint32_t op)
{
    if(!opacity)return;
    if(count>=8 && (!mask || op==ROMAN_OVER)){
        int x=blend8(dst,src,mask,count,op,opacity);
        if(mask)mask+=x;
        dst+=x;src+=x;count-=x;
        if(!count)return;
    }
    roman_scalar_layer_row(dst,src,mask,count,opacity,op);
}
#endif


bool roman_target_valid(RomanTarget d)
{
    return d.pixels && (uintptr_t)d.pixels % _Alignof(uint32_t) == 0 &&
        d.width > 0 && d.height > 0 && d.width <= 1048576 && d.height <= 1048576 &&
        d.stride >= d.width && (uint64_t)d.stride * d.height <= SIZE_MAX / sizeof(uint32_t);
}

static Cx_Roman view_of(RomanTarget d, RomanWindow clip)
{
    Cx_Roman target = {0}, view = {0};
    if (!roman_target_valid(d)) return view;
    CxMutSlice_u32 pixels = {d.pixels, (size_t)d.height * d.stride};
    if (!Cx_Roman__attach(&target, pixels, d.width, d.height, d.stride)) return view;
    Cx_Roman__clip_from(&view, &target, clip.left, clip.top, clip.right-clip.left, clip.bottom-clip.top);
    return view;
}

static Cx_RomanBox shape_of(const RomanShape *box)
{
    RomanWindow r = box->bounds;
    return (Cx_RomanBox){r.left, r.top, r.right-r.left, r.bottom-r.top,
        {box->rx[0],box->ry[0]}, {box->rx[1],box->ry[1]},
        {box->rx[2],box->ry[2]}, {box->rx[3],box->ry[3]}};
}

#ifdef ROMAN_NEON
static void neon_fill_band(uint32_t *pixels, size_t stride, Cx_RomanBounds area, uint32_t src)
{
    for (int32_t y = area.top >> 4; y * 16 < area.bottom; y++) {
        int32_t height = roman_min(y * 16 + 16, area.bottom) - roman_max(y * 16, area.top);
        uint32_t *row = pixels + (size_t)y * stride;
        int32_t x = area.left >> 4, end = area.right >> 4;
        if (x == end) {
            roman_scalar_span(row, x, x + 1, src, (area.right - area.left) * height);
            continue;
        }
        if (area.left & 15) {
            roman_scalar_span(row, x, x + 1, src, (16 - (area.left & 15)) * height);
            x++;
        }
        roman_span(row, x, end, src, 16 * height);
        if (area.right & 15) {
            roman_scalar_span(row, end, end + 1, src, (area.right & 15) * height);
        }
    }
}
#endif

void roman_fill_box(RomanTarget dst, RomanWindow clip, const RomanShape *box,
                    const RomanShape *hole, uint32_t argb)
{
    if (!box) return;
    Cx_Roman view = view_of(dst,clip);
    Cx_RomanBox shape = shape_of(box);
    if (hole) {
        Cx_RomanBox inner = shape_of(hole);
        Cx_Roman__border(&view, &shape, &inner, argb);
        return;
    }
#ifdef ROMAN_NEON
    uint32_t src = roman_premultiply(argb);
    if (!src || !Cx_RomanBounds__visible(&view.bounds)) return;
    Cx_RomanBounds b = {0}, area = {0};
    Cx_RomanBounds__set(&b, shape.x, shape.y, shape.width, shape.height);
    Cx_RomanBounds__crop(&area, &view.bounds, &b);
    if (!Cx_RomanBounds__visible(&area)) return;
    Cx_RomanArcs arcs = {0};
    Cx_RomanArcs__prepare(&arcs, &shape, &b);
    if (arcs.top == 0 && arcs.bottom == 0) {
        neon_fill_band(dst.pixels, dst.stride, area, src);
        return;
    }
    /* Split a rounded box into top cap (scalar arcs), straight middle band
     * (NEON span), and bottom cap (scalar arcs) with identical pixel bounds. */
    int32_t mid_top = roman_max(area.top, (b.top + arcs.top + 15) & ~15);
    int32_t mid_bot = roman_min(area.bottom, (b.bottom - arcs.bottom) & ~15);
    if (mid_top < mid_bot && ((area.right >> 4) - ((area.left + 15) >> 4)) >= 4) {
        if (area.top < mid_top) {
            Cx_RomanBounds cap = {area.left, area.top, area.right, mid_top};
            Cx_RomanArcs__draw(&arcs, view.pixels, view.stride, &cap, &b, src);
        }
        Cx_RomanBounds mid = {area.left, mid_top, area.right, mid_bot};
        neon_fill_band(dst.pixels, dst.stride, mid, src);
        if (mid_bot < area.bottom) {
            Cx_RomanBounds cap = {area.left, mid_bot, area.right, area.bottom};
            Cx_RomanArcs__draw(&arcs, view.pixels, view.stride, &cap, &b, src);
        }
        return;
    }
#endif
    Cx_Roman__fill(&view, &shape, argb);
}

void roman_draw_image(RomanTarget dst, RomanWindow clip, RomanTarget src, RomanWindow r,
                      uint8_t opacity, bool nearest)
{
    if (!roman_target_valid(src)) return;
    Cx_Roman view = view_of(dst, clip);
    /* Unscaled, pixel-aligned layers include cached images, projected strips
     * and backdrop tiles. Clipping must not shift the source origin. */
    if(r.left>=-1048576 && r.top>=-1048576 && r.left<=1048576 && r.top<=1048576 &&
       r.left==(int)r.left && r.top==(int)r.top && r.right-r.left==src.width &&
       r.bottom-r.top==src.height && Cx_RomanBounds__visible(&view.bounds) &&
       !((view.bounds.left|view.bounds.top|view.bounds.right|view.bounds.bottom)&15)){
        int x=(int)r.left,y=(int)r.top;
        int l=roman_max(x,view.bounds.left/16),t=roman_max(y,view.bounds.top/16);
        int end=roman_min(x+src.width,view.bounds.right/16),bottom=roman_min(y+src.height,view.bounds.bottom/16);
        if(l>=end)return;
        for(int j=t;j<bottom;j++){
            roman_blend_row(dst.pixels+(size_t)j*dst.stride+l,
                            src.pixels+(size_t)(j-y)*src.stride+(l-x),end-l,opacity);
        }
        return;
    }
    Cx_RomanImage image = {0};
    CxMutSlice_u32 pixels = {src.pixels, (size_t)src.height * src.stride};
    if (!Cx_RomanImage__attach(&image, pixels, src.width, src.height, src.stride)) return;
    if (opacity == 0 || !Cx_RomanBounds__visible(&view.bounds)) return;
    float w = r.right - r.left, h = r.bottom - r.top;
    Cx_RomanBounds device = {0}, area = {0};
    Cx_RomanBounds__set(&device, r.left, r.top, w, h);
    Cx_RomanBounds__crop(&area, &view.bounds, &device);
    if (!Cx_RomanBounds__visible(&area)) return;
    float sx = (float)src.width / w;
    int32_t x_mid0 = (area.left + 15) >> 4;
    int32_t x_mid1 = area.right >> 4;
    if (x_mid0 < x_mid1 && sx != 1.0f) {
        enum { STRIP = 256 };
        uint32_t buf[STRIP];
#ifdef ROMAN_NEON
        bool neon_ok = false;
        int32_t x0_anchor = 0;
        int64_t uq0_anchor = 0, duq_anchor = 0;
        double sy_d = (double)src.height / (double)h;
        if (!nearest) {
            double sx_d = (double)src.width / (double)w;
            x0_anchor = (int32_t)r.left;
            if ((float)x0_anchor > r.left) x0_anchor--;
            double u_base = ((double)x0_anchor + 0.5 - (double)r.left) * sx_d - 0.5;
            if (u_base >= -1048576.0 && u_base <= 1048576.0 && sx_d >= -16384.0 && sx_d <= 16384.0) {
                double u0s = u_base * 16777216.0;
                double dus = sx_d * 16777216.0;
                uq0_anchor = (int64_t)(u0s + (u0s >= 0.0 ? 0.5 : -0.5));
                duq_anchor = (int64_t)(dus + (dus >= 0.0 ? 0.5 : -0.5));
                neon_ok = true;
            }
        }
#endif
        for (int32_t y = area.top >> 4; y * 16 < area.bottom; y++) {
            int32_t top = y * 16 > area.top ? y * 16 : area.top;
            int32_t bot = y * 16 + 16 < area.bottom ? y * 16 + 16 : area.bottom;
            int32_t cov_y = bot - top;
            uint32_t *dst_row = dst.pixels + (size_t)y * dst.stride;
            if (cov_y < 16) {
                Cx_RomanImage__row(&image, dst_row, y, area.left, area.right, cov_y,
                                   r.left, r.top, w, h, nearest, opacity);
                continue;
            }
            if (area.left & 15) {
                Cx_RomanImage__row(&image, dst_row, y, area.left, x_mid0 * 16, 16,
                                   r.left, r.top, w, h, nearest, opacity);
            }
#ifdef ROMAN_NEON
            if (neon_ok) {
                double v_at = ((double)y + 0.5 - (double)r.top) * sy_d - 0.5;
                if (v_at >= -1048576.0 && v_at <= 1048576.0) {
                    double v0s = v_at * 16777216.0;
                    int64_t vq0_row = (int64_t)(v0s + (v0s >= 0.0 ? 0.5 : -0.5));
                    neon_blend_scaled_row(dst_row + x_mid0, src.pixels, src.width, src.height,
                                          (size_t)src.stride, x_mid1 - x_mid0,
                                          uq0_anchor + (int64_t)(x_mid0 - x0_anchor) * duq_anchor,
                                          duq_anchor, vq0_row, opacity);
                    if (area.right & 15) {
                        Cx_RomanImage__row(&image, dst_row, y, x_mid1 * 16, area.right, 16,
                                           r.left, r.top, w, h, nearest, opacity);
                    }
                    continue;
                }
            }
#endif
            for (int32_t x = x_mid0; x < x_mid1; x += STRIP) {
                int32_t n = roman_tile_size(x_mid1 - x, STRIP);
                Cx_RomanImage__sample_scaled(&image, buf, x, y, n, r.left, r.top, w, h, nearest, 255u);
                roman_layer_row(dst_row + x, buf, NULL, n, opacity, ROMAN_OVER);
            }
            if (area.right & 15) {
                Cx_RomanImage__row(&image, dst_row, y, x_mid1 * 16, area.right, 16,
                                   r.left, r.top, w, h, nearest, opacity);
            }
        }
        return;
    }
    Cx_Roman__image(&view,&image,r.left,r.top,w,h,opacity,nearest);
}

void roman_clear_rect(RomanTarget d, int x, int y, int w, int h, uint32_t argb)
{
    if (!roman_target_valid(d) || x < 0 || y < 0 || w <= 0 || h <= 0 ||
        x > d.width-w || y > d.height-h) return;
    uint32_t p = roman_premultiply(argb);
    if (!p && x == 0 && w == d.stride) {
        __builtin_memset(d.pixels + (size_t)y * d.stride, 0, (size_t)h * d.stride * 4);
        return;
    }
#ifdef ROMAN_NEON
    uint32x4_t v = vdupq_n_u32(p);
    if (x == 0 && w == d.stride) {
        uint32_t *ptr = d.pixels + (size_t)y * d.stride;
        size_t total = (size_t)h * d.stride, i = 0;
        for (; i + 16 <= total; i += 16) {
            vst1q_u32(ptr + i, v);
            vst1q_u32(ptr + i + 4, v);
            vst1q_u32(ptr + i + 8, v);
            vst1q_u32(ptr + i + 12, v);
        }
        for (; i + 4 <= total; i += 4) vst1q_u32(ptr + i, v);
        for (; i < total; i++) ptr[i] = p;
        return;
    }
    for (int j = y; j < y+h; j++) {
        uint32_t *row = d.pixels + (size_t)j * d.stride + x;
        int i = 0;
        for (; i <= w-16; i += 16) {
            vst1q_u32(row + i, v);
            vst1q_u32(row + i + 4, v);
            vst1q_u32(row + i + 8, v);
            vst1q_u32(row + i + 12, v);
        }
        for (; i <= w-4; i += 4) vst1q_u32(row + i, v);
        for (; i < w; i++) row[i] = p;
    }
#else
    for (int j = y; j < y+h; j++) {
        uint32_t *row = d.pixels + (size_t)j * d.stride + x;
        for (int i = 0; i < w; i++) row[i] = p;
    }
#endif
}

void roman_blend_row(uint32_t *dst, const uint32_t *src, int32_t count, uint8_t opacity)
{
    roman_layer_row(dst, (uint32_t *)src, NULL, count, opacity, ROMAN_OVER);
}

void roman_draw_line(RomanTarget dst, RomanWindow clip, const RomanVertex *points, size_t count,
                     float x, float y, float width, uint32_t color)
{
    if (!points || count < 2 || count > ROMAN_LINE_MAX) return;
    Cx_Roman view = view_of(dst,clip);
    Cx_RomanPoint line[ROMAN_LINE_MAX];
    for (size_t i=0; i<count; i++) line[i]=(Cx_RomanPoint){points[i].x-x,points[i].y-y};
    Cx_Roman__polyline(&view,(CxMutSlice_RomanPoint){line,count},width,color);
}

struct RomanPath {
    Cx_RomanPath path;
    CxMutSlice_RomanStop stops;
    size_t stop_capacity;
    Cx_RomanEdge edges[];
};

_Static_assert(_Alignof(Cx_RomanEdge) >= _Alignof(Cx_RomanStop), "stop alignment");

size_t roman_path_bytes(size_t edges, size_t stops)
{
    if (edges > 8192 || stops > 4096) return 0;
    return sizeof(RomanPath) + edges*sizeof(Cx_RomanEdge) + stops*sizeof(Cx_RomanStop);
}

RomanPath *roman_path_begin(void *memory, size_t edges, size_t stops)
{
    if (!memory || !roman_path_bytes(edges,stops)) return NULL;
    RomanPath *p = memory;
    Cx_RomanPath__attach(&p->path, (CxMutSlice_RomanEdge){p->edges,edges});
    p->stop_capacity = stops;
    p->stops = (CxMutSlice_RomanStop){(void *)(p->edges+edges),stops};
    return p;
}

void roman_operand(RomanPath *p,bool even_odd,bool intersection)
{
    p->path.intersection=intersection;
    Cx_RomanPath__operand(&p->path,even_odd);
}

void roman_move(RomanPath *p,float x,float y) { Cx_RomanPath__move_to(&p->path,x,y); }
void roman_line(RomanPath *p,float x,float y) { Cx_RomanPath__line_to(&p->path,x,y); }
void roman_cubic(RomanPath *p,const float v[6])
{
    Cx_RomanPath__cubic_to(&p->path,v[0],v[1],v[2],v[3],v[4],v[5]);
}
void roman_close(RomanPath *p) { Cx_RomanPath__finish(&p->path,true); }
size_t roman_finish(RomanPath *p)
{
    Cx_RomanPath__finish(&p->path,false);
    return p->path.invalid ? SIZE_MAX : p->path.count;
}

size_t roman_dash(RomanPath *dst, RomanPath *src, const double *lengths, size_t n, double phase, double scale)
{
    if (!dst || !src || !lengths || dst == src) return SIZE_MAX;
    bool ok=Cx_RomanPath__dash(&dst->path,&src->path,(double *)lengths,n,phase,scale);
    return ok || (!dst->path.invalid && dst->path.count>dst->path.edges.len) ? dst->path.count : SIZE_MAX;
}

bool roman_use_stops(RomanPath *p, size_t count)
{
    if (!p || count > p->stop_capacity) return false;
    p->stops.len = count;
    return true;
}

void roman_stop(RomanPath *p,size_t i,float offset,uint32_t argb)
{
    if (i < p->stops.len) p->stops.ptr[i]=(Cx_RomanStop){offset,argb};
}

static Cx_RomanInk brush_ink(RomanBrush brush,RomanPath *p)
{
    Cx_RomanInk ink={.color=roman_premultiply(brush.color),.square=brush.square,.stops=p->stops,
        .a=brush.a,.b=brush.b,.c=brush.c,.d=brush.d,.e=brush.e,.f=brush.f,
        .nearest=brush.nearest,.radial=brush.radial,.fx=brush.fx,.fy=brush.fy,.fr=brush.fr,.spread=brush.spread};
    return ink;
}

void roman_draw_path(RomanTarget dst, RomanWindow clip, RomanPath *p, int ox, int oy,
                     RomanBrush brush, bool even_odd, float width, bool flat)
{
    if (!p || ox<0 || oy<0 || ox>1048576 || oy>1048576) return;
    Cx_Roman view=view_of(dst,clip);
    Cx_RomanInk ink=brush_ink(brush,p);
    RomanTarget t=brush.texture;
    if (t.pixels) {
        if (!roman_target_valid(t)) return;
        Cx_RomanImage__attach(&ink.texture,(CxMutSlice_u32){t.pixels,(size_t)t.height*t.stride},
                               t.width,t.height,t.stride);
    }
    roman_raster(view.pixels,view.stride,&view.bounds,&p->path,&ink,ox,oy,even_odd,width,flat);
}

bool roman_inverse3(const double m[9],double out[9])
{
    const double a=m[0],b=m[1],c=m[2],d=m[3],e=m[4],f=m[5],g=m[6],h=m[7],i=m[8];
    double adj[]={e*i-f*h,c*h-b*i,b*f-c*e,f*g-d*i,a*i-c*g,c*d-a*f,d*h-e*g,b*g-a*h,a*e-b*d};
    double det=a*adj[0]+b*adj[3]+c*adj[6];
    if(!__builtin_isfinite(det) || !det)return false;
    for(int k=0;k<9;k++){
        out[k]=adj[k]/det;
        if(!__builtin_isfinite(out[k]))return false;
    }
    return true;
}

/* Clamp a gradient to an analytic box. Only boundary strips need a mask. */
void roman_gradient_box(RomanTarget dst,RomanWindow clip,const RomanShape *box,RomanPath *path,
                        int ox,int oy,RomanBrush brush)
{
    Cx_Roman view=view_of(dst,clip);
    if(!path || !path->stops.len || !Cx_RomanBounds__visible(&view.bounds))return;
    Cx_RomanInk ink=brush_ink(brush,path);
    RomanWindow r=box->bounds;
    float top=r.top,bottom=r.bottom;
    for(int i=0;i<4;i++){
        if(i<2 && r.top+box->ry[i]>top)top=r.top+box->ry[i];
        if(i>=2 && r.bottom-box->ry[i]<bottom)bottom=r.bottom-box->ry[i];
    }
    enum { STRIP=256 };
    uint32_t colors[STRIP],alpha[STRIP];
    uint32_t ramp_buf[513];
    uint32_t *ramp=NULL;
    bool all_opaque=true;
    for(size_t i=0;i<path->stops.len;i++){
        if((path->stops.ptr[i].color>>24)!=255u){all_opaque=false;break;}
    }
    if(brush.radial || brush.spread!=0 || path->stops.len>2 ||
       (path->stops.len==2 && (path->stops.ptr[0].offset!=0 || path->stops.ptr[1].offset!=1))){
        if(roman_gradient_ramp(&ink,ramp_buf))ramp=ramp_buf;
    }
    int x0=view.bounds.left>>4,x1=(view.bounds.right+15)>>4;
    int y0=view.bounds.top>>4,y1=(view.bounds.bottom+15)>>4;
    for(int x=x0;x<x1;x+=STRIP){
        int n=roman_tile_size(x1-x,STRIP);
        for(int y=y0;y<y1;y++){
            bool masked=(y<top || y+1>bottom || x<r.left || x+n>r.right ||
                         y<clip.top || y+1>clip.bottom || x<clip.left || x+n>clip.right);
            uint32_t *dst_row=dst.pixels+(size_t)y*dst.stride+x;
            if(all_opaque && !masked && (brush.radial || brush.c!=0)){
                roman_sample_strip_ramp(&ink,ramp,dst_row,x+ox,y+oy,n);
                continue;
            }
            if(y==y0 || brush.radial || brush.c!=0)
                roman_sample_strip_ramp(&ink,ramp,colors,x+ox,y+oy,n);
            if(all_opaque && !masked){
                __builtin_memcpy(dst_row,colors,(size_t)n*4);
                continue;
            }
            uint32_t *mask=NULL;
            if(masked){
                RomanShape local=*box;
                local.bounds=(RomanWindow){r.left-x,r.top-y,r.right-x,r.bottom-y};
                RomanWindow c={clip.left-x,clip.top-y,clip.right-x,clip.bottom-y};
                for(int i=0;i<n;i++)alpha[i]=0;
                roman_fill_box((RomanTarget){alpha,n,1,n},c,&local,NULL,0xffffffffu);
                mask=alpha;
            }
            roman_layer_row(dst_row,colors,mask,n,255,ROMAN_OVER);
        }
    }
}
