/* SPDX-License-Identifier: MIT */
enum { FX_WIDTH=2058, FX_HEIGHT=1372, FX_CODE_WIDTH=2064, FX_CODE_HEIGHT=1376,
       FX_PITCH=2064, FX_ROWS=1376,
       FX_MOVIE_AREA=0xc3du };
_Static_assert((FX_WIDTH+15)/16==FX_CODE_WIDTH/16 &&
               (FX_HEIGHT+15)/16==FX_CODE_HEIGHT/16,"FX JPEG must keep the same MCU grid");

static u32 fx_scaled;
static u32 original_movie_area,movie_area_changed;
