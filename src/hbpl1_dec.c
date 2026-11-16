#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

typedef struct {
    const uint8_t *buf;
    size_t len;
    size_t byte_pos;
    int bit_pos; /* 0..7, MSB first */
} bit_reader_t;

static uint32_t getle(const uint8_t *p, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++) {
        v |= (uint32_t)p[i] << (8 * i);
    }
    return v;
}

static int getbit(bit_reader_t *r) {
    if (r->byte_pos >= r->len) return -1;
    int b = (r->buf[r->byte_pos] >> (7 - r->bit_pos)) & 1;
    r->bit_pos++;
    if (r->bit_pos == 8) {
        r->bit_pos = 0;
        r->byte_pos++;
    }
    return b;
}

static int getbits(bit_reader_t *r, int n) {
    int v = 0;
    for (int i = 0; i < n; i++) {
        int b = getbit(r);
        if (b < 0) return -1;
        v = (v << 1) | b;
    }
    return v;
}

/*
 * Decode Huffman token from stream[0]:
 * huff[0]:
 *   0: 0       (1 bit)  -> 0x01
 *   1: 110     (3 bits) -> 0x63
 *   2: 11100   (5 bits) -> 0x1c5
 *   3: 11101   (5 bits) -> 0x1d5
 *   4: 11110   (5 bits) -> 0x1e5
 *   5: 10      (2 bits) -> 0x22
 *   6: 111110  (6 bits) -> 0x3e6
 * huff[1] swaps tokens 0 and 5.
 */
static int get_token(bit_reader_t *r, int hsel) {
    int b = getbit(r);
    if (b < 0) return -1;
    if (b == 0) return hsel ? 5 : 0;

    b = getbit(r);
    if (b < 0) return -1;
    if (b == 0) return hsel ? 0 : 5;

    b = getbit(r);
    if (b < 0) return -1;
    if (b == 0) return 1;

    int sub = getbits(r, 2);
    if (sub < 0) return -1;
    if (sub < 3) return 2 + sub; /* 2, 3, 4 */

    b = getbit(r);
    if (b < 0) return -1;
    if (b == 0) return 6;
    return -1;
}

static int get_len(bit_reader_t *r) {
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
        674, 0xfc000, 20
    };
    /* Match prefix by reading bits */
    int b1 = getbits(r, 2);
    if (b1 < 0) return -1;
    if (b1 == 0) return 1;
    if (b1 == 1) {
        int b = getbit(r);
        return (b < 0) ? -1 : (2 + b);
    }
    if (b1 == 2) {
        int b = getbit(r);
        if (b < 0) return -1;
        if (b == 0) {
            int l = getbit(r);
            return (l < 0) ? -1 : (4 + l);
        } else {
            int l = getbits(r, 2);
            return (l < 0) ? -1 : (6 + l);
        }
    }
    /* b1 == 3 (11...) */
    int b2 = getbit(r);
    if (b2 < 0) return -1;
    if (b2 == 0) {
        int l = getbits(r, 4);
        return (l < 0) ? -1 : (10 + l);
    }
    /* 111... */
    int sel = getbits(r, 3);
    if (sel < 0) return -1;
    int extra_bits[] = { 3, 3, 3, 4, 5, 6, 9, 14 };
    int base[]       = { 26, 34, 42, 50, 66, 98, 162, 674 };
    (void)code;
    int l = getbits(r, extra_bits[sel]);
    if (l < 0) return -1;
    return base[sel] + l;
}

static int get_diff(bit_reader_t *r, int8_t *out) {
    int p = getbits(r, 3);
    if (p < 0) return -1;
    if (p == 0) { *out = 0; return 0; }
    if (p == 1) { *out = 1; return 0; }
    if (p == 2) { *out = -1; return 0; }

    int sign, abs_val;
    if (p == 3) {
        sign = getbit(r);
        int l = getbit(r);
        if (sign < 0 || l < 0) return -1;
        abs_val = 2 + l;
    } else if (p == 4) {
        sign = getbit(r);
        int l = getbits(r, 2);
        if (sign < 0 || l < 0) return -1;
        abs_val = 4 + l;
    } else if (p == 5) {
        sign = getbit(r);
        int l = getbits(r, 3);
        if (sign < 0 || l < 0) return -1;
        abs_val = 8 + l;
    } else if (p == 6) {
        sign = getbit(r);
        int l = getbits(r, 5);
        if (sign < 0 || l < 0) return -1;
        abs_val = 16 + l;
    } else { /* p == 7 -> 111... */
        int p4 = getbit(r);
        if (p4 < 0) return -1;
        sign = getbit(r);
        if (sign < 0) return -1;
        if (p4 == 0) {
            int l = getbits(r, 5);
            if (l < 0) return -1;
            abs_val = 48 + l;
        } else {
            int l = getbits(r, 6);
            if (l < 0) return -1;
            abs_val = 80 + l;
        }
    }
    *out = (int8_t)(sign ? -abs_val : abs_val);
    return 0;
}

int main(int argc, char *argv[]) {
    int info_only = 0;
    const char *in_path = NULL;
    const char *out_prefix = NULL;

#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--info") == 0) {
            info_only = 1;
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            out_prefix = argv[++i];
        } else if (!in_path) {
            in_path = argv[i];
        } else {
            fprintf(stderr, "Usage: %s [--info] [-o prefix] [input.hbpl]\n", argv[0]);
            return 1;
        }
    }

    FILE *fp = in_path ? fopen(in_path, "rb") : stdin;
    if (!fp) {
        perror(in_path);
        return 1;
    }

    /* 1. Read PJL header until @PJL ENTER LANGUAGE=HBPL\n */
    char line[512];
    int found_hbpl = 0;
    while (fgets(line, sizeof(line), fp)) {
        if (info_only) fputs(line, stderr);
        if (strcmp(line, "@PJL ENTER LANGUAGE=HBPL\n") == 0) {
            found_hbpl = 1;
            break;
        }
    }
    if (!found_hbpl) {
        fprintf(stderr, "hbpl1_dec: missing '@PJL ENTER LANGUAGE=HBPL\\n'\n");
        if (in_path) fclose(fp);
        return 1;
    }

    /* 2. Read RECTYPE 'A' (12 bytes) */
    uint8_t reca[12];
    if (fread(reca, 1, 12, fp) != 12 || reca[0] != 0x41) {
        fprintf(stderr, "hbpl1_dec: invalid RECTYPE 'A' document header\n");
        if (in_path) fclose(fp);
        return 1;
    }

    int pages = 0;
    for (;;) {
        int rectype = fgetc(fp);
        if (rectype == EOF) {
            fprintf(stderr, "hbpl1_dec: unexpected EOF before RECTYPE 'B'\n");
            if (in_path) fclose(fp);
            return 1;
        }
        if (rectype == 0x42) {
            /* RECTYPE 'B' end of job */
            if (!fgets(line, sizeof(line), fp) || strstr(line, "@PJL EOJ") == NULL) {
                fprintf(stderr, "hbpl1_dec: invalid EOJ after RECTYPE 'B'\n");
                if (in_path) fclose(fp);
                return 1;
            }
            if (info_only) fprintf(stderr, "EOJ: %s", line);
            break;
        }
        if (rectype != 0x43) {
            fprintf(stderr, "hbpl1_dec: unexpected RECTYPE 0x%02x\n", rectype);
            if (in_path) fclose(fp);
            return 1;
        }

        uint8_t head[90];
        head[0] = 0x43;
        if (fread(head + 1, 1, 87, fp) != 87) {
            fprintf(stderr, "hbpl1_dec: truncated page header\n");
            if (in_path) fclose(fp);
            return 1;
        }
        uint32_t total = 0;
        if (head[85] == 0xa2) {
            total = getle(head + 86, 2);
        } else if (head[85] == 0xa4) {
            if (fread(head + 88, 1, 2, fp) != 2) {
                fprintf(stderr, "hbpl1_dec: truncated 32-bit length\n");
                if (in_path) fclose(fp);
                return 1;
            }
            total = getle(head + 86, 4);
        } else {
            fprintf(stderr, "hbpl1_dec: invalid head[85] tag 0x%02x\n", head[85]);
            if (in_path) fclose(fp);
            return 1;
        }

        uint32_t page_no = getle(head + 33, 4);
        int width = (int)getle(head + 39, 4);
        int height = (int)getle(head + 43, 4);
        int is_color = (head[55] == 139) ? 1 : 0;
        int deep = is_color ? 4 : 1;

        uint8_t body[48];
        if (fread(body, 1, 48, fp) != 48) {
            fprintf(stderr, "hbpl1_dec: truncated page body header\n");
            if (in_path) fclose(fp);
            return 1;
        }

        uint32_t slen[5] = { 0 };
        uint32_t sum_len = 48;
        for (int i = 0; i <= deep; i++) {
            if (i < 4) {
                slen[i] = getle(body + 32 + i * 4, 4);
                sum_len += slen[i];
            } else {
                if (total < sum_len) {
                    fprintf(stderr, "hbpl1_dec: total underflow (%u < %u)\n", total, sum_len);
                    if (in_path) fclose(fp);
                    return 1;
                }
                slen[i] = total - sum_len;
                sum_len = total;
            }
        }
        if (sum_len != total) {
            fprintf(stderr, "hbpl1_dec: total mismatch (%u != %u)\n", sum_len, total);
            if (in_path) fclose(fp);
            return 1;
        }

        uint8_t *sbuf[5] = { NULL };
        for (int i = 0; i <= deep; i++) {
            sbuf[i] = (uint8_t *)malloc(slen[i] ? slen[i] : 1);
            if (!sbuf[i] || (slen[i] > 0 && fread(sbuf[i], 1, slen[i], fp) != slen[i])) {
                fprintf(stderr, "hbpl1_dec: failed reading stream %d\n", i);
                for (int j = 0; j <= i; j++) free(sbuf[j]);
                if (in_path) fclose(fp);
                return 1;
            }
        }

        uint8_t sd[2];
        if (fread(sd, 1, 2, fp) != 2 || sd[0] != 'S' || sd[1] != 'D') {
            fprintf(stderr, "hbpl1_dec: missing 'SD' page trailer\n");
            for (int j = 0; j <= deep; j++) free(sbuf[j]);
            if (in_path) fclose(fp);
            return 1;
        }

        if (info_only) {
            fprintf(stderr, "Page %u: %dx%d %s paper=0x%02x total=%u\n",
                    page_no, width, height, is_color ? "CMYK" : "GRAY", head[12] << 1, total);
        }

        /* Decode compressed streams */
        size_t img_bytes = (size_t)(height + 2) * (size_t)width * (size_t)deep + (size_t)deep * 2;
        uint8_t *img_alloc = (uint8_t *)calloc(1, img_bytes);
        if (!img_alloc) {
            for (int j = 0; j <= deep; j++) free(sbuf[j]);
            if (in_path) fclose(fp);
            return 1;
        }
        memset(img_alloc, is_color ? 0xff : 0x00, (size_t)(width + 1) * (size_t)deep);
        uint8_t *image = img_alloc + (size_t)(width + 1) * (size_t)deep;

        bit_reader_t readers[5];
        for (int i = 0; i <= deep; i++) {
            readers[i].buf = sbuf[i];
            readers[i].len = slen[i];
            readers[i].byte_pos = 0;
            readers[i].bit_pos = 0;
        }

        int dirs[5] = { -1, -width, -width - 1, -width + 1, is_color ? (-width + 2) : -8 };
        int rotor[5] = { 0, 1, 2, 3, 4 };
        int hsel = 0, off = 0, bit = 0;
        int total_px = width * height;
        int dec_err = 0;

        while (off < total_px) {
            int tok = get_token(&readers[0], hsel);
            if (tok < 0) { dec_err = 1; break; }
            if (tok == 6) {
                hsel ^= 1;
                continue;
            }
            if (tok == 5) {
                for (int i = 0; i < deep; i++) {
                    int8_t d = 0;
                    if (get_diff(&readers[1 + i], &d) < 0) { dec_err = 1; break; }
                    image[off * deep + i] = (uint8_t)(image[(off - 1) * deep + i] + d);
                }
                if (dec_err) break;
                bit = 0;
                off++;
                continue;
            }
            int bdir = tok + bit;
            if (bdir < 0 || bdir > 4) { dec_err = 1; break; }
            int run = get_len(&readers[0]);
            if (run < 1 || off + run > total_px) { dec_err = 1; break; }

            if (bdir) {
                int j = rotor[bdir];
                for (int i = bdir; i > 0; i--) rotor[i] = rotor[i - 1];
                rotor[0] = j;
            }
            int src_off = off + dirs[rotor[0]];
            for (int r = 0; r < run; r++) {
                memcpy(image + (size_t)(off + r) * (size_t)deep,
                       image + (size_t)(src_off + r) * (size_t)deep,
                       (size_t)deep);
            }
            bit = (run < 17057);
            off += run;
        }

        if (dec_err) {
            fprintf(stderr, "hbpl1_dec: decode error on page %u at pixel %d/%d\n", page_no, off, total_px);
            free(img_alloc);
            for (int j = 0; j <= deep; j++) free(sbuf[j]);
            if (in_path) fclose(fp);
            return 1;
        }

        if (out_prefix) {
            char out_name[512];
            snprintf(out_name, sizeof(out_name), "%s_p%u.%s",
                     out_prefix, page_no, is_color ? "pam" : "pgm");
            FILE *ofp = fopen(out_name, "wb");
            if (!ofp) {
                perror(out_name);
                free(img_alloc);
                for (int j = 0; j <= deep; j++) free(sbuf[j]);
                if (in_path) fclose(fp);
                return 1;
            }
            if (is_color) {
                fprintf(ofp, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE CMYK\nENDHDR\n",
                        width, height);
                for (int p = 0; p < total_px; p++) {
                    /* KCMY -> CMYK */
                    uint8_t cmyk[4] = {
                        image[p * 4 + 1],
                        image[p * 4 + 2],
                        image[p * 4 + 3],
                        image[p * 4 + 0]
                    };
                    fwrite(cmyk, 1, 4, ofp);
                }
            } else {
                fprintf(ofp, "P5\n%d %d\n255\n", width, height);
                for (int p = 0; p < total_px; p++) {
                    uint8_t g = (uint8_t)(255 - image[p]);
                    fwrite(&g, 1, 1, ofp);
                }
            }
            fclose(ofp);
        }

        free(img_alloc);
        for (int j = 0; j <= deep; j++) free(sbuf[j]);
        pages++;
    }

    if (in_path) fclose(fp);
    if (pages == 0) {
        fprintf(stderr, "hbpl1_dec: 0 pages found\n");
        return 1;
    }
    return 0;
}
