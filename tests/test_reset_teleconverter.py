# SPDX-License-Identifier: MIT
"""Reset custom settings clears the teleconverter functions from the f2 buttons (v0.48.0). Compiled for ARM, no firmware bytes."""
from pathlib import Path
import tempfile
import unittest
from test_native_options import Module, build, ROOT

FIXTURE = r'''
#include "features.h"
#include "teleconverter.h"
#include "live_zoom.h"
#include "user_settings.h"
extern __attribute__((visibility("hidden"))) const struct z72_feature z72_custom_reset,z72_digital_teleconverter;
const struct z72_feature *z72_feature_registry[]={&z72_digital_teleconverter,&z72_custom_reset};
static z72_u32 card[3],writes,deny,area;
int extension_settings_save_record(const struct extension_settings_file *s,const z72_u32 *w,z72_u32 n,extension_record_valid v)
{ (void)s; if (!v(w,n) || ++writes==deny) return 0; for (z72_u32 i=0;i<3;++i) card[i]=w[i]; return 1; }
z72_u32 extension_settings_load_record(struct extension_settings_file *s,z72_u32 *w,z72_u32 n,extension_record_valid v)
{ (void)s; (void)w; (void)n; (void)v; return 0; }
int extension_settings_select(struct extension_settings_file *s) { (void)s; return -1; }
int extension_settings_save(const struct extension_settings_file *s,z72_u32 v) { (void)s; (void)v; return 1; }
z72_u32 z72_user_settings_slot(void) { return 0; }
void z72_xpan_set_teleconverter(z72_u32 a) { area=a; }
z72_u32 z72_xpan_area(void) { return area; }
void z72_photo_menu_refresh_status(const struct z72_feature_setup *s) { (void)s; }
int z72_f2_photo_context(void) { return 1; }
int z72_f2_pressed(z72_u32 p,z72_u32 b) { (void)p; (void)b; return 0; }
z72_u32 z72_f2_active_target(const struct z72_f2_action *a,z72_u32 b) { return a->target(b); }
int z72_xpan_photos_finished(void) { return 1; }
void tele_zoom_update(void) {}
const struct zoom_plan *tele_zoom_boxes(z72_u32 o) { (void)o; return 0; }
z72_u32 tele_zoom_crop(void) { return 0; }
int tele_zoom_cropped(z72_u32 s) { (void)s; return 0; }
int tele_zoom_running(void) { return 0; }
void tele_zoom_before(enum z72_display_channel a,void *b) { (void)a; (void)b; }
void tele_zoom_after(z72_u32 a,z72_u32 b) { (void)a; (void)b; }
z72_u32 test_bind(void) { z72_digital_teleconverter.resources->bind(100,200); return tele_actions[0].buttons; }
z72_u32 test_assign(z72_u32 role,z72_u32 button) { return (z72_u32)tele_actions[role].save(button,1); }
z72_u32 test_state(z72_u32 role) { z72_u32 m=0; for (z72_u32 b=0;b<Z72_F2_BUTTONS;++b) if (tele_actions[role].target(b)) m|=1u<<b; return m; }
z72_u32 test_card(z72_u32 role) { return card[role]; }
z72_u32 test_reset(z72_u32 refuse) { writes=0; deny=refuse; const z72_u32 done=(z72_u32)z72_custom_reset_run(); deny=0; return done; }
z72_u32 z72_main(const struct z72_api *api) { (void)api; return 0; }
'''


class TeleconverterResetTests(Module):
    @classmethod
    def setUpClass(cls):
        plugins = ROOT/'extensions/plugins'
        tele = plugins/'digital_teleconverter'
        with tempfile.TemporaryDirectory() as directory:
            control = Path(directory, 'control_r5.c')  # The host check reads camera memory.
            control.write_text('#include "host_version.h"\n#define z72_host_detect() Z72_HOST_R5\n'
                               f'#include "{tele/"control.c"}"\n')
            cls.built = build(directory, 2, FIXTURE, control, tele/'menu.c', tele/'last_factor.c',
                              plugins/'custom_reset/reset.c', include=(tele,))

    def setUp(self):
        self.load(*self.built)
        self.assertEqual(self.call(self.symbol('test_bind')), 0)  # offered on every button

    def state(self): return [self.call(self.symbol('test_state'), role) for role in range(3)]
    def card(self): return [self.call(self.symbol('test_card'), role) for role in range(3)]

    def test_all_roles_are_cleared_and_a_failed_reset_puts_them_back(self):
        assigned = [1 << 0 | 1 << 5, 1 << 1, 1 << 2 | 1 << 11]
        for role, buttons in enumerate(assigned):
            for button in range(12):
                if buttons >> button & 1: self.assertEqual(self.call(self.symbol('test_assign'), role, button), 1)
        self.assertEqual((self.state(), self.card()), (assigned, assigned))
        for refuse in range(1, 6):
            self.assertEqual(self.call(self.symbol('test_reset'), refuse), 0)
            self.assertEqual((self.state(), self.card()), (assigned, assigned), refuse)
        self.assertEqual(self.call(self.symbol('test_reset'), 0), 1)
        self.assertEqual((self.state(), self.card()), ([0]*3, [0]*3))


if __name__ == '__main__': unittest.main()
