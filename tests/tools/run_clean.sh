#!/bin/sh
# run_clean.sh - tests scripts/librefish-clean.py (photo metadata removal).
# Plants private data in copies of the test photos, cleans them, and checks
# that the private data is gone and the picture data is unchanged.
# Usage: tests/tools/run_clean.sh       Needs python3 only.
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="$(mktemp -d)" || exit 1
trap 'rm -rf "$WORK"' EXIT
python3 - "$HERE/../../scripts/librefish-clean.py" "$HERE/../smoke/images" "$WORK" <<'PY'
import os, struct, subprocess, sys, zlib
tool, images, work = sys.argv[1:]
fails = 0
def ok(name, good):
    global fails
    print(("PASS  " if good else "FAIL  ") + name)
    fails += not good
def run(*args):
    return subprocess.run([sys.executable, tool, *args], capture_output=True, text=True)
def read(p):
    with open(p, "rb") as f: return f.read()
def put(name, data):
    p = os.path.join(work, name)
    with open(p, "wb") as f: f.write(data)
    return p

# EXIF: orientation 6, a GPS pointer, and the word SECRET
def exif(order):
    c = "<" if order == b"II" else ">"
    body = order + struct.pack(c + "HIH", 42, 8, 2)
    body += struct.pack(c + "HHIHH", 0x0112, 3, 1, 6, 0) + struct.pack(c + "HHII", 0x8825, 4, 1, 38)
    return body + struct.pack(c + "I", 0) + b"SECRET"
small = struct.pack("<2sHIHHHIHHI", b"II", 42, 8, 1, 0x0112, 3, 1, 6, 0, 0)
seg = lambda m, b: bytes([0xFF, m]) + struct.pack(">H", len(b) + 2) + b
chunk = lambda n, b: struct.pack(">I", len(b)) + n + b + struct.pack(">I", zlib.crc32(n + b))
riff = lambda n, b: n + struct.pack("<I", len(b)) + b + b"\0" * (len(b) & 1)

jpg, png, webp = (read(os.path.join(images, "fish." + e)) for e in ("jpg", "png", "webp"))
base = {e: run("-o", os.path.join(work, "base"), os.path.join(images, "fish." + e)) for e in ("jpg", "png", "webp")}
plain = {e: read(os.path.join(work, "base", "fish." + e)) for e in base}
dirty = {
    "jpg": jpg[:2] + seg(0xE1, b"Exif\0\0" + exif(b"MM")) + seg(0xE1, b"http://ns.adobe.com/xap/1.0/\0SECRET")
           + seg(0xED, b"Photoshop SECRET") + seg(0xFE, b"SECRET") + jpg[2:] + b"SECRET video",
    "png": png[:33] + chunk(b"tEXt", b"Author\0SECRET") + chunk(b"tIME", b"SECRET!") + chunk(b"eXIf", exif(b"II"))
           + png[33:] + b"SECRET",
}
inner = webp[12:] + riff(b"EXIF", exif(b"II")) + riff(b"XMP ", b"SECRET!")
dirty["webp"] = b"RIFF" + struct.pack("<I", len(inner) + 4) + b"WEBP" + inner + b"SECRET"

for e, data in dirty.items():
    p = put("photo." + e, data)
    r = run("--check", p)
    ok(f"{e}: --check finds the GPS location", r.returncode == 1 and "GPS location" in r.stdout)
    r = run(p)
    out = read(os.path.join(work, "photo-clean." + e)) if r.returncode == 0 else b""
    ok(f"{e}: private data is gone", bool(out) and b"SECRET" not in out)
    ok(f"{e}: orientation is kept", small in out)
    ok(f"{e}: the original is untouched", read(p) == data)
    ok(f"{e}: a clean photo passes --check", run("--check", os.path.join(work, "photo-clean." + e)).returncode == 0)
    ok(f"{e}: refuses to overwrite a copy", run(p).returncode == 1)
    ok(f"{e}: --in-place gives the same result", run("-i", p).returncode == 0 and read(p) == out)
    # without the orientation block, the rest equals the cleaned plain photo
    bare = out.replace(seg(0xE1, b"Exif\0\0" + small), b"").replace(chunk(b"eXIf", small), b"").replace(riff(b"EXIF", small), b"")
    ok(f"{e}: picture data unchanged", bare[8:] == plain[e][8:])

for name, data in {"empty.jpg": b"", "text.jpg": b"hello", "cut.jpg": jpg[:len(jpg) // 2], "cut.png": png[:40],
                   "cut.webp": webp[:30], "soi.jpg": b"\xff\xd8", "ff.jpg": b"\xff\xd8" + b"\xff" * 50}.items():
    p = put(name, data)
    r = run("-i", p)
    ok(f"{name}: refused cleanly, file untouched", r.returncode == 1 and "Traceback" not in r.stderr and read(p) == data)
ok("missing file", run(os.path.join(work, "nope.jpg")).returncode == 1)
print("ALL PASSED" if not fails else f"{fails} FAILED")
sys.exit(fails > 0)
PY
