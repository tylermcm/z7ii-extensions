/* SPDX-License-Identifier: MIT */
#ifndef Z72_USB_AF_H
#define Z72_USB_AF_H
#include "subject_af.h"

extern __attribute__((visibility("hidden"))) const struct z72_subject_af_detector usb_detector;
void z72_usb_af_install(void);
int z72_usb_af_prepare(void);
#endif
