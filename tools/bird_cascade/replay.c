/* Offline replay of the camera's fixed-point cascade. */
#define BIRD_CASCADE_TRIAL
#include "bird_fixed_infer.h"
#include "bird_cascade_select.h"

#if defined(_WIN32)
#define REPLAY_EXPORT __declspec(dllexport)
#else
#define REPLAY_EXPORT __attribute__((used))
#endif

static int bird_fixed_parallel(const int16_t *src,int16_t *dst,unsigned w,unsigned h,
                               const struct bird_fixed_layer *layer,int relu)
{
    (void)src;
    (void)dst;
    (void)w;
    (void)h;
    (void)layer;
    (void)relu;
    return 0;
}

REPLAY_EXPORT void bird_replay_propose(const unsigned char *frame,struct bird_proposal *value)
{
    *value=bird_cascade_propose(frame,0,0,BIRD_FRAME_W,BIRD_FRAME_H);
}

REPLAY_EXPORT void bird_replay_locate(const unsigned char *frame,const struct bird_proposal *proposal,
                                     struct bird_local *value)
{
    *value=bird_cascade_locate(frame,proposal,0,0,BIRD_FRAME_W,BIRD_FRAME_H);
}

REPLAY_EXPORT void bird_replay_close(const unsigned char *frame,const struct bird_proposal *proposal,
                                    struct bird_local *value,const unsigned roi[4])
{
    struct bird_proposal crop=bird_cascade_close_crop(*proposal,roi[0],roi[1],roi[2],roi[3]);
    *value=bird_cascade_locate(frame,&crop,roi[0],roi[1],roi[2],roi[3]);
}

REPLAY_EXPORT void bird_replay_region(const unsigned char *frame,const struct bird_proposal *proposal,
                                     struct bird_local *value,const unsigned roi[4])
{
    *value=bird_cascade_locate(frame,proposal,roi[0],roi[1],roi[2],roi[3]);
}

REPLAY_EXPORT void bird_replay_detect(const unsigned char *frame,struct bird_direct_pick *pick,
                                     const unsigned roi[4])
{
    struct bird_proposal body=bird_cascade_propose(frame,roi[0],roi[1],roi[2],roi[3]);
    if (!bird_cascade_admit(&body)) {
        *pick=(struct bird_direct_pick){0,0,0,-32768};
        return;
    }
    struct bird_local local=bird_cascade_locate(frame,&body,roi[0],roi[1],roi[2],roi[3]);
    *pick=bird_cascade_pick(&body,&local);
}

REPLAY_EXPORT void z72_main(const unsigned char *frame,int16_t *output,
                           const struct bird_proposal *crop,unsigned stage)
{
    if (stage==0) {
        bird_cascade_input(frame,0,0,1,BIRD_BODY_W,BIRD_BODY_H,8);
        bird_cascade_forward(BIRD_BODY_W,BIRD_BODY_H,bird_cascade_body_layers);
        for (unsigned i=0;i<BIRD_BODY_CELLS*8;++i) output[i]=bird_cascade_output[i];
    } else {
        bird_cascade_input(frame,crop->left,crop->top,crop->step,BIRD_HEAD_GRID,BIRD_HEAD_GRID,4);
        bird_cascade_forward(BIRD_HEAD_GRID,BIRD_HEAD_GRID,bird_cascade_head_layers);
        for (unsigned i=0;i<BIRD_HEAD_GRID*BIRD_HEAD_GRID*5;++i) output[i]=bird_cascade_output[i];
    }
}
