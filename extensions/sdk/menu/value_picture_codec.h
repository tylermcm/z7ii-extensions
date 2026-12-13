/* SPDX-License-Identifier: MIT */
#ifndef Z72_VALUE_PICTURE_CODEC_H
#define Z72_VALUE_PICTURE_CODEC_H

/* Nikon's value pictures are 72x36 8-bit grayscale PNG masks. The codec
 * decodes one (zlib inflate and PNG row filters), and writes a composed
 * picture back as a PNG the menu draws like Nikon's own (stored deflate
 * block, so the size is fixed). No allocation and no C library. */
enum {
    Z72_PICTURE_WIDTH=72, Z72_PICTURE_HEIGHT=36,
    Z72_PICTURE_PIXELS=Z72_PICTURE_WIDTH*Z72_PICTURE_HEIGHT,
    Z72_PICTURE_RAW=Z72_PICTURE_HEIGHT*(Z72_PICTURE_WIDTH+1),
    /* Signature, IHDR, IDAT (zlib header, stored block header, rows, Adler-32), IEND. */
    Z72_PICTURE_PNG_BYTES=8+25+12+2+5+Z72_PICTURE_RAW+4+12
};

struct z72_picture_piece { unsigned char source,x0,width,dx; };

/* Decode a 72x36 grayscale PNG into pixels (row-major). Returns nonzero on
 * success; anything else (size, depth, interlace, more than one IDAT, a
 * damaged stream) fails. scratch holds Z72_PICTURE_RAW bytes. */
int z72_picture_decode(const unsigned char *png,unsigned int bytes,unsigned char *pixels,unsigned char *scratch);

/* FNV-1a over the decoded pixels: identifies a source picture. */
unsigned int z72_picture_hash(const unsigned char *pixels);

/* Copy columns x0..x0+width-1 of a source picture to column dx of a canvas;
 * overlapping pixels keep the brighter value. Returns zero when the piece
 * would leave the picture. */
int z72_picture_place(unsigned char *canvas,const unsigned char *source,const struct z72_picture_piece *piece);

/* Write pixels as a Z72_PICTURE_PNG_BYTES PNG. */
void z72_picture_encode(const unsigned char *pixels,unsigned char *png);
#endif
