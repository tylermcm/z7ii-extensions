/* SPDX-License-Identifier: MIT */
#ifndef Z72_BIRD_JOINT_SELECT_H
#define Z72_BIRD_JOINT_SELECT_H

#include "bird_direct_select.h"

struct bird_joint_body { int x,y,width,height,score; };
struct bird_joint_result { struct bird_joint_body body; struct bird_direct_pick head,small; };

enum { BIRD_JOINT_STRIDE=8 };

static int bird_joint_center(unsigned cell,int offset,unsigned extent)
{
    return bird_fixed_clamp(BIRD_JOINT_STRIDE*cell+2*bird_direct_offset(offset),0,extent-1);
}

static inline void bird_joint_body_candidate(struct bird_joint_body *body,const struct z72_subject_af_roi *roi,
                                             const int16_t *p,unsigned x,unsigned y)
{
    if (p[0]<=body->score) return;
    int px=bird_joint_center(x,p[1],BIRD_FRAME_W),py=bird_joint_center(y,p[2],BIRD_FRAME_H);
    int w=bird_cascade_extent(p[3]),h=bird_cascade_extent(p[4]);
#ifdef BIRD_JOINT_FINE
    /* The fine network underestimates larger bodies on CUB and MBAOD calibration frames. */
    if (w>28 || h>28) {
        w=bird_fixed_clamp(w+(w+1)/2,1,BIRD_FRAME_W);
        h=bird_fixed_clamp(h+(h+1)/2,1,BIRD_FRAME_H);
    }
#endif
    if (px+w/2<(int)roi->left || px-w/2>=(int)roi->right ||
        py+h/2<(int)roi->top || py-h/2>=(int)roi->bottom) return;
    *body=(struct bird_joint_body){px,py,w,h,p[0]};
}

#ifdef BIRD_JOINT_FINE
static struct bird_joint_result bird_joint_locate(const unsigned char *frame,
                                                  const struct z72_subject_af_roi *roi)
{
    bird_cascade_input(frame,0,0,1,BIRD_FINE_W,BIRD_FINE_H,4);
    bird_cascade_forward(BIRD_FINE_W,BIRD_FINE_H,bird_joint_layers);
    /* The stride-four projection is complete. Reuse its input buffer for the body heatmap. */
    bird_fixed_conv(bird_cascade_mid,bird_cascade_fine,BIRD_BODY_W,BIRD_BODY_H,bird_joint_layers+16,0);
    struct bird_joint_result result={.body.score=-32768,.head.score=-32768,.small.score=-32768};
#ifdef Z72_BIRD_S4
    if (bird_layer_aborted) return result;
#endif
    for (unsigned y=0;y<BIRD_BODY_H;++y) for (unsigned x=0;x<BIRD_BODY_W;++x) {
        const int16_t *p=bird_cascade_fine+5*(y*BIRD_BODY_W+x);
        bird_joint_body_candidate(&result.body,roi,p,x,y);
    }
    /* A misplaced body cannot hide the best head elsewhere in the active AF area. */
    for (unsigned y=0;y<BIRD_FINE_H;++y) for (unsigned x=0;x<BIRD_FINE_W;++x) {
        const int16_t *p=bird_cascade_output+BIRD_JOINT_CHANNELS*(y*BIRD_FINE_W+x);
        if (p[0]>result.head.score) {
            int px=4*x+bird_direct_offset(p[1]),py=4*y+bird_direct_offset(p[2]);
            if (z72_subject_af_contains(roi,px,py))
                result.head=(struct bird_direct_pick){px,py,bird_direct_size(p[3]),p[0]};
        }
        if (p[4]>result.small.score) {
            int px=4*x+bird_direct_offset(p[5]),py=4*y+bird_direct_offset(p[6]);
            if (z72_subject_af_contains(roi,px,py))
                result.small=(struct bird_direct_pick){px,py,8,p[4]};
        }
    }
    return result;
}

static int bird_joint_supported(const struct bird_joint_body *body,const struct bird_direct_pick *pick)
{
    int dx=pick->x-body->x,dy=pick->y-body->y;
    int rx=body->width/2+4,ry=body->height/2+4;
    return body->width && dx>=-rx && dx<=rx && dy>=-ry && dy<=ry;
}

static int bird_joint_head_match(const struct bird_joint_result *result,int support,int gate)
{
    return result->head.side && result->head.score+support*bird_joint_supported(&result->body,&result->head)>=gate;
}

static struct bird_direct_pick bird_joint_pick(struct bird_joint_result result,int support,int head_gate,int small_gate)
{
    if (bird_joint_head_match(&result,support,head_gate)) return result.head;
    if (result.small.side && result.small.score+support*bird_joint_supported(&result.body,&result.small)>=small_gate)
        return result.small;
    return (struct bird_direct_pick){0,0,0,-32768};
}
#else
static struct bird_joint_result bird_joint_locate(const unsigned char *frame,
                                                  const struct z72_subject_af_roi *roi)
{
    bird_cascade_input(frame,0,0,1,BIRD_BODY_W,BIRD_BODY_H,BIRD_JOINT_STRIDE);
    bird_cascade_forward(BIRD_BODY_W,BIRD_BODY_H,bird_joint_layers);
    struct bird_joint_result result={.body.score=-32768,.head.score=-32768,.small.score=-32768};
    for (unsigned y=0;y<BIRD_BODY_H;++y) for (unsigned x=0;x<BIRD_BODY_W;++x) {
        const int16_t *p=bird_cascade_output+BIRD_JOINT_CHANNELS*(y*BIRD_BODY_W+x);
        if (p[9]>result.small.score) {
            int sx=bird_joint_center(x,p[10],BIRD_FRAME_W),sy=bird_joint_center(y,p[11],BIRD_FRAME_H);
            if (z72_subject_af_contains(roi,sx,sy)) result.small=(struct bird_direct_pick){sx,sy,8,p[9]};
        }
        bird_joint_body_candidate(&result.body,roi,p,x,y);
    }
    if (!result.body.width) return result;

    /* The head heatmap is shared by all birds. Search around the selected body. */
    int rx=result.body.width/2+4+result.body.width/8,ry=result.body.height/2+4+result.body.height/8;
    int left=bird_fixed_clamp(result.body.x-rx,roi->left,roi->right);
    int right=bird_fixed_clamp(result.body.x+rx+1,roi->left,roi->right);
    int top=bird_fixed_clamp(result.body.y-ry,roi->top,roi->bottom);
    int bottom=bird_fixed_clamp(result.body.y+ry+1,roi->top,roi->bottom);
    for (int y=bird_fixed_clamp(top/8-1,0,BIRD_BODY_H-1);y*8<bottom;++y) {
        for (int x=bird_fixed_clamp(left/8-1,0,BIRD_BODY_W-1);x*8<right;++x) {
            const int16_t *p=bird_cascade_output+BIRD_JOINT_CHANNELS*(y*BIRD_BODY_W+x)+5;
            if (p[0]<=result.head.score) continue;
            int px=bird_joint_center(x,p[1],BIRD_FRAME_W),py=bird_joint_center(y,p[2],BIRD_FRAME_H);
            if (px<left || px>=right || py<top || py>=bottom) continue;
            result.head=(struct bird_direct_pick){px,py,bird_cascade_extent(p[3]),p[0]};
        }
    }
    return result;
}

static struct bird_direct_pick bird_joint_pick(struct bird_joint_result result,int body_gate,int head_gate,int small_gate)
{
    struct bird_joint_body body=result.body;
    if (body.width && body.score>=body_gate && result.head.side && result.head.score>=head_gate)
        return result.head;
    if (result.small.side && result.small.score>=small_gate) return result.small;
    return (struct bird_direct_pick){0,0,0,-32768};
}
#endif

#if defined(BIRD_JOINT_SUPPORT) || defined(BIRD_JOINT_BODY_GATE)
static struct bird_direct_pick bird_joint_selected(struct bird_joint_result result)
{
#ifdef BIRD_JOINT_FINE
    return bird_joint_pick(result,BIRD_JOINT_SUPPORT,BIRD_JOINT_HEAD_GATE,BIRD_JOINT_SMALL_GATE);
#else
    return bird_joint_pick(result,BIRD_JOINT_BODY_GATE,BIRD_JOINT_HEAD_GATE,BIRD_JOINT_SMALL_GATE);
#endif
}
#endif

#endif
