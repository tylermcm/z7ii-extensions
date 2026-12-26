/* SPDX-License-Identifier: MIT */
#ifndef Z72_FOCUS_FEEDBACK_H
#define Z72_FOCUS_FEEDBACK_H

#include "inline_call.h"

enum z72_focus_feedback_mode { Z72_FOCUS_FEEDBACK_MF, Z72_FOCUS_FEEDBACK_AFC, Z72_FOCUS_FEEDBACK_MODES };

struct z72_focus_feedback {
    void (*observe)(z72_u32 work,z72_u32 confirmed);
    int (*confirmed)(void);
};

/* GUI task. The callback table has module lifetime. */
enum z72_inline_result z72_focus_feedback_install(enum z72_focus_feedback_mode mode,
                                                  const struct z72_focus_feedback *client);

#endif
