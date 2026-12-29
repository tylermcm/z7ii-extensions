/* SPDX-License-Identifier: MIT */
#include "photo_af.h"
#include "setup_switch.h"

typedef z72_u32 u32;
#define CALL Z72_SWITCH_CALL
enum { AREA=0x56c, WIDE_SUBJECT=0x58a, AUTO_SUBJECT=0x58b, PINPOINT=0, SINGLE=1, DYNAMIC=2,
       SUBJECT_TRACKING=13, SLOT_SETTLE_MS=300 };

struct own_area { u32 slot,area,wide,automatic; };
/* own is given back when the button is released. owed belongs to the regular
 * modes and waits until the mode dial comes back from U1, U2 or U3. */
static struct own_area own,owed;
static u32 borrowed,owing,last_slot,slot_moving,slot_changed,busy;
static u32 clock_ms(void) { return CALL(0x1062e59du,u32,void)(); }

static u32 property(u32 id) { return CALL(0x1063c7d5u,u32,u32)(id); }
static int set_property(u32 id,u32 value)
{
    if (property(id)!=value) CALL(0x1063c7e1u,u32,u32,u32)(id,value);
    return property(id)==value;
}

/* P, S, A and M share one set of settings. U1, U2 and U3 have their own. */
static u32 dial_slot(void)
{
    u32 mode=property(0);
    return mode>=7u && mode<=9u ? mode-6u : 0u;
}

/* The dial position and the settings behind it can change on different passes. */
static int dial_settled(u32 slot)
{
    if (slot!=last_slot) return 0;
    if (slot_moving && clock_ms()-slot_changed>=SLOT_SETTLE_MS) slot_moving=0;
    return !slot_moving;
}

int z72_photo_af_borrowed(void) { return __atomic_load_n(&borrowed,__ATOMIC_ACQUIRE)!=0; }
int z72_photo_af_temporary(void) { return z72_photo_af_borrowed() || (owing && !dial_slot()); }
z72_u32 z72_photo_af_owner_bank(void)
{
    u32 bank=z72_af_bank();
    return bank==Z72_AF_PHOTO && z72_photo_af_temporary() ? Z72_AF_SWITCHING : bank;
}
static void end_borrow(void) { __atomic_store_n(&borrowed,0,__ATOMIC_RELEASE); }

/* The camera reloads the saved area of a U mode by itself. */
static void owe(void)
{
    if (!borrowed || own.slot) return;
    owed=own;
    owing=1;
}

void z72_photo_af_borrow_keep(void)
{
    /* A choice made in a U mode says nothing about the regular modes. */
    if (dial_slot()) owe();
    else owing=0;
    end_borrow();
}

/* Live view and the menus can run on different tasks. */
static int lock(void) { return !__atomic_exchange_n(&busy,1,__ATOMIC_ACQUIRE); }
static void unlock(void) { __atomic_store_n(&busy,0,__ATOMIC_RELEASE); }

static int restore(const struct own_area *saved)
{
    u32 area=saved->area;
    /* These two depend on the focus mode, which may have changed meanwhile. */
    if ((area==PINPOINT && CALL(0x10580591u,u32,u32,u32)(0x45,0)) ||
        (area==DYNAMIC && CALL(0x10580591u,u32,u32,u32)(0x46,0))) area=SINGLE;
    return set_property(AREA,area) & set_property(WIDE_SUBJECT,saved->wide) &
           set_property(AUTO_SUBJECT,saved->automatic);
}

static int give_back(void)
{
    if (!borrowed) return 1;
    if (dial_slot()!=own.slot || z72_af_bank()!=Z72_AF_PHOTO || !restore(&own)) return 0;
    end_borrow();
    z72_photo_af_sync_icon();
    return 1;
}

int z72_photo_af_give_back(void)
{
    if (!lock()) return 0;
    int done=give_back();
    unlock();
    return done;
}

static enum z72_photo_af_borrow borrow(u32 target)
{
    if (!target || target>Z72_AF_NATIVE || z72_af_bank()!=Z72_AF_PHOTO) return Z72_AF_BORROW_NO;
    u32 slot=dial_slot();
    if (!borrowed) {
        if (!dial_settled(slot) || (owing && !slot)) return Z72_AF_BORROW_WAIT;
        u32 now=z72_photo_af_current();
        /* Subject tracking drives the native reticle and cannot be suspended. */
        if (!now || now==SUBJECT_TRACKING) return Z72_AF_BORROW_NO;
        own=(struct own_area){slot,property(AREA),property(WIDE_SUBJECT),property(AUTO_SUBJECT)};
        __atomic_store_n(&borrowed,1,__ATOMIC_RELEASE);
    } else if (slot!=own.slot) return Z72_AF_BORROW_WAIT;
    /* Its owner suspends an extension area on its own next pass. */
    if (z72_photo_af_selected_target()) return Z72_AF_BORROW_WAIT;
    if (z72_photo_af_current()!=target &&
        (!z72_photo_af_select_native(target) || z72_photo_af_current()!=target)) return Z72_AF_BORROW_NO;
    z72_photo_af_sync_icon();
    return Z72_AF_BORROW_READY;
}

enum z72_photo_af_borrow z72_photo_af_borrow(u32 target)
{
    if (!lock()) return Z72_AF_BORROW_WAIT;
    enum z72_photo_af_borrow result=borrow(target);
    unlock();
    return result;
}

void z72_photo_af_borrow_update(int idle)
{
    if (z72_af_bank()!=Z72_AF_PHOTO || !lock()) return;
    u32 slot=dial_slot();
    if (slot!=last_slot) {
        last_slot=slot;
        slot_moving=1;
        slot_changed=clock_ms();
    }
    if (borrowed && slot!=own.slot) {
        owe();
        end_borrow();
    }
    if (idle && owing && !slot && !borrowed && dial_settled(slot) && restore(&owed)) {
        owing=0;
        z72_photo_af_sync_icon();
    }
    unlock();
}

void z72_photo_af_borrow_menu(void)
{
    if (z72_photo_af_borrowed()) (void)z72_photo_af_give_back();
    z72_photo_af_borrow_update(1);
}
