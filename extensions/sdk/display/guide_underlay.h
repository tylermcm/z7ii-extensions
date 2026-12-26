/* SPDX-License-Identifier: MIT */
#ifndef Z72_GUIDE_UNDERLAY_H
#define Z72_GUIDE_UNDERLAY_H
/* The framing-grid guides and the composition reference both paint right
 * after Nikon's GUI clear. When the reference owns a clear it calls the guide
 * after its texture, with its scissor still set (whole_layer for a full clear
 * of the rear-monitor layer). The module links both features. */
void z72_guide_underlay(int whole_layer);
int composition_owns_clear(void);
#endif
