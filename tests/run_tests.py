#!/usr/bin/env python3
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN_DIR = os.path.join(ROOT, "bin")
EXE = ".exe" if os.name == "nt" else ""
ENC = os.path.join(BIN_DIR, f"dell1250c-hbpl{EXE}")
DEC = os.path.join(BIN_DIR, f"dell1250c-decode{EXE}")
FILTER = os.path.join(ROOT, "filter", "dell1250c-filter")


def run(cmd, input_bytes=None, env=None):
    res = subprocess.run(cmd, input=input_bytes, capture_output=True, env=env)
    if res.returncode != 0:
        raise AssertionError(
            f"Command failed ({res.returncode}): {' '.join(cmd)}\n"
            f"STDERR:\n{res.stderr.decode('utf-8', errors='replace')}"
        )
    return res.stdout, res.stderr


def parse_pgm(data):
    assert data.startswith(b"P5\n"), "Expected P5 PGM"
    idx = data.index(b"\n", 3)
    w, h = map(int, data[3:idx].split())
    idx2 = data.index(b"\n", idx + 1)
    maxval = int(data[idx + 1 : idx2])
    assert maxval == 255
    pixels = data[idx2 + 1 :]
    assert len(pixels) == w * h
    return w, h, pixels


def parse_pam(data):
    assert data.startswith(b"P7\n"), "Expected P7 PAM"
    end_idx = data.index(b"ENDHDR\n")
    hdr = data[:end_idx].decode("ascii").splitlines()
    meta = {}
    for line in hdr[1:]:
        k, v = line.split(None, 1)
        meta[k] = v
    w = int(meta["WIDTH"])
    h = int(meta["HEIGHT"])
    d = int(meta["DEPTH"])
    assert d == 4 and meta["TUPLTYPE"] == "CMYK"
    pixels = data[end_idx + len(b"ENDHDR\n") :]
    assert len(pixels) == w * h * 4
    return w, h, pixels


def test_grayscale_roundtrip(tmp):
    w, h = 123, 64  # non-multiple of 8 width
    w_pad = (w + 7) & ~7
    raw = bytearray()
    for y in range(h):
        for x in range(w):
            if (x // 8 + y // 8) % 2 == 0:
                raw.append((x * 3 + y * 5) & 0xFF)
            else:
                raw.append(255)
    p5 = f"P5\n{w} {h}\n255\n".encode("ascii") + bytes(raw)
    hbpl_path = os.path.join(tmp, "gray.hbpl")
    run([ENC, "-u", "0,0,0,0", "-o", hbpl_path], input_bytes=p5)

    out_prefix = os.path.join(tmp, "gray_dec")
    _, stderr = run([DEC, "--info", "-o", out_prefix, hbpl_path])
    assert b"GRAY" in stderr
    assert b"PJL SET RENDERMODE=GRAYSCALE\n" in open(hbpl_path, "rb").read()
    assert b"\r\n" not in open(hbpl_path, "rb").read().split(b"@PJL ENTER LANGUAGE=HBPL\n")[0]

    dw, dh, dpix = parse_pgm(open(f"{out_prefix}_p1.pgm", "rb").read())
    assert (dw, dh) == (w_pad, h)
    # Note: col 0 has the HBPLv1 1-pixel guard in encoded stream; verify cols 1..w-1 match
    for y in range(h):
        for x in range(1, w):
            assert dpix[y * dw + x] == raw[y * w + x], f"Mismatch at ({x},{y})"
    print("PASS: grayscale P5 round-trip")


def test_cmyk_roundtrip(tmp):
    w, h = 160, 48
    raw = bytearray()
    for y in range(h):
        for x in range(w):
            c = (x * 2) & 0xFF if y < 24 else 0
            m = (y * 5) & 0xFF
            yv = 200 if (x // 16) % 2 == 0 else 0
            k = 40 if x > 80 else 0
            raw.extend((c, m, yv, k))
    p7 = (
        f"P7\nWIDTH {w}\nHEIGHT {h}\nDEPTH 4\nMAXVAL 255\nTUPLTYPE CMYK\nENDHDR\n".encode("ascii")
        + bytes(raw)
    )
    hbpl_path = os.path.join(tmp, "cmyk.hbpl")
    run([ENC, "-u", "8,8,8,8", "-n", "3", "-m", "thick", "-J", "TestDoc", "-U", "alice", "-o", hbpl_path], input_bytes=p7)

    blob = open(hbpl_path, "rb").read()
    assert b"@PJL SET COPIES=3\n" in blob
    assert b'@PJL SET JOBATTR="@MSIP=THICK"\n' in blob
    assert b"@PJL COMMENT DNAME=TestDoc\n" in blob
    assert b'@PJL SET JOBATTR="@LUNA=alice"\n' in blob
    assert b"@PJL SET RENDERMODE=COLOR\n" in blob

    out_prefix = os.path.join(tmp, "cmyk_dec")
    _, stderr = run([DEC, "--info", "-o", out_prefix, hbpl_path])
    assert b"CMYK" in stderr

    dw, dh, dpix = parse_pam(open(f"{out_prefix}_p1.pam", "rb").read())
    assert (dw, dh) == (w, h)
    # Check interior (outside 8px clip margins)
    for y in range(8, h - 8):
        for x in range(8, w - 8):
            off_in = (y * w + x) * 4
            off_out = (y * dw + x) * 4
            assert dpix[off_out : off_out + 4] == raw[off_in : off_in + 4], f"CMYK mismatch at ({x},{y})"
    print("PASS: CMYK P7 round-trip & PJL options")


def test_multipage_and_pbm(tmp):
    w, h = 64, 32
    row_bytes = w // 8
    page1 = f"P4\n{w} {h}\n".encode("ascii") + (b"\xAA\x55" * (row_bytes // 2) * h)
    page2 = f"P5\n{w} {h}\n255\n".encode("ascii") + (b"\x80" * (w * h))
    hbpl_path = os.path.join(tmp, "multi.hbpl")
    run([ENC, "-o", hbpl_path], input_bytes=page1 + page2)

    _, stderr = run([DEC, "--info", hbpl_path])
    txt = stderr.decode("utf-8")
    assert "Page 1:" in txt and "Page 2:" in txt, f"Expected 2 pages, got:\n{txt}"
    print("PASS: multi-page PBM+PGM")


def test_paper_sizes(tmp):
    # Env10: 2475x5700 -> auto media ENVELOPE
    w, h = 2475, 16  # custom height -> custom paper
    p5 = f"P5\n{w} {h}\n255\n".encode("ascii") + (b"\xff" * (w * h))
    hbpl_path = os.path.join(tmp, "custom.hbpl")
    run([ENC, "-o", hbpl_path], input_bytes=p5)
    _, stderr = run([DEC, "--info", hbpl_path])
    assert b"paper=0x1fe" in stderr
    print("PASS: custom paper size detection")


def test_cups_filter_with_gs(tmp):
    if os.name == "nt" or not shutil.which("gs"):
        print("SKIP: CUPS filter end-to-end test (requires Linux + Ghostscript)")
        return
    ps_path = os.path.join(tmp, "test.ps")
    with open(ps_path, "w") as f:
        f.write("%!PS-Adobe-3.0\n/Helvetica findfont 24 scalefont setfont\n72 720 moveto (Dell 1250c Test) show\nshowpage\n")
    filter_copy = os.path.join(tmp, "dell1250c-filter")
    with open(FILTER, "rb") as src, open(filter_copy, "wb") as dst:
        dst.write(src.read().replace(b"\r\n", b"\n"))
    os.chmod(filter_copy, 0o755)
    env = os.environ.copy()
    env["PATH"] = BIN_DIR + os.pathsep + env.get("PATH", "")
    env["PPD"] = os.path.join(ROOT, "ppd", "Dell-1250c.ppd")
    hbpl_bytes, stderr = run([filter_copy, "1", "tester", "TestJob", "1", "PageSize=A4 ColorModel=CMYK MediaType=Plain", ps_path], env=env)
    hbpl_path = os.path.join(tmp, "cups_a4.hbpl")
    with open(hbpl_path, "wb") as f:
        f.write(hbpl_bytes)
    _, dec_err = run([DEC, "--info", hbpl_path])
    txt = dec_err.decode("utf-8")
    assert "4968x7016 CMYK" in txt and "paper=0x04" in txt, f"Unexpected filter output:\n{txt}"
    print("PASS: CUPS filter + Ghostscript A4 CMYK end-to-end")


def main():
    with tempfile.TemporaryDirectory() as tmp:
        test_grayscale_roundtrip(tmp)
        test_cmyk_roundtrip(tmp)
        test_multipage_and_pbm(tmp)
        test_paper_sizes(tmp)
        test_cups_filter_with_gs(tmp)
    print("All tests passed!")


if __name__ == "__main__":
    main()
