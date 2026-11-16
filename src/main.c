#include "hbpl1.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

static const char *VERSION = "1.0.0";

static void usage(const char *prog) {
    fprintf(stderr,
        "Usage: %s [options] [input-pnm-or-pam ...]\n"
        "\n"
        "Convert Ghostscript pbmraw (P4), pgmraw (P5), ppmraw (P6), or pamcmyk32 (P7)\n"
        "raster streams into HBPLv1 format for the Dell 1250c color laser printer.\n"
        "\n"
        "Options:\n"
        "  -m <code|name>   Media type (default: auto from paper size)\n"
        "                   1=plain, 2=thick, 3=lwcard, 4=lwgcard, 5=labels,\n"
        "                   6=envelope, 7=recycled, 8=plain2, 9=thick2,\n"
        "                   10=lwcard2, 11=lwgcard2, 12=recycled2\n"
        "  -n <copies>      Number of copies (default: 1)\n"
        "  -u l,t,r,b       Margin clip in pixels at 600dpi (default: 8,8,8,8)\n"
        "  -J <title>       Job/document title\n"
        "  -U <username>    Job owner username\n"
        "  -H <hostname>    Client hostname\n"
        "  -o <file>        Write output to <file> instead of stdout\n"
        "  -v               Print version and exit\n"
        "  -h               Print this help and exit\n",
        prog);
}

static int parse_media(const char *arg) {
    if (!arg || !arg[0]) return HBPL1_MEDIA_AUTO;
    if (arg[0] >= '0' && arg[0] <= '9') {
        int v = atoi(arg);
        return (v >= 0 && v <= HBPL1_MEDIA_MAX) ? v : HBPL1_MEDIA_PLAIN;
    }
    if (strcmp(arg, "plain") == 0 || strcmp(arg, "NORMAL") == 0) return HBPL1_MEDIA_PLAIN;
    if (strcmp(arg, "thick") == 0 || strcmp(arg, "bond") == 0 || strcmp(arg, "THICK") == 0) return HBPL1_MEDIA_THICK;
    if (strcmp(arg, "lwcard") == 0 || strcmp(arg, "HIGHQUALITY") == 0) return HBPL1_MEDIA_LIGHTWEIGHT_CARD;
    if (strcmp(arg, "lwgcard") == 0 || strcmp(arg, "COAT2") == 0) return HBPL1_MEDIA_LIGHTWEIGHT_GLOSSY_CARD;
    if (strcmp(arg, "labels") == 0 || strcmp(arg, "LABEL") == 0) return HBPL1_MEDIA_LABELS;
    if (strcmp(arg, "envelope") == 0 || strcmp(arg, "ENVELOPE") == 0) return HBPL1_MEDIA_ENVELOPE;
    if (strcmp(arg, "recycled") == 0 || strcmp(arg, "RECYCLED") == 0) return HBPL1_MEDIA_RECYCLED;
    if (strcmp(arg, "plain2") == 0 || strcmp(arg, "NORMALREV") == 0) return HBPL1_MEDIA_PLAIN_SIDE2;
    if (strcmp(arg, "thick2") == 0 || strcmp(arg, "bond2") == 0 || strcmp(arg, "THICKSIDE2") == 0) return HBPL1_MEDIA_THICK_SIDE2;
    if (strcmp(arg, "lwcard2") == 0 || strcmp(arg, "HIGHQUALITYREV") == 0) return HBPL1_MEDIA_LIGHTWEIGHT_CARD_SIDE2;
    if (strcmp(arg, "lwgcard2") == 0 || strcmp(arg, "COATEDPAPER2REV") == 0) return HBPL1_MEDIA_LIGHTWEIGHT_GLOSSY_CARD_SIDE2;
    if (strcmp(arg, "recycled2") == 0 || strcmp(arg, "RECYCLEREV") == 0) return HBPL1_MEDIA_RECYCLED_SIDE2;
    return HBPL1_MEDIA_PLAIN;
}

int main(int argc, char *argv[]) {
    hbpl1_job_opts_t opts;
    hbpl1_job_opts_init(&opts);
    const char *out_path = NULL;
    int i = 1;

#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif

    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        const char *flag = argv[i];
        if (strcmp(flag, "--") == 0) {
            i++;
            break;
        }
        if (strcmp(flag, "-h") == 0 || strcmp(flag, "--help") == 0) {
            usage(argv[0]);
            return 0;
        }
        if (strcmp(flag, "-v") == 0 || strcmp(flag, "--version") == 0) {
            printf("dell1250c-hbpl %s\n", VERSION);
            return 0;
        }
        const char *val = (flag[2] != '\0') ? (flag + 2) : (i + 1 < argc ? argv[++i] : NULL);
        if (!val) {
            fprintf(stderr, "Missing argument for %s\n", flag);
            return 1;
        }
        switch (flag[1]) {
            case 'm':
                opts.media_code = parse_media(val);
                break;
            case 'n':
                opts.copies = atoi(val);
                if (opts.copies < 1) opts.copies = 1;
                break;
            case 'u':
                if (sscanf(val, "%d,%d,%d,%d",
                           &opts.clip[0], &opts.clip[1], &opts.clip[2], &opts.clip[3]) != 4) {
                    fprintf(stderr, "Invalid -u margin specification: %s\n", val);
                    return 1;
                }
                break;
            case 'J':
                if (val[0]) opts.filename = val;
                break;
            case 'U':
                if (val[0]) opts.username = val;
                break;
            case 'H':
                if (val[0]) opts.hostname = val;
                break;
            case 'o':
                out_path = val;
                break;
            default:
                fprintf(stderr, "Unknown option: %s\n", flag);
                usage(argv[0]);
                return 1;
        }
        i++;
    }

    FILE *out = stdout;
    if (out_path) {
        out = fopen(out_path, "wb");
        if (!out) {
            perror(out_path);
            return 1;
        }
    }

    int rc = 0;
    if (i >= argc) {
        rc = hbpl1_encode_stream(stdin, out, &opts);
    } else {
        for (; i < argc; i++) {
            FILE *in = fopen(argv[i], "rb");
            if (!in) {
                perror(argv[i]);
                rc = 1;
                break;
            }
            rc = hbpl1_encode_stream(in, out, &opts);
            fclose(in);
            if (rc != 0) break;
        }
    }

    if (out_path) fclose(out);
    return rc == 0 ? 0 : 1;
}
