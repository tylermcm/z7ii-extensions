/* SPDX-License-Identifier: MIT */
static void merge_dng_band(unsigned short *band,unsigned pixels,unsigned repeated)
{
    /* Preserve fractional averages in the 16-bit sample range. */
    for (unsigned i=0;i<pixels;++i,band+=3) {
        band[0]<<=2-repeated;
        band[1]<<=1-repeated;
        band[2]<<=2-repeated;
    }
}
