/* SPDX-License-Identifier: MIT */
#ifndef Z72_LENS_EXIF_NAMES_H
#define Z72_LENS_EXIF_NAMES_H

#include "z72.h"

/* One row per Exif LensModel (0xa434) string the body writes for a lens,
 * compared ignoring ASCII case, spaces and '/' (rewrite.c lx_like). A file
 * whose LensModel already equals a row's model also matches that row.
 * Only Nikon Z 7II NEFs (IFD0 Model "NIKON Z 7_2") are ever changed. The
 * strings below were seen on Z 8 files and Flickr pages of other Z bodies;
 * confirm them with `exiftool -LensModel` on a Z 7II NEF of each lens.
 * A row names the standard Exif values to store instead: LensMake (0xa433),
 * a normalised LensModel and LensSpecification (0xa432, four RATIONALs as
 * numerator/denominator pairs: min focal, max focal, f-number at min focal,
 * f-number at max focal). LensSpecification is written only when the body
 * left it absent or unknown (a zero numerator or denominator).
 *
 * Only names live here. Nikon MakerNote LensData and NEFInfo are never
 * written. Rows are plain data so a script can append them, for example from
 * Lensfun XML <maker>/<model>; correction coefficients do not belong here.
 *
 * Sources (docs/advanced-pixel-shift/LENS_METADATA.md, "Lens identification
 * sources"):
 * - Viltrox AF 35mm F1.2 LAB Z: body string "Viltrox AF 35mm f/1.2 LAB Z",
 *   older lens firmware "Viltrox AF 35mm f/1.2 Z"; LensInfo 35 35 1.2 1.2
 *   (Z 8 camera-original JPEGs). No Lensfun entry exists, so both strings
 *   map to the current body string.
 * - Viltrox AF 14mm F4.0 Air Z: body string "Viltrox AF 14mm f/4.0 Z"
 *   (Flickr EXIF pages of Z bodies). Mapped to the Lensfun model name
 *   "Viltrox AF 14mm f/4.0 Z/FE", maker "Viltrox" (Lensfun data/db/misc.xml
 *   lines 2940-2951, CC BY-SA 3.0; only the name is used here). */
struct lens_exif_name {
    const char *camera,*make,*model;
    z72_u32 specification[8];
};

static const struct lens_exif_name lens_exif_names[]={
    {"Viltrox AF 35mm f/1.2 LAB Z","Viltrox","Viltrox AF 35mm f/1.2 LAB Z",{35,1,35,1,12,10,12,10}},
    {"Viltrox AF 35mm f/1.2 Z","Viltrox","Viltrox AF 35mm f/1.2 LAB Z",{35,1,35,1,12,10,12,10}},
    {"Viltrox AF 14mm f/4.0 Z","Viltrox","Viltrox AF 14mm f/4.0 Z/FE",{14,1,14,1,4,1,4,1}},
};

#endif
