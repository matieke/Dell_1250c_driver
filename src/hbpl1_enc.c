#include "hbpl1.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef __linux__
#include <sys/utsname.h>
#endif

typedef struct {
    uint8_t *buf;
    size_t size;
    size_t off;
    int bits;
} hbpl_stream_t;

void hbpl1_job_opts_init(hbpl1_job_opts_t *opts) {
    if (!opts) return;
    memset(opts, 0, sizeof(*opts));
    opts->media_code = HBPL1_MEDIA_AUTO;
    opts->copies = 1;
    opts->clip[0] = 8;
    opts->clip[1] = 8;
    opts->clip[2] = 8;
    opts->clip[3] = 8;
}

static int putbits(hbpl_stream_t *s, unsigned val, int nbits) {
    if (s->off + 16 > s->size) {
        size_t new_size = s->size + 0x100000;
        uint8_t *nb = (uint8_t *)realloc(s->buf, new_size);
        if (!nb) return -1;
        s->buf = nb;
        s->size = new_size;
    }
    if (s->bits) {
        s->off--;
        val |= (unsigned)(s->buf[s->off] >> (8 - s->bits)) << nbits;
        nbits += s->bits;
    }
    s->bits = nbits & 7;
    while ((nbits -= 8) > 0) {
        s->buf[s->off++] = (uint8_t)(val >> nbits);
    }
    s->buf[s->off++] = (uint8_t)(val << -nbits);
    return 0;
}

static int put_len(hbpl_stream_t *s, unsigned val) {
    static const unsigned code[] = {
        1, 0, 2,
        2, 2, 3,
        4, 8, 4,
        6, 0x14, 5,
        10, 0x60, 7,
        26, 0x1c0, 9,
        50, 0x3b0, 10,
        66, 0x780, 11,
        98, 0xf40, 12,
        162, 0x7c00, 15,
        674, 0xfc000, 20,
        17058
    };
    int c = 0;
    if (val < 1 || val > 17057) return -1;
    while (val >= code[c + 3]) c += 3;
    return putbits(s, val - code[c] + code[c + 1], (int)code[c + 2]);
}

static int put_diff(hbpl_stream_t *s, int8_t val) {
    static const unsigned short code[] = {
        2, 3, 3, 1,
        4, 4, 3, 2,
        8, 5, 3, 3,
        16, 6, 3, 5,
        48, 14, 4, 5,
        80, 15, 4, 6,
        129
    };
    int sign, abs_val, c = 0;
    switch (val) {
        case 0:  return putbits(s, 0, 3);
        case 1:  return putbits(s, 1, 3);
        case -1: return putbits(s, 2, 3);
    }
    sign = (val < 0) ? 1 : 0;
    abs_val = sign ? -val : val;
    while (abs_val >= code[c + 4]) c += 4;
    if (putbits(s, code[c + 1], code[c + 2]) < 0) return -1;
    if (putbits(s, (unsigned)sign, 1) < 0) return -1;
    return putbits(s, (unsigned)(abs_val - code[c]), code[c + 3]);
}

static void setle(uint8_t *dst, int nbytes, uint32_t val) {
    while (nbytes--) {
        *dst++ = (uint8_t)(val & 0xff);
        val >>= 8;
    }
}

static const char *media_name(int media_code) {
    static const char *const mname[] = {
        "",
        "NORMAL",
        "THICK",
        "HIGHQUALITY",
        "COAT2",
        "LABEL",
        "ENVELOPE",
        "RECYCLED",
        "NORMALREV",
        "THICKSIDE2",
        "HIGHQUALITYREV",
        "COATEDPAPER2REV",
        "RECYCLEREV"
    };
    if (media_code < 0 || media_code > HBPL1_MEDIA_MAX) {
        return "NORMAL";
    }
    return mname[media_code];
}

static int emit_doc_header(FILE *out, int color, int media_code, const hbpl1_job_opts_t *opts) {
    static const uint8_t reca[12] = {
        0x41, 0x81, 0xa1, 0x00, 0x82, 0xa2, 0x07, 0x00, 0x83, 0xa2, 0x01, 0x00
    };
    time_t now = time(NULL);
    struct tm *tmp = localtime(&now);
    char datestr[16] = "01/01/1970";
    char timestr[16] = "00:00:00";
    char cname[128] = "Linux";
    const char *user = (opts && opts->username) ? opts->username : "";
    const char *file = (opts && opts->filename) ? opts->filename : "";
    int copies = (opts && opts->copies > 0) ? opts->copies : 1;

    if (tmp) {
        strftime(datestr, sizeof(datestr), "%m/%d/%Y", tmp);
        strftime(timestr, sizeof(timestr), "%H:%M:%S", tmp);
    }

    if (opts && opts->hostname && opts->hostname[0]) {
        strncpy(cname, opts->hostname, sizeof(cname) - 1);
        cname[sizeof(cname) - 1] = '\0';
    } else {
#ifdef __linux__
        struct utsname u;
        if (uname(&u) == 0 && u.nodename[0]) {
            strncpy(cname, u.nodename, sizeof(cname) - 1);
            cname[sizeof(cname) - 1] = '\0';
        }
#endif
    }

    /* PJL lines must end with LF (\n), not CRLF */
    fprintf(out,
        "\033%%-12345X@PJL SET STRINGCODESET=UTF8\n"
        "@PJL COMMENT DATE=%s\n"
        "@PJL COMMENT TIME=%s\n"
        "@PJL COMMENT DNAME=%s\n"
        "@PJL JOB MODE=PRINTER\n"
        "@PJL SET JOBATTR=\"@LUNA=%s\"\n"
        "@PJL SET JOBATTR=\"@TRCH=OFF\"\n"
        "@PJL SET DUPLEX=OFF\n"
        "@PJL SET BINDING=LONGEDGE\n"
        "@PJL SET IWAMANUALDUP=OFF\n"
        "@PJL SET JOBATTR=\"@MSIP=%s\"\n"
        "@PJL SET RENDERMODE=%s\n"
        "@PJL SET ECONOMODE=OFF\n"
        "@PJL SET RET=ON\n"
        "@PJL SET JOBATTR=\"@IREC=OFF\"\n"
        "@PJL SET JOBATTR=\"@TRAP=ON\"\n"
        "@PJL SET JOBATTR=\"@JOAU=%s\"\n"
        "@PJL SET JOBATTR=\"@CNAM=%s\"\n"
        "@PJL SET COPIES=%d\n"
        "@PJL SET QTY=1\n"
        "@PJL SET PAPERDIRECTION=SEF\n"
        "@PJL SET RESOLUTION=600\n"
        "@PJL SET BITSPERPIXEL=8\n"
        "@PJL SET JOBATTR=\"@DRDM=XRC\"\n"
        "@PJL SET JOBATTR=\"@TSCR=11\"\n"
        "@PJL SET JOBATTR=\"@GSCR=11\"\n"
        "@PJL SET JOBATTR=\"@ISCR=12\"\n"
        "@PJL SET JOBATTR=\"@TTRC=11\"\n"
        "@PJL SET JOBATTR=\"@GTRC=11\"\n"
        "@PJL SET JOBATTR=\"@ITRC=12\"\n"
        "@PJL SET JOBATTR=\"@TCPR=11\"\n"
        "@PJL SET JOBATTR=\"@GCPR=11\"\n"
        "@PJL SET JOBATTR=\"@ICPR=12\"\n"
        "@PJL SET JOBATTR=\"@TUCR=11\"\n"
        "@PJL SET JOBATTR=\"@GUCR=11\"\n"
        "@PJL SET JOBATTR=\"@IUCR=12\"\n"
        "@PJL SET JOBATTR=\"@BSPM=OFF\"\n"
        "@PJL SET JOBATTR=\"@TDFT=0\"\n"
        "@PJL SET JOBATTR=\"@GDFT=0\"\n"
        "@PJL SET JOBATTR=\"@IDFT=0\"\n"
        "@PJL ENTER LANGUAGE=HBPL\n",
        datestr, timestr, file, user,
        media_name(media_code),
        color ? "COLOR" : "GRAYSCALE",
        user, cname, copies);

    if (fwrite(reca, 1, sizeof(reca), out) != sizeof(reca)) {
        return -1;
    }
    return ferror(out) ? -1 : 0;
}

static int detect_paper_code(int width, int height) {
    /* Official sizes at 600 dpi, +-35/600 inch (~1.5 mm) tolerance */
    static const short papers[] = {
          0, 5100, 6600, /* Letter */
          2, 5100, 8400, /* Legal */
          4, 4961, 7016, /* A4 */
          6, 4350, 6300, /* Executive */
         13, 2475, 5700, /* #10 Envelope */
         15, 2325, 4500, /* Monarch Envelope */
         17, 3827, 5409, /* C5 Envelope */
         19, 2599, 5197, /* DL Envelope */
         22, 4299, 6071, /* B5 JIS */
         30, 3496, 4961, /* A5 */
        410, 5100, 7800  /* Folio */
    };
    size_t n = sizeof(papers) / sizeof(papers[0]);
    for (size_t i = 0; i + 2 < n; i += 3) {
        if (abs(width - papers[i + 1]) < 36 && abs(height - papers[i + 2]) < 36) {
            return papers[i];
        }
    }
    return 510; /* Custom */
}

int hbpl1_encode_page(int color, int width, int height, const uint8_t *pixels,
                      int pagenum, FILE *out, const hbpl1_job_opts_t *opts) {
    uint8_t head[90] = {
        0x43, 0x91, 0xa1, 0x00, 0x92, 0xa1, 0x01, 0x93, 0xa1, 0x01, 0x94, 0xa1,
        0x00, 0x95, 0xc2, 0x00, 0x00, 0x00, 0x00, 0x96, 0xa1, 0x00, 0x97, 0xc3,
        0x00, 0x00, 0x00, 0x00, 0x98, 0xa1, 0x00, 0x99, 0xa4, 0x01, 0x00, 0x00,
        0x00, 0x9a, 0xc4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x9b,
        0xa1, 0x00, 0x9c, 0xa1, 0x01, 0x9d, 0xa1, 0x00, 0x9e, 0xa1, 0x02, 0x9f,
        0xa1, 0x05, 0xa0, 0xa1, 0x08, 0xa1, 0xa1, 0x00, 0xa2, 0xc4, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x51, 0x52, 0xa3, 0xa1, 0x00, 0xa4,
        0xb1, 0xa4
    };
    uint8_t body[52] = {
        0x20, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x10, 0x32, 0x04, 0x00,
        0xa1, 0x42, 0x00, 0x00, 0x00, 0x00, 0xff
    };
    static const uint16_t huff[2][8] = {
        { 0x01, 0x63, 0x1c5, 0x1d5, 0x1e5, 0x22, 0x3e6, 0 },
        { 0x22, 0x63, 0x1c5, 0x1d5, 0x1e5, 0x01, 0x3e6, 0 }
    };

    if (!pixels || !out || width <= 0 || height <= 0 || pagenum < 1) {
        return -1;
    }

    int is_color = color ? 1 : 0;
    int deep = is_color ? 4 : 1;
    int w_pad = (width + 7) & ~7;
    int stride = w_pad * deep;

    int paper = detect_paper_code(width, height);
    int media = opts ? opts->media_code : HBPL1_MEDIA_AUTO;
    if (media == HBPL1_MEDIA_AUTO) {
        media = (paper & 1) ? HBPL1_MEDIA_ENVELOPE : HBPL1_MEDIA_PLAIN;
    }

    if (pagenum == 1) {
        if (emit_doc_header(out, is_color, media, opts) < 0) {
            return -1;
        }
    }

    head[12] = (uint8_t)(paper >> 1);
    if (paper == 510) {
        setle(head + 15, 2, (uint32_t)((width * 254 + 300) / 600));
        setle(head + 17, 2, (uint32_t)((height * 254 + 300) / 600));
        head[21] = 2;
    }
    setle(head + 33, 4, (uint32_t)pagenum);
    setle(head + 39, 4, (uint32_t)w_pad);
    setle(head + 43, 4, (uint32_t)height);
    setle(head + 70, 4, (uint32_t)w_pad);
    setle(head + 74, 4, (uint32_t)height);
    head[55] = (uint8_t)(9 + is_color * 130);
    if (is_color) body[6] = 1;
    else          body[4] = 8;

    /* Working image buffer: row 0 is guard row, rows 1..height hold page data */
    size_t img_bytes = (size_t)(height + 2) * (size_t)stride + (size_t)deep * 2;
    uint8_t *img_alloc = (uint8_t *)calloc(1, img_bytes);
    uint8_t *blank_alloc = (uint8_t *)calloc((size_t)(height + 2), (size_t)(w_pad / 8));
    if (!img_alloc || !blank_alloc) {
        free(img_alloc);
        free(blank_alloc);
        return -1;
    }

    /* Copy input pixels into rows 1..height with 1-pixel offset */
    for (int row = 1; row <= height; row++) {
        const uint8_t *src = pixels + (size_t)(row - 1) * (size_t)width * (size_t)deep;
        uint8_t *dst = img_alloc + (size_t)row * (size_t)stride + (size_t)deep;
        memcpy(dst, src, (size_t)width * (size_t)deep);

        if (opts) {
            int cl = opts->clip[0] < width ? opts->clip[0] : width;
            int cr = opts->clip[2] < width ? opts->clip[2] : width;
            if (cl > 0) memset(dst, 0, (size_t)cl * (size_t)deep);
            if (cr > 0) memset(dst + (size_t)(width - cr) * (size_t)deep, 0, (size_t)cr * (size_t)deep);
        }
    }
    if (opts) {
        int ct = opts->clip[1] < height ? opts->clip[1] : height;
        int cb = opts->clip[3] < height ? opts->clip[3] : height;
        for (int r = 1; r <= ct; r++) {
            memset(img_alloc + (size_t)r * (size_t)stride + (size_t)deep, 0, (size_t)stride);
        }
        for (int r = height - cb + 1; r <= height; r++) {
            if (r >= 1) {
                memset(img_alloc + (size_t)r * (size_t)stride + (size_t)deep, 0, (size_t)stride);
            }
        }
    }

    uint8_t *blank = blank_alloc + 1;
    memset(blank_alloc, is_color ? 0xff : 0x00, (size_t)(w_pad / 8) + 1);
    int margin = w_pad - 96;
    for (int row = 1; row <= height; row++) {
        for (int col = deep; col < deep * 2; col++) {
            img_alloc[(size_t)row * (size_t)stride + (size_t)col] = 0xff;
        }
        for (int col = 8; col < stride; col += 4) {
            uint32_t v;
            memcpy(&v, img_alloc + (size_t)row * (size_t)stride + (size_t)col, 4);
            if (v != 0) {
                int c;
                for (c = 12; c < margin / 8; c++) {
                    blank[(size_t)row * (size_t)(w_pad / 8) + (size_t)c] = 0xff;
                }
                if (c >= 0 && c < w_pad / 8) {
                    blank[(size_t)row * (size_t)(w_pad / 8) + (size_t)c] = (uint8_t)(-2 << (~margin & 7));
                }
                break;
            }
        }
    }
    memset(img_alloc, is_color ? 0xff : 0x00, (size_t)(w_pad + 1) * (size_t)deep);

    uint8_t *image = img_alloc + (size_t)(w_pad + 1) * (size_t)deep;
    blank += w_pad / 8;

    int dirs[5] = { -1, -w_pad, -w_pad - 1, -w_pad + 1, is_color ? (-w_pad + 2) : -8 };
    int rotor[5] = { 0, 1, 2, 3, 4 };
    hbpl_stream_t streams[5];
    memset(streams, 0, sizeof(streams));

    int hsel = 0, off = 0, bit = 0, stat = 0;
    int total_px = w_pad * height;
    int err = 0;

    while (off < total_px) {
        int bdir = 0, brun = 0;
        for (int dir = 0; dir < 5; dir++) {
            int try_off = off + dirs[rotor[dir]];
            int run;
            for (run = 0; run < 17057 && off + run < total_px; run++, try_off++) {
                if (is_color) {
                    if (memcmp(image + (size_t)(off + run) * 4,
                               image + (size_t)try_off * 4, 4) != 0) {
                        break;
                    }
                } else {
                    if (image[off + run] != image[try_off]) {
                        break;
                    }
                }
                int b1 = (blank[(off + run) >> 3] << ((off + run) & 7)) & 128;
                int b2 = (blank[(try_off) >> 3] << ((try_off) & 7)) & 128;
                if (b1 != b2) break;
            }
            if (run > brun) {
                bdir = dir;
                brun = run;
            }
        }

        if (brun == 0) {
            uint16_t tok = huff[hsel][5];
            if (putbits(&streams[0], tok >> 4, tok & 15) < 0) { err = -1; break; }
            for (int i = 0; i < deep; i++) {
                int8_t d = (int8_t)(image[off * deep + i] - image[(off - 1) * deep + i]);
                if (put_diff(&streams[1 + i], d) < 0) { err = -1; break; }
            }
            if (err) break;
            bit = 0;
            off++;
            stat--;
            continue;
        }

        if (brun > total_px - off) brun = total_px - off;
        if (bdir) {
            int j = rotor[bdir];
            for (int i = bdir; i > 0; i--) rotor[i] = rotor[i - 1];
            rotor[0] = j;
        }
        if ((off - 1 + brun) / w_pad != (off - 1) / w_pad) {
            if (abs(stat) > 8 && ((stat >> 31) & 1) != hsel) {
                hsel ^= 1;
                uint16_t tok = huff[hsel][6];
                if (putbits(&streams[0], tok >> 4, tok & 15) < 0) { err = -1; break; }
            }
            stat = 0;
        }
        stat += (bdir == bit);
        {
            uint16_t tok = huff[hsel][bdir - bit];
            if (putbits(&streams[0], tok >> 4, tok & 15) < 0) { err = -1; break; }
        }
        if (put_len(&streams[0], (unsigned)brun) < 0) { err = -1; break; }
        bit = (brun < 17057);
        off += brun;
    }

    if (!err) {
        if (putbits(&streams[0], 0xff, 8) < 0) err = -1;
    }

    uint32_t total = 48;
    if (!err) {
        for (int i = 0; i <= deep; i++) {
            if (putbits(&streams[i], 0xff, 8) < 0) { err = -1; break; }
            streams[i].off--;
            if (i < 4) {
                setle(body + 32 + i * 4, 4, (uint32_t)streams[i].off);
            }
            total += (uint32_t)streams[i].off;
        }
    }

    if (!err) {
        int is_long = (total > 0xffff) ? 1 : 0;
        head[85] = (uint8_t)(0xa2 + is_long * 2);
        setle(head + 86, 4, total);

        if (fwrite(head, 1, (size_t)(88 + is_long * 2), out) != (size_t)(88 + is_long * 2) ||
            fwrite(body, 1, 48, out) != 48) {
            err = -1;
        }
        for (int i = 0; !err && i <= deep; i++) {
            if (streams[i].off > 0 &&
                fwrite(streams[i].buf, 1, streams[i].off, out) != streams[i].off) {
                err = -1;
            }
        }
        if (!err && fwrite("SD", 1, 2, out) != 2) {
            err = -1;
        }
    }

    for (int i = 0; i <= deep; i++) {
        free(streams[i].buf);
    }
    free(blank_alloc);
    free(img_alloc);
    return err;
}

int hbpl1_end_job(FILE *out) {
    if (!out) return -1;
    if (fputs("B\033%-12345X@PJL EOJ\n", out) == EOF) {
        return -1;
    }
    return fflush(out) == 0 ? 0 : -1;
}

static int pnm_getint(FILE *fp) {
    int c, ret = 0;
    for (;;) {
        while ((c = fgetc(fp)) != EOF && isspace(c)) {}
        if (c == '#') {
            while ((c = fgetc(fp)) != EOF && c != '\n') {}
        } else {
            break;
        }
    }
    if (c == EOF || !isdigit(c)) return -1;
    ret = c - '0';
    while ((c = fgetc(fp)) != EOF && isdigit(c)) {
        ret = ret * 10 + (c - '0');
    }
    return ret;
}

int hbpl1_encode_stream(FILE *in, FILE *out, const hbpl1_job_opts_t *opts) {
    int pagenum = 0;
    int first_char;
    hbpl1_job_opts_t def_opts;
    if (!opts) {
        hbpl1_job_opts_init(&def_opts);
        opts = &def_opts;
    }

    while ((first_char = fgetc(in)) != EOF) {
        if (first_char != 'P') {
            fprintf(stderr, "dell1250c-hbpl: unexpected byte 0x%02x (expected PNM/PAM 'P')\n", first_char);
            return -1;
        }
        int fmt = fgetc(in);
        int iwide = -1, ihigh = -1, ideep = -1, deep = -1, imax = -1;
        char tupl[128] = "";
        char line[128];

        switch (fmt) {
            case '4':
                ideep = 0;
                deep = 1;
                iwide = pnm_getint(in);
                ihigh = pnm_getint(in);
                imax = 255;
                break;
            case '5':
                ideep = 1;
                deep = 1;
                iwide = pnm_getint(in);
                ihigh = pnm_getint(in);
                imax = pnm_getint(in);
                break;
            case '6':
                ideep = 3;
                deep = 4;
                iwide = pnm_getint(in);
                ihigh = pnm_getint(in);
                imax = pnm_getint(in);
                break;
            case '7':
                for (;;) {
                    if (!fgets(line, sizeof(line), in)) return -1;
                    if (strncmp(line, "WIDTH ", 6) == 0) iwide = atoi(line + 6);
                    else if (strncmp(line, "HEIGHT ", 7) == 0) ihigh = atoi(line + 7);
                    else if (strncmp(line, "DEPTH ", 6) == 0) deep = ideep = atoi(line + 6);
                    else if (strncmp(line, "MAXVAL ", 7) == 0) imax = atoi(line + 7);
                    else if (strncmp(line, "TUPLTYPE ", 9) == 0) {
                        strncpy(tupl, line + 9, sizeof(tupl) - 1);
                        tupl[sizeof(tupl) - 1] = '\0';
                    } else if (strcmp(line, "ENDHDR\n") == 0 || strcmp(line, "ENDHDR\r\n") == 0) {
                        break;
                    }
                }
                if (ideep != 4 || strncmp(tupl, "CMYK", 4) != 0) {
                    fprintf(stderr, "dell1250c-hbpl: PAM must be 4-channel CMYK\n");
                    return -1;
                }
                break;
            default:
                fprintf(stderr, "dell1250c-hbpl: unsupported PNM format P%c\n", fmt);
                return -1;
        }

        if (iwide <= 0 || ihigh <= 0 || imax != 255) {
            fprintf(stderr, "dell1250c-hbpl: invalid image dimensions or maxval\n");
            return -1;
        }

        size_t ibyte = ideep ? (size_t)iwide * (size_t)ideep : (size_t)((iwide + 7) / 8);
        uint8_t *rowbuf = (uint8_t *)malloc(ibyte);
        uint8_t *pixels = (uint8_t *)malloc((size_t)iwide * (size_t)ihigh * (size_t)deep);
        if (!rowbuf || !pixels) {
            free(rowbuf);
            free(pixels);
            return -1;
        }

        for (int row = 0; row < ihigh; row++) {
            if (fread(rowbuf, 1, ibyte, in) != ibyte) {
                free(rowbuf);
                free(pixels);
                fprintf(stderr, "dell1250c-hbpl: unexpected EOF reading raster row %d\n", row);
                return -1;
            }
            const uint8_t *sp = rowbuf;
            uint8_t *dp = pixels + (size_t)row * (size_t)iwide * (size_t)deep;
            for (int col = 0; col < iwide; col++) {
                switch (ideep) {
                    case 0:
                        dp[0] = (uint8_t)(((rowbuf[col >> 3] >> (~col & 7)) & 1) * 255);
                        break;
                    case 1:
                        dp[0] = (uint8_t)(255 - sp[0]);
                        break;
                    case 3: {
                        int k = sp[2];
                        if (sp[0] > k) k = sp[0];
                        if (sp[1] > k) k = sp[1];
                        dp[0] = (uint8_t)(255 - k);
                        if (k > 0) {
                            dp[1] = (uint8_t)((k - sp[0]) * 255 / k);
                            dp[2] = (uint8_t)((k - sp[1]) * 255 / k);
                            dp[3] = (uint8_t)((k - sp[2]) * 255 / k);
                        } else {
                            dp[1] = dp[2] = dp[3] = 0;
                        }
                        break;
                    }
                    case 4:
                        /* Convert CMYK -> KCMY */
                        dp[0] = sp[3];
                        dp[1] = sp[0];
                        dp[2] = sp[1];
                        dp[3] = sp[2];
                        break;
                }
                sp += ideep;
                dp += deep;
            }
        }
        free(rowbuf);

        pagenum++;
        int rc = hbpl1_encode_page(deep > 1, iwide, ihigh, pixels, pagenum, out, opts);
        free(pixels);
        if (rc != 0) return -1;
    }

    if (pagenum == 0) {
        fprintf(stderr, "dell1250c-hbpl: empty input stream (0 pages)\n");
        return -1;
    }

    return hbpl1_end_job(out);
}
