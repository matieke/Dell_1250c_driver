#ifndef HBPL1_H
#define HBPL1_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Media type codes understood by Dell 1250c / HBPLv1 */
typedef enum {
    HBPL1_MEDIA_AUTO = 0,
    HBPL1_MEDIA_PLAIN = 1,
    HBPL1_MEDIA_THICK = 2,
    HBPL1_MEDIA_LIGHTWEIGHT_CARD = 3,
    HBPL1_MEDIA_LIGHTWEIGHT_GLOSSY_CARD = 4,
    HBPL1_MEDIA_LABELS = 5,
    HBPL1_MEDIA_ENVELOPE = 6,
    HBPL1_MEDIA_RECYCLED = 7,
    HBPL1_MEDIA_PLAIN_SIDE2 = 8,
    HBPL1_MEDIA_THICK_SIDE2 = 9,
    HBPL1_MEDIA_LIGHTWEIGHT_CARD_SIDE2 = 10,
    HBPL1_MEDIA_LIGHTWEIGHT_GLOSSY_CARD_SIDE2 = 11,
    HBPL1_MEDIA_RECYCLED_SIDE2 = 12,
    HBPL1_MEDIA_MAX = 12
} hbpl1_media_t;

typedef struct {
    int media_code;          /* hbpl1_media_t (0 = auto-detect from paper size) */
    int copies;              /* Number of copies (>= 1, default 1) */
    int clip[4];             /* Margin erase in pixels: left, top, right, bottom */
    const char *username;    /* Optional job owner username */
    const char *filename;    /* Optional document name / job title */
    const char *hostname;    /* Optional client hostname (NULL = auto-detect) */
} hbpl1_job_opts_t;

/* Initialize default job options */
void hbpl1_job_opts_init(hbpl1_job_opts_t *opts);

/*
 * Encode an entire PNM/PAM stream (containing 1 or more PBM/PGM/PPM/PAM-CMYK pages)
 * from `in` into an HBPLv1 print stream written to `out`.
 *
 * Returns 0 on success, non-zero on error.
 */
int hbpl1_encode_stream(FILE *in, FILE *out, const hbpl1_job_opts_t *opts);

/*
 * Encode a single page buffer.
 *   color  : 0 for 8-bit grayscale (1 byte/pixel, 0=white, 255=black),
 *            1 for 32-bit KCMY (4 bytes/pixel: K, C, M, Y, 0=none, 255=full).
 *   width  : page width in pixels (will be padded to a multiple of 8).
 *   height : page height in pixels.
 *   pixels : row-major pixel buffer of size width * height * (color ? 4 : 1).
 *   pagenum: 1-based page index (page 1 emits the PJL + document header).
 *   out    : output file stream.
 *   opts   : job options (must not be NULL).
 *
 * Returns 0 on success, non-zero on error.
 */
int hbpl1_encode_page(int color, int width, int height, const uint8_t *pixels,
                      int pagenum, FILE *out, const hbpl1_job_opts_t *opts);

/*
 * Emit the HBPLv1 end-of-job sequence (RECTYPE 'B' + UEL + @PJL EOJ).
 * Call once after all pages have been encoded.
 */
int hbpl1_end_job(FILE *out);

#ifdef __cplusplus
}
#endif

#endif /* HBPL1_H */
