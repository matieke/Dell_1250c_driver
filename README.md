# Dell 1250c Linux Printer Driver (HBPLv1)

A standalone, zero-dependency Linux CUPS driver for the **Dell 1250c** color laser printer, implementing the **HBPLv1** (Host-Based Printer Language v1) wire protocol.

Unlike legacy `foo2hbpl1` setups, this driver does **not** require `foomatic-rip` or `libjbig-dev`—it provides a native CUPS filter (`dell1250c-filter`) that uses Ghostscript and a self-contained C encoder (`dell1250c-hbpl`), along with a stream decoder/verifier (`dell1250c-decode`).

## Components

| File | Description |
| :--- | :--- |
| `src/hbpl1.h`, `src/hbpl1_enc.c` | HBPLv1 encoder (PJL job headers, page headers, LZ/Huffman/diff compression) |
| `src/main.c` | `dell1250c-hbpl` CLI converting `P4` (PBM), `P5` (PGM), `P6` (PPM), and `P7` (PAM CMYK) to HBPLv1 |
| `src/hbpl1_dec.c` | `dell1250c-decode` stream verifier and decoder (extracts metadata or decodes back to PAM/PGM) |
| `filter/dell1250c-filter` | Native CUPS filter for `application/vnd.cups-pdf` and `application/vnd.cups-postscript` |
| `ppd/Dell-1250c.ppd` | CUPS PPD 4.3 definition for Dell 1250c (600 DPI, CMYK/Grayscale, 11 paper sizes, media types) |
| `tests/run_tests.py` | Automated round-trip encode/decode & CUPS filter test suite |

## Prerequisites (Linux)

- C compiler (`gcc` or `clang`) and `make`
- `ghostscript` (`gs`)
- `cups`

On Debian / Ubuntu:
```bash
sudo apt update
sudo apt install build-essential ghostscript cups
```

On Fedora / RHEL:
```bash
sudo dnf install gcc make ghostscript cups
```

## Build, Test, and Install

```bash
make
make test
sudo ./install.sh
```

Or manually:
```bash
make
sudo make install
sudo systemctl restart cups
```

## CUPS Setup

1. Connect the Dell 1250c via USB (USB Vendor ID `0x413c`).
2. Open the CUPS web interface at `http://localhost:631`.
3. Go to **Administration** -> **Add Printer**.
4. Select the Dell 1250c printer and choose **Dell** -> **Dell 1250c HBPLv1** (or upload `ppd/Dell-1250c.ppd`).

### Command-Line Setup Example

```bash
lpadmin -p Dell_1250c -E \
  -v "$(lpinfo -v | awk '/Dell.*1250c|413c/ {print $2; exit}')" \
  -P /usr/share/cups/model/Dell/Dell-1250c.ppd
```

## Manual Testing / CLI Usage

Convert a PDF or PostScript file directly to an HBPLv1 `.prn` stream:
```bash
gs -q -dBATCH -dSAFER -dQUIET -dNOPAUSE -dFIXEDMEDIA -dPDFFitPage \
   -r600x600 -g5100x6600 -sDEVICE=pamcmyk32 -sOutputFile=- input.pdf \
  | dell1250c-hbpl -m plain > output.hbpl
```

Inspect or decode an HBPLv1 stream:
```bash
dell1250c-decode --info output.hbpl
dell1250c-decode -o decoded output.hbpl   # writes decoded_p1.pam / .pgm
```
