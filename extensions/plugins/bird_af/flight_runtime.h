/* SPDX-License-Identifier: MIT */
#include "flight_history.h"
#include "flight_policy.h"
#include "lock_policy.h"
#include "choose.h"
#include "appearance.h"
#include "appearance_weights.h"
#include "flight_weights.h"

static int bf_quality(const uint8_t *im,const int16_t *fine,const int16_t *body,int x,int y)
{
    int f[31],sum=BF_LOCAL_BIAS;
    bf_appearance(im,fine,body,x,y,f);
    for (unsigned i=0;i<48;i++) {
        const struct bm_node *tree=bf_local[i],*p=tree;
        for (int level=0;level<3 && p->feature!=255;level++)
            p=tree+(f[p->feature]<=p->value?p->left:p->right);
        sum+=p->value;
    }
    return sum;
}
static struct bf_point bf_evaluate(const int *row,const struct bf_history *last,const struct bf_history *older,int score)
{
    int h[BF_N],sum=BF_BIAS;
    bf_features(last,older,row[0],row[1],score,h);
    for(unsigned i=0;i<88;i++) {
        const struct bm_node *tree=bf_trees[i],*p=tree;
        for(int level=0;level<4 && p->feature!=255;level++) {
            int v=p->feature<BM_FEATURES ? row[2+p->feature] : h[p->feature-BM_FEATURES];
            p=tree+(v<=p->value?p->left:p->right);
        }
        sum+=p->value;
    }
    return (struct bf_point){row[0],row[1],sum,h[1]>=0};
}
