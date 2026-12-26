/* SPDX-License-Identifier: MIT */
#ifndef BIRD_RANK_INFER_H
#define BIRD_RANK_INFER_H
#include "rank_features.h"
struct bird_rank_node { int value; uint8_t feature,left,right; };
#include "rank_weights.h"

static int bird_rank_scores(const int f[47],int scores[3])
{
    int best=3,limit=-1;
    for(int k=0;k<2;k++) {
        int value=bird_rank_bias[k];
        for (int i=0;i<48;i++) {
            const struct bird_rank_node *tree=bird_rank_trees[k][i],*p=tree;
            for(int level=0;level<3 && p->feature!=255;level++)
                p=tree+(f[p->feature]<=p->value?p->left:p->right);
            value+=p->value;
        }
        scores[2*k]=value;
    }
    int margin=f[0]+576+128*f[6];
    scores[0]=margin < -400 ? -20000 : scores[0]+(margin>>1);
    scores[1]=((f[1]+96+128*f[7])>>1)-5;
    for (int k=0;k<3;k++) {
        if(scores[k]>limit) { best=k; limit=scores[k]; }
    }
    return best;
}

static int bird_rank_choose(const struct bird_joint_result *r,const struct z72_subject_af_roi *roi)
{
    int values[47],scores[3];
    bird_rank_features(r,values);
    int best=bird_rank_scores(values,scores);
    const struct bird_joint_body *b=&r->body;
    if (best==2 && (b->width<8 || b->height<8 || b->width>3*b->height ||
        b->height>3*b->width || b->x<6 || b->x>=378 || b->y<6 || b->y>=250 ||
        !z72_subject_af_contains(roi,b->x,b->y))) {
        best=scores[1]>scores[0]?1:0;
        if (scores[best]<0) return 3;
    }
    return best;
}
#endif
