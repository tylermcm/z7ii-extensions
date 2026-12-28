/* SPDX-License-Identifier: MIT */
#include "calibration_fit.h"
#include "card_read.h"
#include "work_buffer.h"

enum {
    PIXEL_CAL_FRAMES=PIXEL_MAX_SHOTS+1, PIXEL_CAL_ROUNDS=4,
    PIXEL_CAL_SHIFT_ONE=64, PIXEL_CAL_TOLERANCE=PIXEL_CAL_SHIFT_ONE/8,
    PIXEL_CAL_FIT_WINDOW=3*PIXEL_CAL_SHIFT_ONE/8, PIXEL_CAL_DRIFT_LIMIT=3*PIXEL_CAL_SHIFT_ONE/16,
    PIXEL_CAL_STEP_MAX=4, PIXEL_CAL_D7_X_PER_PIXEL=21,
    PIXEL_CAL_D7_MIN=-8, PIXEL_CAL_D7_X_MAX=40, PIXEL_CAL_D7_Y_MAX=36,
    PIXEL_CAL_MAGIC=0x314c4350u
};
enum {
    PIXEL_CAL_STOP_NONE, PIXEL_CAL_STOP_MENU, PIXEL_CAL_STOP_PLAYBACK, PIXEL_CAL_STOP_MOVIE,
    PIXEL_CAL_STOP_POWER
};
enum {
    PIXEL_CAL_WAIT_FRAME=1, PIXEL_CAL_SEND_D7, PIXEL_CAL_WAIT_D7,
    PIXEL_CAL_RELEASE, PIXEL_CAL_FILE_ID
};
enum { PIXEL_CAL_VR_RESTORE_PENDING=1, PIXEL_CAL_VR_RESTORED, PIXEL_CAL_VR_RESTORE_FAILED };
enum {
    PIXEL_CAL_REGION_ROWS=4, PIXEL_CAL_FINE_ROWS=8,
    PIXEL_CAL_REGIONS=PIXEL_CAL_FINE_ROWS*PIXEL_PROBE_TILES
};

struct pixel_cal_target { signed char x,y; };
struct pixel_cal_fit_counts { unsigned char fitted,in_window,agreeing,regions,spread_x,spread_y; };
struct pixel_cal_round {
    z72_u32 ids[PIXEL_CAL_FRAMES],times[PIXEL_CAL_FRAMES];
    struct pixel_cal_target targets[PIXEL_MAX_SHOTS],adjustments[PIXEL_MAX_SHOTS];
    struct pixel_offset raw[PIXEL_CAL_FRAMES],positions[PIXEL_MAX_SHOTS];
    struct pixel_offset fallback_end;
    struct pixel_cal_fit_counts counts[PIXEL_CAL_FRAMES];
    unsigned probe_status[PIXEL_CAL_FRAMES],prepare_status,restore_pending;
    unsigned long long commanded,probed,raw_valid;
    unsigned shots,drift_valid,measurement_started,adjustment_valid,strong_fallback;
    unsigned failed_shot,capture_stage,capture_status,vr_restore,light_filter;
};
static z72_u32 pixel_cal_armed,pixel_cal_job,pixel_cal_status[4];
static struct pixel_cal_round pixel_cal_rounds[PIXEL_CAL_ROUNDS];
static struct pixel_nef_source calibration_sources[PIXEL_CAL_FRAMES];

static unsigned pixel_cal_index(unsigned shots)
{
    return shots==4 ? 0 : shots==8 ? 1 : shots==16 ? 2 : 3;
}

static unsigned pixel_cal_grid(unsigned shot,unsigned shots)
{
    return shot==shots ? 0 : pixel_grid_index(shot,shots==PIXEL_COLUMN_ORDER_SHOTS);
}

static struct extension_settings_file cal_files[]={
    Z72_EXTENSION_SETTINGS("PC04DEV",PIXEL_CAL_MAGIC,0),
    Z72_EXTENSION_SETTINGS("PC08DEV",PIXEL_CAL_MAGIC,0),
    Z72_EXTENSION_SETTINGS("PC16DEV",PIXEL_CAL_MAGIC,0),
    Z72_EXTENSION_SETTINGS("PC32DEV",PIXEL_CAL_MAGIC,0)
};
enum { PIXEL_CAL_WORDS=1+PIXEL_MAX_SHOTS/2 };

static int pixel_cal_valid(const z72_u32 *words,z72_u32 count,unsigned shots)
{
    if (count!=1+shots/2 || words[0]>1 || (words[1]&0xffffu)) return 0;
    for (unsigned i=1;i<shots;++i) {
        z72_u32 pair=words[1+i/2]>>(16*(i&1u));
        int x=(signed char)(pair&255u),y=(signed char)((pair>>8)&255u);
        if (x<PIXEL_CAL_D7_MIN || x>PIXEL_CAL_D7_X_MAX ||
            y<PIXEL_CAL_D7_MIN || y>PIXEL_CAL_D7_Y_MAX) return 0;
    }
    return 1;
}

#define CAL_VALID(shots) \
    static int cal_valid_##shots(const z72_u32 *words,z72_u32 count) \
    { return pixel_cal_valid(words,count,shots); }
CAL_VALID(4)
CAL_VALID(8)
CAL_VALID(16)
CAL_VALID(32)
#undef CAL_VALID
static const extension_record_valid cal_validators[]={cal_valid_4,cal_valid_8,cal_valid_16,cal_valid_32};

enum { PIXEL_CAL_DAT_PATH_BYTES=sizeof("?:\\Z72PC040.DAT") };
struct pixel_cal_dat {
    z72_u32 sequence,words[PIXEL_CAL_WORDS];
};

static int pixel_cal_read_dat(const char *name,char drive,unsigned shots,struct pixel_cal_dat *record)
{
    char path[PIXEL_CAL_DAT_PATH_BYTES];
    CALL(0x10360facu,void *,void *,const void *,z72_u32)(path,name,sizeof(path));
    path[0]=drive;
    z72_u32 file[10];
    _Alignas(64) z72_u32 data[32];
    /* The legacy file stores magic, sequence, active flag, D7 pairs, then FNV-1a. */
    unsigned count=1+shots/2,payload=(2+count)*sizeof(*data),size=payload+sizeof(*data);
    if (!card_open(file,path)) return 0;
    int read=!file[7] && file[6]==size && card_read(file,data,sizeof(data),size,1);
    if (!card_close(file) || !read || data[0]!=PIXEL_CAL_MAGIC) return 0;
    z72_u32 hash=2166136261u;
    const unsigned char *bytes=(const unsigned char *)data;
    for (unsigned i=0;i<payload;++i) hash=(hash^bytes[i])*16777619u;
    if (hash!=data[2+count] || !pixel_cal_valid(data+2,count,shots)) return 0;
    record->sequence=data[1];
    CALL(0x10360facu,void *,void *,const void *,z72_u32)(record->words,data+2,count*sizeof(*data));
    return 1;
}

static int pixel_cal_load_dat(unsigned index,unsigned shots,z72_u32 *words)
{
    static const char paths[][2][PIXEL_CAL_DAT_PATH_BYTES]={
        {"?:\\Z72PC040.DAT","?:\\Z72PC041.DAT"},
        {"?:\\Z72PC080.DAT","?:\\Z72PC081.DAT"},
        {"?:\\Z72PCAL0.DAT","?:\\Z72PCAL1.DAT"},
        {"?:\\Z72PC320.DAT","?:\\Z72PC321.DAT"}
    };
    char drive=extension_settings_module_drive();
    if (!drive) return 0;
    struct pixel_cal_dat first,second;
    int have_first=pixel_cal_read_dat(paths[index][0],drive,shots,&first);
    int have_second=pixel_cal_read_dat(paths[index][1],drive,shots,&second);
    if (!have_first && !have_second) return 0;
    const struct pixel_cal_dat *latest=
        have_second && (!have_first || (int)(second.sequence-first.sequence)>0) ? &second : &first;
    CALL(0x10360facu,void *,void *,const void *,z72_u32)(
        words,latest->words,(1+shots/2)*sizeof(*words));
    return 1;
}

static int pixel_cal_load(unsigned shots,struct pixel_cal_target *points)
{
    unsigned index=pixel_cal_index(shots);
    z72_u32 words[PIXEL_CAL_WORDS];
    /* A valid inactive CFG is still authoritative. */
    if (!extension_settings_load_record(&cal_files[index],words,1+shots/2,cal_validators[index]) &&
        !pixel_cal_load_dat(index,shots,words)) return 0;
    if (!words[0]) return 0;
    if (points)
        CALL(0x10360facu,void *,void *,const void *,z72_u32)(points,words+1,shots*sizeof(*points));
    return 1;
}

static int pixel_cal_save(unsigned shots,const struct pixel_cal_target *points)
{
    if (z72_photo_powering_off()) return 0;
    unsigned index=pixel_cal_index(shots);
    z72_u32 words[PIXEL_CAL_WORDS],count=1+shots/2;
    /* Read binds the CFG and its backup to the current module volume. */
    extension_settings_load_record(&cal_files[index],words,count,cal_validators[index]);
    words[0]=points!=0;
    if (points)
        CALL(0x10360facu,void *,void *,const void *,z72_u32)(words+1,points,shots*sizeof(*points));
    else for (z72_u32 i=1;i<count;++i) words[i]=0;
    return !z72_photo_powering_off() &&
        extension_settings_save_record(&cal_files[index],words,count,cal_validators[index]);
}

static struct pixel_offset pixel_cal_nominal(unsigned grid,unsigned shots)
{
    struct pixel_alignment plan=pixel_nominal(grid,shots>=16 ? 2 : 1);
    struct pixel_offset nominal=pixel_nominal_offset(&plan);
    return (struct pixel_offset){nominal.x*(PIXEL_CAL_SHIFT_ONE/PIXEL_SHIFT_ONE),
                                 nominal.y*(PIXEL_CAL_SHIFT_ONE/PIXEL_SHIFT_ONE)};
}

static unsigned pixel_ratio(unsigned numerator,unsigned denominator)
{
    unsigned quotient=0;
    for (unsigned bit=1u<<16;bit;bit>>=1)
        if ((quotient|bit)*denominator<=numerator) quotient|=bit;
    return quotient;
}

static int pixel_cal_mean(int sum,unsigned count)
{
    int mean=(int)pixel_ratio(pixel_abs(sum)+count/2,count);
    return sum<0 ? -mean : mean;
}

static int pixel_cal_select_regions(const struct pixel_probe_fit *fit,unsigned rows,int dense,
                                    struct pixel_offset nominal,struct pixel_offset *result,
                                    struct pixel_cal_fit_counts *counts)
{
    struct pixel_offset offsets[PIXEL_CAL_REGIONS];
    unsigned regions=rows*PIXEL_PROBE_TILES;
    *counts=(struct pixel_cal_fit_counts){.regions=(unsigned char)regions};
    unsigned count=0;
    for (unsigned i=0;i<regions;++i) {
        const struct pixel_probe_fit *f=&fit[i];
        /* Normalize the region size and sampling density to the solver's
         * sample count and texture floor. */
        struct pixel_probe_fit normalized={
            (f->xx*rows)>>dense,(f->xy*rows)>>dense,(f->yy*rows)>>dense,
            (f->xd*rows)>>dense,(f->yd*rows)>>dense,
            (f->x*(int)rows)>>dense,(f->y*(int)rows)>>dense,(f->d*(int)rows)>>dense
        };
        struct pixel_offset offset;
        if (!pixel_fit_tile_scaled(&normalized,&offset,PIXEL_CAL_SHIFT_ONE)) continue;
        ++counts->fitted;
        if (pixel_near(offset,(struct pixel_offset){0,0},PIXEL_CAL_FIT_WINDOW)) offsets[count++]=offset;
    }
    counts->in_window=(unsigned char)count;
    /* Four tiles must agree to an eighth pixel on both axes. */
    unsigned best=0,best_distance=~0u;
    for (unsigned i=0;i<count;++i) {
        unsigned support=0,distance=0;
        for (unsigned j=0;j<count;++j) {
            if (!pixel_near(offsets[i],offsets[j],PIXEL_CAL_TOLERANCE)) continue;
            ++support;
            distance+=pixel_abs(offsets[i].x-offsets[j].x)+pixel_abs(offsets[i].y-offsets[j].y);
        }
        if (support>best || (support==best && distance<best_distance)) {
            *result=offsets[i];
            best=support;
            best_distance=distance;
        }
    }
    counts->agreeing=(unsigned char)best;
    if (best<4) return 0;
    struct pixel_offset sum={0,0},low=*result,high=*result;
    for (unsigned i=0;i<count;++i) {
        struct pixel_offset candidate=offsets[i];
        if (pixel_near(candidate,*result,PIXEL_CAL_TOLERANCE)) {
            sum.x+=candidate.x;
            sum.y+=candidate.y;
            if (candidate.x<low.x) low.x=candidate.x;
            if (candidate.x>high.x) high.x=candidate.x;
            if (candidate.y<low.y) low.y=candidate.y;
            if (candidate.y>high.y) high.y=candidate.y;
            continue;
        }
        unsigned support=0;
        for (unsigned j=0;j<count;++j) support+=pixel_near(candidate,offsets[j],PIXEL_CAL_TOLERANCE);
        if (support==best) return 0;
    }
    counts->spread_x=(unsigned char)(high.x-low.x);
    counts->spread_y=(unsigned char)(high.y-low.y);
    result->x=nominal.x+pixel_cal_mean(sum.x,best);
    result->y=nominal.y+pixel_cal_mean(sum.y,best);
    return 1;
}

static int pixel_cal_select_fit(const struct pixel_probe_fit *fit,unsigned rows,int dense,
                                struct pixel_offset nominal,struct pixel_offset *result,
                                struct pixel_cal_fit_counts *counts)
{
    /* In 32-shot light fitting, use the denser local measurements directly.
     * Full-height columns can pick up different motion from textured areas. */
    if (dense) return pixel_cal_select_regions(fit,rows,dense,nominal,result,counts);
    struct pixel_probe_fit columns[PIXEL_PROBE_TILES];
    for (unsigned x=0;x<PIXEL_PROBE_TILES;++x) {
        struct pixel_probe_fit *column=&columns[x];
        *column=fit[x];
        for (unsigned y=1;y<rows;++y) {
            const struct pixel_probe_fit *f=&fit[y*PIXEL_PROBE_TILES+x];
            column->xx+=f->xx;
            column->xy+=f->xy;
            column->yy+=f->yy;
            column->xd+=f->xd;
            column->yd+=f->yd;
            column->x+=f->x;
            column->y+=f->y;
            column->d+=f->d;
        }
    }
    return pixel_cal_select_regions(columns,1,0,nominal,result,counts) ||
        pixel_cal_select_regions(fit,rows,0,nominal,result,counts);
}

static z72_u32 pixel_cal_refreshed;
static unsigned pixel_cal_stop_reason;

static int pixel_cal_user_stopped(void)
{
    if (pixel_cal_stop_reason) return 1;
    if (z72_photo_powering_off()) pixel_cal_stop_reason=PIXEL_CAL_STOP_POWER;
    else if (BYTE(0xb1824f0cu)-1u<3u) pixel_cal_stop_reason=PIXEL_CAL_STOP_MENU;
    else if (BYTE(0xb1828174u)-1u<3u) pixel_cal_stop_reason=PIXEL_CAL_STOP_PLAYBACK;
    else if (WORD(0xb25519b8u)) pixel_cal_stop_reason=PIXEL_CAL_STOP_MOVIE;
    return pixel_cal_stop_reason!=PIXEL_CAL_STOP_NONE;
}

static int pixel_cal_stop_requested(void)
{
    /* Already closed RAW files remain readable during a display switch. */
    if (pixel_cal_user_stopped()) return 1;
    z72_u32 now=pixel_tick();
    if (now-pixel_cal_refreshed>=PIXEL_DISPLAY_REFRESH_MS) {
        pixel_cal_refresh_timers();
        pixel_cal_refreshed=now;
    }
    return 0;
}

#include "calibration_registration.h"

static int pixel_cal_drift(int end,z72_u32 elapsed,z72_u32 duration)
{
    /* The validated end shift bounds the quotient even for long exposures. */
    unsigned long long residual=(unsigned long long)pixel_abs(end)*elapsed+duration/2;
    int value=0;
    while (residual>=duration) {
        residual-=duration;
        ++value;
    }
    return end<0 ? -value : value;
}

static int pixel_cal_drift_usable(const struct pixel_cal_round *round)
{
    unsigned shots=round->shots;
    z72_u32 duration=round->times[shots]-round->times[0];
    if (!(round->raw_valid&(1ull<<shots)) || !duration) return 0;
    struct pixel_offset end=round->raw[shots],zero={0,0};
    if (pixel_near(end,zero,PIXEL_CAL_DRIFT_LIMIT)) return 1;

    /* A 32-shot round spans two grids. Use the second origin to corroborate
     * larger linear drift only when it used the same D7 target as the first. */
    unsigned middle=shots/2;
    if (shots!=32 || !pixel_near(end,zero,PIXEL_CAL_FIT_WINDOW) ||
        !(round->raw_valid&(1u<<middle)) ||
        round->targets[middle].x!=round->targets[0].x || round->targets[middle].y!=round->targets[0].y) return 0;
    z72_u32 elapsed=round->times[middle]-round->times[0];
    if (!elapsed || elapsed>=duration) return 0;
    struct pixel_offset expected={pixel_cal_drift(end.x,elapsed,duration),
                                  pixel_cal_drift(end.y,elapsed,duration)};
    return pixel_near(round->raw[middle],expected,PIXEL_CAL_TOLERANCE/2);
}

static int pixel_cal_read_fits(struct pixel_cal_round *round,unsigned char *input,unsigned short *raw,
                              struct pixel_cal_probe *reference,struct pixel_probe_fit *fit,unsigned rows)
{
    round->probed=1;
    round->light_filter=rows==PIXEL_CAL_FINE_ROWS;
    int dense=round->shots==32 && round->light_filter;
    round->probe_status[0]=pixel_cal_probe_source(&calibration_sources[0],input,raw,reference,0,
                                                 (struct pixel_offset){0,0},rows,dense);
    if (round->probe_status[0]) return -1;
    round->raw_valid=1;
    int usable=0;
    unsigned shots=round->shots;
    for (unsigned i=1;i<=shots && !pixel_cal_stop_requested();++i) {
        unsigned grid=pixel_cal_grid(i,shots),slot=i==shots ? i : grid;
        struct pixel_offset seed=pixel_cal_nominal(grid,shots);
        CALL(0x10361035u,void,void *,z72_u32)(fit,rows*PIXEL_PROBE_TILES*sizeof(*fit));
        round->probed|=1ull<<slot;
        round->probe_status[slot]=pixel_cal_probe_source(&calibration_sources[i],input,raw,reference,fit,seed,rows,dense);
        if (!round->probe_status[slot] &&
            pixel_cal_select_fit(fit,rows,dense,seed,&round->raw[slot],&round->counts[slot])) {
            round->raw_valid|=1ull<<slot;
            if (i<shots) ++usable;
        }
    }
    return pixel_cal_drift_usable(round) ? usable : -1;
}

static void pixel_cal_apply_drift(struct pixel_cal_round *round)
{
    unsigned shots=round->shots;
    struct pixel_offset end=round->raw[shots];
    z72_u32 duration=round->times[shots]-round->times[0];
    round->drift_valid=1;
    for (unsigned i=1;i<shots;++i) {
        unsigned grid=pixel_cal_grid(i,shots);
        if (!(round->raw_valid&(1u<<grid))) continue;
        z72_u32 elapsed=round->times[i]-round->times[0];
        round->positions[grid]=(struct pixel_offset){
            round->raw[grid].x-pixel_cal_drift(end.x,elapsed,duration),
            round->raw[grid].y-pixel_cal_drift(end.y,elapsed,duration)
        };
    }
}

static void pixel_cal_fill_missing(struct pixel_cal_round *round,const struct pixel_cal_round *strong)
{
    /* Each replacement position has already been corrected with its own end anchor. */
    for (unsigned grid=1;grid<round->shots;++grid) {
        unsigned bit=1u<<grid;
        if ((round->raw_valid&bit) || !(strong->raw_valid&bit)) continue;
        round->raw[grid]=strong->raw[grid];
        round->positions[grid]=strong->positions[grid];
        round->counts[grid]=strong->counts[grid];
        round->probe_status[grid]=strong->probe_status[grid];
        round->probed|=bit;
        round->raw_valid|=bit;
        round->strong_fallback|=bit;
    }
    round->fallback_end=strong->raw[round->shots];
}

static int pixel_cal_fit_light(const struct pixel_cal_round *round,unsigned slot)
{
    return round->light_filter && !(round->strong_fallback&(1ull<<slot));
}

static int pixel_cal_measure(struct pixel_cal_round *round)
{
    if (pixel_cal_stop_requested()) return 0;
    unsigned shots=round->shots;
    round->measurement_started=1;
    const struct pixel_nef_source *first=&calibration_sources[0];
    for (unsigned i=0;i<=shots;++i) {
        struct pixel_nef_source *source=&calibration_sources[i];
        if (pixel_cal_stop_requested()) {
            round->prepare_status=PIXEL_READ_CANCELLED;
            return 0;
        }
        round->prepare_status=pixel_nef_inspect(round->ids[i],source);
        if (round->prepare_status) return 0;
        if (i && (source->orientation!=first->orientation || source->path[0]!=first->path[0] ||
                   source->black[0]!=first->black[0] || source->black[1]!=first->black[1] ||
                   source->black[2]!=first->black[2])) {
            round->prepare_status=PIXEL_LAYOUT_ERROR;
            return 0;
        }
    }
    enum {
        REF_BYTES=PIXEL_PROBE_SAMPLES*PIXEL_PROBE_TILES*sizeof(struct pixel_cal_probe),
        RAW_BYTES=PIXEL_CAL_RAW_ROWS*PIXEL_RAW_WIDTH*sizeof(unsigned short),
        FIT_BYTES=PIXEL_CAL_REGIONS*sizeof(struct pixel_probe_fit),
        FIT_OFFSET=REF_BYTES+RAW_BYTES+PIXEL_CAL_INPUT_BYTES
    };
    _Static_assert(FIT_OFFSET%_Alignof(struct pixel_probe_fit)==0,"Calibration fit buffer alignment");
    _Static_assert((FIT_OFFSET+FIT_BYTES)%_Alignof(struct pixel_cal_round)==0,"Calibration round buffer alignment");
    unsigned ref_bytes=REF_BYTES<<(shots==32);
    struct z72_buffer storage={0};
    unsigned bytes=FIT_OFFSET-REF_BYTES+ref_bytes+FIT_BYTES+sizeof(*round);
    if (!z72_buffer_acquire(&storage,bytes,Z72_LOCAL_ONLY)) {
        round->prepare_status=PIXEL_MEMORY_ERROR;
        return 0;
    }
    struct pixel_cal_probe *reference=(void *)storage.data;
    unsigned short *raw=(unsigned short *)(storage.data+ref_bytes);
    unsigned char *input=(unsigned char *)raw+RAW_BYTES;
    struct pixel_probe_fit *fit=(struct pixel_probe_fit *)(input+PIXEL_CAL_INPUT_BYTES);
    struct pixel_cal_round *alternative=(struct pixel_cal_round *)((unsigned char *)fit+FIT_BYTES);
    *alternative=*round;
    unsigned rows=shots==32 ? PIXEL_CAL_FINE_ROWS : PIXEL_CAL_REGION_ROWS;
    int usable=pixel_cal_read_fits(round,input,raw,reference,fit,rows);
    if (usable>=0) pixel_cal_apply_drift(round);
    if (usable<(int)shots-1 && round->raw_valid && !pixel_cal_stop_requested()) {
        unsigned other_rows=shots==32 ? PIXEL_CAL_REGION_ROWS : PIXEL_CAL_FINE_ROWS;
        int other=pixel_cal_read_fits(alternative,input,raw,reference,fit,other_rows);
        if (other>=0 && !pixel_cal_stop_requested()) {
            pixel_cal_apply_drift(alternative);
            if (shots==32 && usable>=0) pixel_cal_fill_missing(round,alternative);
            else if (other>usable) *round=*alternative;
        }
    }
    z72_buffer_release(&storage);
    return round->drift_valid && round->raw_valid==(1ull<<(shots+1))-1u;
}

static int pixel_cal_trim_x(const struct pixel_cal_round *round,unsigned grid,int nominal,int error)
{
    enum { X_STEP=(PIXEL_CAL_SHIFT_ONE+PIXEL_CAL_D7_X_PER_PIXEL/2)/PIXEL_CAL_D7_X_PER_PIXEL };
    if (round->shots!=32 || !pixel_cal_fit_light(round,grid) || round==pixel_cal_rounds ||
        pixel_abs(error)<PIXEL_CAL_TOLERANCE-X_STEP) return 0;

    const struct pixel_cal_round *prior=round-1;
    struct pixel_cal_target target=round->targets[grid];
    if (!prior->drift_valid || !pixel_cal_fit_light(prior,grid) || !(prior->raw_valid&(1u<<grid)) ||
        prior->targets[grid].x!=target.x || prior->targets[grid].y!=target.y) return 0;
    int earlier=prior->positions[grid].x-nominal;
    if (pixel_abs(earlier)<(X_STEP+1)/2 || (earlier<0)!=(error<0)) return 0;

    /* Keep one D7 step of margin when two comparable rounds agree on direction. */
    if (error<0) return target.x>PIXEL_CAL_D7_MIN ? -1 : 0;
    return target.x<PIXEL_CAL_D7_X_MAX ? 1 : 0;
}

static int pixel_cal_axis_adjust(const struct pixel_cal_round *round,unsigned grid,
                                 struct pixel_offset nominal,int vertical)
{
    struct pixel_cal_target target=round->targets[grid];
    int command=vertical ? target.y : target.x;
    int error=vertical ? nominal.y-round->positions[grid].y : round->positions[grid].x-nominal.x;
    if (pixel_abs(error)<=PIXEL_CAL_TOLERANCE)
        return vertical ? 0 : pixel_cal_trim_x(round,grid,nominal.x,error);
    /* Look for the nearest verified crossing even if the last round reused this command. */
    int bracket=0;
    int repeated[2];
    unsigned repeats=0;
    int light=pixel_cal_fit_light(round,grid);
    for (const struct pixel_cal_round *prior=round;prior!=pixel_cal_rounds;) {
        --prior;
        if (!prior->drift_valid || !(prior->raw_valid&(1u<<grid)) || pixel_cal_fit_light(prior,grid)!=light) continue;
        struct pixel_cal_target candidate=prior->targets[grid];
        if (vertical ? candidate.x!=target.x : candidate.y!=target.y) continue;
        int delta=(vertical ? candidate.y : candidate.x)-command;
        int earlier=vertical ? nominal.y-prior->positions[grid].y : prior->positions[grid].x-nominal.x;
        if (!delta) {
            if (repeats<2) repeated[repeats++]=earlier;
            continue;
        }
        if ((delta<0)!=(error<0) || (bracket && pixel_abs(delta)>=pixel_abs(bracket))) continue;
        if (pixel_abs(earlier)>PIXEL_CAL_TOLERANCE && (earlier<0)!=(error<0)) bracket=delta;
    }
    /* A single late outlier should not override two same-command measurements. */
    if (repeats==2) {
        int low=repeated[0]<repeated[1] ? repeated[0] : repeated[1];
        int high=repeated[0]>repeated[1] ? repeated[0] : repeated[1];
        int median=error<low ? low : error>high ? high : error;
        if (pixel_abs(median)<=PIXEL_CAL_TOLERANCE || (median<0)!=(error<0)) return 0;
        error=median;
    }
    unsigned units_per_pixel=vertical ? 18 : PIXEL_CAL_D7_X_PER_PIXEL;
    int upper=vertical ? PIXEL_CAL_D7_Y_MAX : PIXEL_CAL_D7_X_MAX;
    int units=(int)((pixel_abs(error)*units_per_pixel+PIXEL_CAL_SHIFT_ONE/2)/PIXEL_CAL_SHIFT_ONE);
    /* A full correction just outside tolerance can overshoot the opposite
     * edge in a 32-shot round. Leave margin without changing verification. */
    if (round->shots==32 && pixel_abs(error)<=PIXEL_CAL_TOLERANCE*3/2) units=(units+1)/2;
    int step=error<0 ? -units : units;
    if (bracket) step=bracket/2;
    if (step>PIXEL_CAL_STEP_MAX) step=PIXEL_CAL_STEP_MAX;
    if (step< -PIXEL_CAL_STEP_MAX) step=-PIXEL_CAL_STEP_MAX;
    if (command+step>upper) return upper-command;
    if (command+step<PIXEL_CAL_D7_MIN) return PIXEL_CAL_D7_MIN-command;
    return step;
}

static void pixel_cal_adjust_targets(struct pixel_cal_round *round,struct pixel_cal_target *points)
{
    if (!round->drift_valid) return;
    for (unsigned i=1;i<round->shots;++i) {
        unsigned bit=1u<<i;
        if (!(round->raw_valid&bit)) continue;
        struct pixel_offset nominal=pixel_cal_nominal(i,round->shots);
        int x=pixel_cal_axis_adjust(round,i,nominal,0);
        int y=pixel_cal_axis_adjust(round,i,nominal,1);
        round->adjustments[i]=(struct pixel_cal_target){(signed char)x,(signed char)y};
        round->adjustment_valid|=bit;
        points[i].x+=x;
        points[i].y+=y;
    }
}

static int pixel_cal_verify(const struct pixel_cal_round *round)
{
    for (unsigned i=1;i<round->shots;++i) {
        struct pixel_offset ideal=pixel_cal_nominal(i,round->shots);
        if (!pixel_near(ideal,round->positions[i],PIXEL_CAL_TOLERANCE)) return 0;
    }
    return 1;
}

#define TRACE_DIR "PC000000"
#include "calibration_csv.h"
#undef TRACE_DIR

static void pixel_cal_csv_value(struct trace_csv *csv,int value,int pixels)
{
    trace_csv_char(csv,',');
    if (value<0) trace_csv_char(csv,'-');
    unsigned magnitude=pixel_abs(value);
    trace_csv_uint(csv,pixels ? magnitude/PIXEL_CAL_SHIFT_ONE : magnitude);
    if (pixels) {
        trace_csv_char(csv,'.');
        unsigned fraction=(magnitude%PIXEL_CAL_SHIFT_ONE)*(1000000u/PIXEL_CAL_SHIFT_ONE);
        char digits[6];
        for (unsigned i=sizeof(digits);i--;) {
            digits[i]=(char)('0'+fraction%10u);
            fraction/=10u;
        }
        for (unsigned i=0;i<sizeof(digits);++i) trace_csv_char(csv,digits[i]);
    }
}

static void pixel_cal_csv_offset(struct trace_csv *csv,struct pixel_offset value)
{
    pixel_cal_csv_value(csv,value.x,1);
    pixel_cal_csv_value(csv,value.y,1);
}

static void pixel_cal_csv_path(struct trace_csv *csv,z72_u32 id)
{
    char path[96];
    trace_csv_text(csv,",\"");
    if (id && pixel_nef_path(id,path)) {
        for (const char *s=path;*s;++s) {
            if (*s=='"') trace_csv_char(csv,'"');
            trace_csv_char(csv,*s);
        }
    }
    trace_csv_char(csv,'"');
}

static int pixel_cal_export(unsigned result,unsigned delay,unsigned restore_pending)
{
    static const char *const results[]={
        [PIXEL_CAL_SAVED]="saved", [PIXEL_CAL_CAPTURE_FAILED]="capture_failed",
        [PIXEL_CAL_FIT_FAILED]="fit_failed", [PIXEL_CAL_VERIFY_FAILED]="verify_failed",
        [PIXEL_CAL_CARD_FAILED]="profile_save_failed", [PIXEL_CAL_CANCELLED]="cancelled",
        [PIXEL_CAL_RESTORE_FAILED]="settings_restore_failed"
    };
    static const char *const stops[]={"", "menu", "playback", "movie", "power_off"};
    static const char *const stages[]={
        [PIXEL_CAL_WAIT_FRAME]="wait_ready", [PIXEL_CAL_SEND_D7]="d7_dispatch",
        [PIXEL_CAL_WAIT_D7]="d7_settle", [PIXEL_CAL_RELEASE]="release",
        [PIXEL_CAL_FILE_ID]="file_id"
    };
    static const char *const vr_restore[]={"", "pending", "restored", "failed"};
    struct trace_csv csv;
    char temp[sizeof(trace_export_path)];
    if (!trace_csv_open(&csv,temp)) return 0;
    trace_csv_text(&csv,"round,shot,grid,nef,dcf_id,elapsed_ms,d7_x,d7_y,ideal_x_px,ideal_y_px,"
        "raw_x_px,raw_y_px,measured_x_px,measured_y_px,error_x_px,error_y_px,"
        "sample_result,run_result,start_delay_s,fit_tiles,window_tiles,agree_tiles,"
        "probe_status,prepare_status,stop_reason,round_restore_mask,final_restore_mask,fit_regions,"
        "adjust_d7_x,adjust_d7_y,spread_x_px,spread_y_px,capture_stage,capture_status,vr_restore,fit_filter,mode_shots,"
        "fallback_drift_x_px,fallback_drift_y_px\r\n");
    for (unsigned r=0;r<PIXEL_CAL_ROUNDS && pixel_cal_rounds[r].shots && !csv.failed;++r) {
        const struct pixel_cal_round *round=&pixel_cal_rounds[r];
        unsigned shots=round->shots;
        for (unsigned i=0;i<=shots && !csv.failed;++i) {
            unsigned grid=pixel_cal_grid(i,shots);
            unsigned closing=i==shots,slot=closing ? i : grid;
            z72_u32 id=round->ids[i];
            struct pixel_offset ideal=pixel_cal_nominal(grid,shots);
            trace_csv_uint(&csv,r+1);
            const unsigned index[]={i+1,grid+1};
            trace_csv_fields(&csv,index,2);
            pixel_cal_csv_path(&csv,id);
            if (id) {
                const unsigned captured[]={id,round->times[i]-round->times[0]};
                trace_csv_fields(&csv,captured,2);
            } else trace_csv_text(&csv,",,");
            if (round->commanded&(1ull<<i)) {
                pixel_cal_csv_value(&csv,round->targets[grid].x,0);
                pixel_cal_csv_value(&csv,round->targets[grid].y,0);
            } else trace_csv_text(&csv,",,");
            pixel_cal_csv_offset(&csv,ideal);
            int raw_valid=(round->raw_valid&(1ull<<slot))!=0;
            if (raw_valid) pixel_cal_csv_offset(&csv,round->raw[slot]);
            else trace_csv_text(&csv,",,");
            int probed=(round->probed&(1ull<<slot))!=0;
            const char *sample="not_captured";
            if (id) {
                unsigned status=round->probe_status[slot];
                if (!probed) sample="not_probed";
                else if (status==PIXEL_READ_CANCELLED) sample="probe_cancelled";
                else sample=status ? "read_failed" : "no_fit";
            }
            if (raw_valid && (!i || (!closing && round->drift_valid))) {
                struct pixel_offset position=round->positions[grid];
                pixel_cal_csv_offset(&csv,position);
                pixel_cal_csv_offset(&csv,(struct pixel_offset){position.x-ideal.x,position.y-ideal.y});
                sample=!i ? "reference" : "measured";
                if (i && !pixel_near(ideal,position,PIXEL_CAL_TOLERANCE)) sample="out_of_tolerance";
            } else {
                trace_csv_text(&csv,",,,,");
                if (raw_valid)
                    sample=closing ? (round->drift_valid ? "drift_anchor" : "drift_unusable") : "raw_only";
            }
            trace_csv_char(&csv,',');
            trace_csv_text(&csv,sample);
            trace_csv_char(&csv,',');
            trace_csv_text(&csv,results[result]);
            trace_csv_char(&csv,',');
            trace_csv_uint(&csv,delay);
            if (i && probed && !round->probe_status[slot]) {
                struct pixel_cal_fit_counts counts=round->counts[slot];
                const unsigned tiles[]={counts.fitted,counts.in_window,counts.agreeing};
                trace_csv_fields(&csv,tiles,3);
            } else trace_csv_text(&csv,",,,");
            trace_csv_char(&csv,',');
            if (probed) trace_csv_uint(&csv,round->probe_status[slot]);
            trace_csv_char(&csv,',');
            if (round->measurement_started) trace_csv_uint(&csv,round->prepare_status);
            trace_csv_char(&csv,',');
            trace_csv_text(&csv,stops[pixel_cal_stop_reason]);
            const unsigned masks[]={round->restore_pending,restore_pending};
            trace_csv_fields(&csv,masks,2);
            trace_csv_char(&csv,',');
            if (round->counts[slot].regions) trace_csv_uint(&csv,round->counts[slot].regions);
            if (!closing && (round->adjustment_valid&(1u<<grid))) {
                pixel_cal_csv_value(&csv,round->adjustments[grid].x,0);
                pixel_cal_csv_value(&csv,round->adjustments[grid].y,0);
            } else trace_csv_text(&csv,",,");
            if (i && raw_valid) {
                struct pixel_cal_fit_counts counts=round->counts[slot];
                pixel_cal_csv_offset(&csv,(struct pixel_offset){counts.spread_x,counts.spread_y});
            } else trace_csv_text(&csv,",,");
            trace_csv_char(&csv,',');
            if (round->failed_shot==i+1) trace_csv_text(&csv,stages[round->capture_stage]);
            trace_csv_char(&csv,',');
            if (round->failed_shot==i+1 && round->capture_status) trace_csv_uint(&csv,round->capture_status);
            trace_csv_char(&csv,',');
            trace_csv_text(&csv,vr_restore[round->vr_restore]);
            trace_csv_char(&csv,',');
            if (probed) trace_csv_text(&csv,pixel_cal_fit_light(round,slot) ? "light" : "strong");
            trace_csv_char(&csv,',');
            trace_csv_uint(&csv,shots);
            if (round->strong_fallback&(1ull<<slot)) pixel_cal_csv_offset(&csv,round->fallback_end);
            else trace_csv_text(&csv,",,");
            trace_csv_text(&csv,"\r\n");
        }
    }
    return trace_csv_finish(&csv,temp);
}
