/* SPDX-License-Identifier: MIT */
#include "sound.h"
#include "diagnostics.h"

static z72_u32 settings;
static z72_u32 startup_clip,startup_ready_clip;
static int startup_recorded;
static struct sound_preload_timing startup_wav;
static int valid(z72_u32 v)
{
    return (v&15u)<=SOUND_CLIP_COUNT && ((v>>4)&15u)<SOUND_BURST_MODE_COUNT &&
           (v>>8)>=1 && (v>>8)<=SOUND_VOLUME_MAX;
}
static struct extension_settings_file file=Z72_EXTENSION_SETTINGS("SOUNDDEV",0x31444e53u,valid);

static int restore(const z72_u32 *words,z72_u32 count)
{
    (void)count;
    z72_u32 value=words[0],clip=value&15u;
    if (clip && file.drive && !sound_available(clip) && !sound_unavailable(clip) &&
        !sound_load_clip(file.drive,clip,startup_recorded ? 0 : &startup_wav) && !sound_unavailable(clip))
        return 0;
    __atomic_store_n(&settings,value,__ATOMIC_RELEASE);
    if (!startup_recorded) {
        startup_clip=clip;
        startup_ready_clip=sound_available(clip) ? clip : 0;
        startup_recorded=1;
    }
    return 1;
}

static const z72_u32 defaults[]={(SOUND_VOLUME_MAX<<8)|(SOUND_BURST_RESTART<<4)};
const struct extension_settings_profile sound_settings_profiles[]={
    {.file=&file,.defaults=defaults,.count=1,.restore=restore},
    {0},
};

z72_u32 sound_setting(enum sound_setting field)
{
    z72_u32 value=(__atomic_load_n(&settings,__ATOMIC_ACQUIRE)>>(4u*field))&15u;
    return field==SOUND_FILE && !sound_available(value) ? 0 : value;
}

int sound_save(enum sound_setting field,z72_u32 value)
{
    if (value>15u || (field==SOUND_FILE && value && !sound_load_clip(file.drive,value,0))) return 0;
    z72_u32 current=__atomic_load_n(&settings,__ATOMIC_ACQUIRE),shift=4u*field;
    z72_u32 updated=(current&~(15u<<shift))|(value<<shift);
    if (!extension_settings_save(&file,updated)) return 0;
    __atomic_store_n(&settings,updated,__ATOMIC_RELEASE);
    return 1;
}

static void collect_startup(struct z72_diagnostic_log *log)
{
    z72_diagnostics_u32(log,"configured_clip",startup_clip);
    z72_diagnostics_u32(log,"preloaded_clip",startup_ready_clip);
    z72_diagnostics_u32(log,"wav_open_attempts",startup_wav.attempts);
    z72_diagnostics_u32(log,"wav_read_ms",startup_wav.read_ms);
}

const struct z72_diagnostics_source sound_diagnostics={"shutter_sound_startup",collect_startup};
