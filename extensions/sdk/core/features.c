/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "extension_settings.h"
#include "setup_switch.h"
#include "movie_options.h"
#include "feature_labels.h"
#include "menu_placement.h"
#include "native_code_images.h"
#include "menu_help.h"
#include "value_pictures.h"

int z72_features_prepare_hooks(void)
{
    z72_u32 label=Z72_FIRST_FEATURE_LABEL,icon=Z72_FACTORY_ICON_COUNT;
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        if (feature->resources) {
            const struct z72_menu_resources *r=feature->resources;
            if (r->bind) r->bind(label+(feature->setup ? (feature->setup->label_count ? feature->setup->label_count : 1u) : 0u),icon);
            icon+=r->icons;
        }
        label+=z72_feature_label_count(i);
    }
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[z72_feature_start_order[i]];
        if (feature->prepare_hooks && !feature->prepare_hooks()) return 0;
    }
    /* Value pictures follow every feature's icons, as feature_labels.c copies
     * them; the code images come last and keep their share of the limit. */
    z72_u32 limit=z72_feature_icon_limit(),reserve=z72_code_images_reserve(limit>icon ? limit-icon : 0);
    z72_value_pictures_bind(icon,limit>reserve ? limit-reserve : 0);
    z72_value_picture_id(Z72_PICTURE_32); /* Keeps a place: the N-Log page has no text for 32 GiB. */
    z72_code_images_set_base(icon+z72_value_picture_resources.icons);
    return 1;
}

void z72_features_install_hooks(void)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[z72_feature_start_order[i]];
        if (feature->install_hooks) feature->install_hooks();
    }
}

void z72_features_load_settings(void)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[z72_feature_start_order[i]];
        if (feature->load_settings) feature->load_settings();
    }
    extension_settings_finish_startup();
}

void z72_features_observe_input(z72_u32 packet)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        if (feature->observe_input) feature->observe_input(packet);
    }
}

void z72_features_update_live(void)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        if (feature->update_live) feature->update_live();
    }
}

z72_u32 z72_feature_label_count(z72_u32 index)
{
    const struct z72_feature_setup *setup=z72_feature_registry[index]->setup;
    const struct z72_menu_resources *r=z72_feature_registry[index]->resources;
    return (setup ? (setup->label_count ? setup->label_count : 1u)+!!setup->help_text[0] : 0u)+
           (r ? r->labels : 0u);
}

z72_u32 z72_feature_help_offset(z72_u32 index)
{
    const struct z72_feature_setup *setup=z72_feature_registry[index]->setup;
    if (!setup) return 0;
    return setup->help_text[0] ? z72_feature_label_count(index)-1u : setup->help;
}

const unsigned short *z72_feature_setup_label(z72_u32 index,z72_u32 language,z72_u32 offset)
{
    const struct z72_feature_setup *setup=z72_feature_registry[index]->setup;
    const z72_u32 titles=setup ? (setup->label_count ? setup->label_count : 1u) : 0u;
    const z72_u32 translation=language==8 ? 1u : language==9 ? 2u : 0u;
    if (offset && offset==z72_feature_help_offset(index)) {
        if (setup->help_text[0]) {
            const unsigned short *body=setup->help_text[translation];
            return body && *body ? body : setup->help_text[0];
        }
        const unsigned short *(*label)(z72_u32,z72_u32)=setup->label;
        if (offset>=titles) {
            label=z72_feature_registry[index]->resources->label;
            offset-=titles;
        }
        const unsigned short *body=label(translation,offset);
        if (translation && (!body || !*body)) body=label(0,offset);
        return body ? body : u"";
    }
    if (offset>=titles) return z72_feature_registry[index]->resources->label(translation,offset-titles);
    if (!offset && setup->labels[0]) {
        if (language==10 && setup->labels[3]) return setup->labels[3];
        return setup->labels[translation] ? setup->labels[translation] : setup->labels[0];
    }
    return setup->label(translation,offset);
}

struct z72_menu_page z72_feature_menu_bind_one(z72_u32 i,int movie,z72_u32 row[7],z72_u32 (*map)[4],
                                              z72_u32 events,z72_u32 index,z72_open_setup_choice open)
{
    const struct z72_feature_setup *setup=z72_feature_registry[i]->setup;
    z72_u32 label=Z72_FIRST_FEATURE_LABEL;
    for (z72_u32 j=0;j<i;++j) label+=z72_feature_label_count(j);
    struct z72_menu_page view={0};
    if (movie) setup=setup->movie; /* The feature's own row binds the page that both rows open. */
    else if (setup->bind_page) view=setup->bind_page(label,open);
    else if (setup->options) view=z72_movie_options_bind(i,setup->options,label,&row[5],index);
    else {
        const struct setup_switch_menu *choice=setup->prepare(label,&row[5],index,open);
        view=(struct z72_menu_page){choice->header,choice->callbacks};
    }
    row[0]=label;
    row[4]=0x1001;
    const z72_u32 help=z72_feature_help_offset(i);
    if (help && help<z72_feature_label_count(i) && *z72_feature_setup_label(i,1,help))
        z72_menu_root_help(row,map,events,label+help,label);
    if (setup->value_text_slot) {
        z72_u32 slot=setup->value_text_slot();
        if (slot) { row[4]=0x1009u; row[5]=slot; }
    }
    return view;
}

void z72_features_after_live(void)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        if (feature->after_live) feature->after_live();
    }
}

int z72_photo_capture_owned(const struct z72_feature *except)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        if (feature!=except && feature->owns_photo_capture && feature->owns_photo_capture()) return 1;
    }
    return 0;
}

int z72_photo_sound_owned(void)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        if (feature->owns_photo_sound && feature->owns_photo_sound()) return 1;
    }
    return 0;
}

void z72_photo_sound_notify(void)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        if (feature->play_photo_sound) feature->play_photo_sound();
    }
}

int z72_features_show_capture_review(void)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        if (feature->show_capture_review && feature->show_capture_review()) return 1;
    }
    return 0;
}

const struct z72_movie_timing *z72_active_movie_timing(void)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_movie_timing *timing=z72_feature_registry[i]->movie_timing;
        if (timing && timing->active()) return timing;
    }
    return 0;
}

int z72_movie_capture_owned(void)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        if (feature->owns_movie_capture && feature->owns_movie_capture()) return 1;
    }
    return 0;
}

void z72_movie_before_mux_header(z72_u32 context)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        if (feature->before_mux_header) feature->before_mux_header(context);
    }
}
