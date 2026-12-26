/* SPDX-License-Identifier: MIT */
#include "teleconverter.h"
#include "photo_capture_state.h"
#include "user_settings.h"
#include "../photo_xpan/xpan.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

/* Waking from standby seems to start the module anew, which restores the
 * factor saved in the menu. One chosen with a button is kept in a file of its
 * own, together with the dial position. The menu file and the files of U1 to
 * U3 stay as they are. Custom DISP keeps its last page in the same way. */
enum { WAIT_MS=400, TRIES=2, SLOT_SHIFT=4, FACTOR_MASK=15, SLOTS=4 };

/* The factor plus one and the dial position. Zero: the saved factor counts. */
static int valid(u32 word)
{
    return !word || ((word&FACTOR_MASK)-1u<TELE_CHOICES && (word>>SLOT_SHIFT)<SLOTS);
}
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("TELELAST",0x314c5444u,valid);
static u32 on_card,wanted,changed,tries;
static int starting;

static u32 clock_ms(void) { return CALL(0x1062e59du,u32,void)(); }

/* Every change waits again, so quick presses end in one write. */
static void want(u32 word)
{
    wanted=word;
    changed=clock_ms();
    tries=word==on_card ? 0 : TRIES;
}

/* A full or locked card gets no more than the two tries of one change. */
static void store(void)
{
    --tries;
    if (extension_settings_save(&config,wanted)) {
        on_card=wanted;
        tries=0;
    }
    changed=clock_ms();
}

void tele_last_load(void)
{
    const int word=extension_settings_select(&config);
    on_card=word>0 ? (u32)word : 0;
    starting=1;
}

/* The first restore belongs to the start, later ones to turns of the dial. */
u32 tele_last_restore(u32 saved)
{
    const int resume=starting && on_card && on_card>>SLOT_SHIFT==z72_user_settings_slot();
    starting=0;
    if (resume) return (on_card&FACTOR_MASK)-1u;
    want(0);
    return saved;
}

void tele_last_pressed(u32 factor)
{
    want((factor+1u)|(z72_user_settings_slot()<<SLOT_SHIFT));
}

/* The camera can be turned off from the menu, so do not leave this for later. */
void tele_last_forget(void)
{
    starting=0;
    want(0);
    if (tries) store();
}

/* After a live pass. Card files are written on the GUI task only, and never
 * while a photo is taken or written. */
void tele_last_update(void)
{
    if (!tries || clock_ms()-changed<WAIT_MS || !z72_f2_photo_context() || z72_photo_powering_off() ||
        !z72_photo_capture_idle() || !z72_xpan_photos_finished() || CALL(0x106355a1u,u32,void)()) return;
    store();
}
