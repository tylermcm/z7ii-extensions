/* Features read from the completed joint pass, before eye inference reuses its buffers. */
static void bird_rank_features(const struct bird_joint_result *r,int *v)
{
    const struct bird_joint_body *b=&r->body;
    int xx[]={r->head.x,r->small.x,b->x};
    int yy[]={r->head.y,r->small.y,b->y};
    *v++=r->head.score;
    *v++=r->small.score;
    *v++=b->score;
    *v++=r->head.side;
    *v++=b->width;
    *v++=b->height;
    *v++=bird_joint_supported(b,&r->head);
    *v++=bird_joint_supported(b,&r->small);
    for (int i=0;i<3;i++) {
        int j=(i+1)%3;
        int dx=xx[i]-xx[j],dy=yy[i]-yy[j];
        *v++=dx*dx+dy*dy;
        for (int k=0;k<3;k++) {
            int shift=k==2?3:2,w=BIRD_FRAME_W>>shift,h=BIRD_FRAME_H>>shift;
            int cx=xx[i]>>shift,cy=yy[i]>>shift;
            int best=-8192,outer=-8192,sum=0,near=0;
            for (int y=-3;y<=3;y++) for(int x=-3;x<=3;x++) {
                int px=cx+x,py=cy+y;
                if ((unsigned)px>=(unsigned)w || (unsigned)py>=(unsigned)h) continue;
                int idx=py*w+px;
                int val=k==2?bird_cascade_fine[idx*5]:bird_cascade_output[8*idx+4*k];
                if (x>=-1 && x<=1 && y>=-1 && y<=1) {
                    if (val>best) best=val;
                    near+=val;
                } else if (val>outer) outer=val;
                sum+=val;
            }
            *v++=best;
            *v++=best-outer;
            *v++=near;
            *v++=sum;
        }
    }
}
