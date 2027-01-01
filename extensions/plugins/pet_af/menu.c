/* SPDX-License-Identifier: MIT */
#include "pet.h"
#include "af_mode.h"
#include "subject_af_face.h"
#include "photo_menu.h"
#include "extension_settings.h"
#include "setup_switch.h"

typedef z72_u32 u32;
enum { LBL_TITLE, LBL_OFF, LBL_ON, LBL_COUNT };
enum { PET_MODE_ID = 0x3652u, STATUS_SLOT = 268u };

struct pet_choice_page {
    u32 header[6], title[24], rows[2][7], maps[2];
    u32 events[2][ROTATION_EVENTS][4], callbacks[5];
};

static struct pet_choice_page mode_page;
static u32 first_label;
/* Gen4 uses a single On/Off bit in each bank. Keep the epoch in the high bits. */
static u32 mode_state[2];
static u32 edit_bank;
static z72_open_setup_choice open_choice;
static const struct z72_feature_setup pet_menu;

/* Both legacy Cat (1) and Dog (2) mean On for the unified model. */
static int valid(u32 value) { return value <= 2u; }
static struct extension_settings_file config[] = {
    Z72_EXTENSION_SETTINGS("PETMODE", 0x314d5450u, valid),
    Z72_EXTENSION_SETTINGS("PETMOV", 0x31565450u, valid),
};

u32 pet_af_enabled_epoch(void)
{
    u32 bank = z72_af_bank();
    if (bank > Z72_AF_MOVIE) return 0;
    u32 route=z72_subject_af_face_epoch(Z72_FACE_ANIMALS);
    if (route) return route;
    u32 state = __atomic_load_n(&mode_state[bank], __ATOMIC_ACQUIRE);
    return (state & 3u) ? state : 0u;
}

u32 pet_af_mode(void)
{
    return pet_af_enabled_epoch() & 3u;
}

static u32 mode(u32 bank)
{
    return __atomic_load_n(&mode_state[bank], __ATOMIC_ACQUIRE) & 3u;
}

static void set_mode_state(u32 bank, u32 value)
{
    value = value ? PET_AF_ON : PET_AF_OFF;
    u32 cur = __atomic_load_n(&mode_state[bank], __ATOMIC_ACQUIRE);
    if ((cur & 3u) == value) return;
    u32 next = (((cur >> 2) + 1u) << 2) | (value & 3u);
    __atomic_store_n(&mode_state[bank], next, __ATOMIC_RELEASE);
}

static void apply_photo(const u32 *words, u32 count)
{
    (void)count;
    set_mode_state(Z72_AF_PHOTO, words[0]);
}

static void apply_movie(const u32 *words, u32 count)
{
    (void)count;
    set_mode_state(Z72_AF_MOVIE, words[0]);
}

static const u32 defaults[] = {0};
static const struct extension_settings_profile profiles[] = {
    {.file = &config[Z72_AF_PHOTO], .defaults = defaults, .count = 1, .apply = apply_photo},
    {.file = &config[Z72_AF_MOVIE], .defaults = defaults, .count = 1, .apply = apply_movie},
    {0},
};

static u32 status(void) { return mode(Z72_AF_PHOTO) ? 0xd2u : 0xd1u; }
static u32 movie_status(void) { return mode(Z72_AF_MOVIE) ? 0xd2u : 0xd1u; }

static u32 status_text_slot(void)
{
    static const char *const texts[2] = {"OFF", "ON"};
    if (!Z72_SWITCH_WORD(0xb20287b8u + 12u * STATUS_SLOT)) return 0u;
    Z72_SWITCH_CALL(0x10636a07u, void, const char *, u32, u32)(texts[mode(Z72_AF_PHOTO)], STATUS_SLOT, 2);
    return STATUS_SLOT;
}

static void init(const u32 *page)
{
    setup_switch_page_init(page, first_label + LBL_TITLE, PET_MODE_ID + mode(edit_bank));
}

static u32 open(u32 a, u32 b, u32 c, u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    if (!z72_setup_menu_can_open()) return 1;
    edit_bank = Z72_AF_PHOTO;
    return open_choice(mode_page.header, mode_page.callbacks);
}

static u32 open_movie(u32 a, u32 b, u32 c, u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    if (!z72_setup_menu_can_open()) return 1;
    edit_bank = Z72_AF_MOVIE;
    return open_choice(mode_page.header, mode_page.callbacks);
}

static u32 save(u32 value)
{
    if (!extension_settings_save(&config[edit_bank], value)) return 1;
    z72_photo_menu_refresh_status(&pet_menu);
    return 0;
}

static u32 choose_off(u32 a, u32 b, u32 c, u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save(PET_AF_OFF);
}

static u32 choose_on(u32 a, u32 b, u32 c, u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save(PET_AF_ON);
}

static struct z72_menu_page bind_page(u32 text, z72_open_setup_choice opener)
{
    const u32 *stock = (const void *)0xb18545fcu;
    const z72_menu_callback actions[2] = {choose_off, choose_on};
    void (*copy)(void *, const void *, u32) = Z72_SWITCH_CALL(0x10360facu, void, void *, const void *, u32);
    first_label = text;
    open_choice = opener;

    const u32 *stock_title = (const u32 *)stock[2];
    const u32 *stock_rows = (const u32 *)stock[3];
    const u32 *stock_events = (const u32 *)Z72_SWITCH_WORD(stock[4]);

    copy(mode_page.header, stock, sizeof(mode_page.header));
    copy(mode_page.title, stock_title, sizeof(mode_page.title));
    copy(mode_page.callbacks, (const void *)0x10969c14u, sizeof(mode_page.callbacks));

    mode_page.title[0] = first_label + LBL_TITLE;
    mode_page.title[1] = 1;
    mode_page.header[1] = 0x1187c510u;
    mode_page.header[2] = (u32)mode_page.title;
    mode_page.header[3] = (u32)mode_page.rows;
    mode_page.header[4] = (u32)mode_page.maps;
    mode_page.header[5] = (2u << 16) | 2u;
    mode_page.callbacks[0] = (u32)init;

    /* Per-row event tables preserving stock OK close/return action. */
    for (u32 row = 0; row < 2u; ++row) {
        for (u32 col = 0; col < 7u; ++col) mode_page.rows[row][col] = stock_rows[col];
        mode_page.rows[row][0] = first_label + LBL_OFF + row;
        mode_page.rows[row][1] = mode_page.rows[row][2] = 0xffffu;
        mode_page.rows[row][6] = PET_MODE_ID + row;
        mode_page.maps[row] = (u32)mode_page.events[row];
        copy(mode_page.events[row], stock_events, sizeof(mode_page.events[row]));
        for (u32 i = 0; i < ROTATION_EVENTS; ++i) {
            u32 *entry = mode_page.events[row][i];
            if (entry[0] == 0x257 || entry[0] == 0x25c || entry[0] == 0x27d)
                entry[1] = (u32)actions[row];
            if (entry[0] == 0x252 || entry[0] == 0x27f) {
                entry[1] = entry[2] = 0;
                entry[3] = 0x430u;
            }
        }
    }
    return (struct z72_menu_page){mode_page.header, mode_page.callbacks};
}

static const unsigned short *label(u32 language, u32 offset)
{
    static const unsigned short *const labels[][LBL_COUNT] = {
        {u"Enhanced animal detection", u"Off", u"On"},
        {u"增强动物识别", u"关", u"开"},
        {u"增強動物辨識", u"關", u"開"},
    };
    return labels[language][offset];
}

static const struct z72_feature_setup movie_menu = {
    .open = open_movie, .value = movie_status,
};

static const struct z72_feature_setup pet_menu = {
    .group = Z72_PHOTO_GROUP, .movie = &movie_menu,
    .label_count = LBL_COUNT,
    .label = label,
    .open = open,
    .value = status,
    .bind_page = bind_page,
    .value_text_slot = status_text_slot,
    .help_text={
        u"Choose which animals to enhance\nwhen using an animal-detection\nAF area.",
        u"使用支持动物识别的 AF 区域时，\n选择要增强识别的动物类型。",
        u"使用支援動物辨識的 AF 區域時，\n選擇要增強辨識的動物類型。",
    }
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_pet_af = {
    .setup = &pet_menu,
    .settings_profiles = profiles,
    .prepare_hooks = pet_af_ready,
    .install_hooks = pet_af_install,
    .diagnostics = &pet_af_diagnostics,
};
