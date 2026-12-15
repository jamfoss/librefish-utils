#!/usr/bin/env python3
"""librefish-clean - remove hidden metadata from photos before sharing them.

This removes all of it from JPEG, PNG and WebP files.

The picture itself is copied untouched, never compressed again, so there is
no loss of quality. Two things are kept because the picture needs them - the
color profile, and the "this side up" mark of a turned photo.

Usage:
  librefish-clean.py PHOTO...              writes PHOTO-clean.jpg beside it
  librefish-clean.py -o DIR PHOTO...       writes the clean copies into DIR
  librefish-clean.py --in-place PHOTO...   replaces the files themselves
  librefish-clean.py --check PHOTO...      only lists what is hidden inside

A folder stands for every photo in it, -f overwrites existing copies.
Needs only Python 3. It cannot remove what is visible in the picture
(a face, a licence plate), and the file name is kept.
Exit status: 0 done (--check: nothing hidden), 1 a file failed (--check:
something is hidden), 2 bad usage.
"""

import argparse
import os
import struct
import sys
import tempfile
import zlib

SUFFIXES = (".jpg", ".jpeg", ".png", ".webp")


class PhotoError(Exception):
    """The file is damaged or not a supported photo."""


# ---- EXIF: only read to find the orientation and whether GPS is there ----


def read_exif(tiff):
    """(orientation 1-8, has_gps) from a raw EXIF block; (1, False) if odd."""
    order = {b"II": "<", b"MM": ">"}.get(tiff[:2])
    orientation, gps = 1, False
    try:
        start = struct.unpack(order + "I", tiff[4:8])[0]
        count = struct.unpack(order + "H", tiff[start : start + 2])[0]
        for i in range(count):
            entry = tiff[start + 2 + 12 * i : start + 14 + 12 * i]
            tag = struct.unpack(order + "H", entry[:2])[0]
            if tag == 0x0112:
                orientation = struct.unpack(order + "H", entry[8:10])[0]
            elif tag == 0x8825:
                gps = True
    except (struct.error, TypeError):
        pass
    return (orientation if 1 <= orientation <= 8 else 1), gps


def small_exif(orientation):
    """An EXIF block holding the orientation and nothing else."""
    return struct.pack(
        "<2sHIHHHIHHI", b"II", 42, 8, 1, 0x0112, 3, 1, orientation, 0, 0
    )


def exif_label(gps):
    return "EXIF with GPS location" if gps else "EXIF (date, device, settings)"


# ---- One function per format: bytes -> (clean bytes, [what was removed]) ----


def clean_jpeg(data):
    out, removed, orientation = [], [], 1
    pos = 2
    while True:
        if pos + 2 > len(data) or data[pos] != 0xFF:
            raise PhotoError("damaged JPEG")
        marker = data[pos + 1]
        if marker == 0xFF:  # padding before a marker
            pos += 1
            continue
        if marker == 0xD9:  # end of the picture
            if len(data) > pos + 2:
                removed.append(
                    "data after the picture (e.g. a video or preview)"
                )
            break
        if pos + 4 > len(data):
            raise PhotoError("damaged JPEG")
        size = struct.unpack(">H", data[pos + 2 : pos + 4])[0]
        end = pos + 2 + size
        if size < 2 or end > len(data):
            raise PhotoError("damaged JPEG")
        body = data[pos + 4 : end]
        if marker == 0xE0 and body.startswith(b"JFIF\0") and len(body) >= 14:
            out.append(
                b"\xff\xe0\x00\x10" + body[:12] + b"\0\0"
            )  # no thumbnail
        elif marker == 0xE2 and body.startswith(b"ICC_PROFILE\0"):
            out.append(data[pos:end])
        elif marker == 0xEE and body.startswith(b"Adobe"):  # color format
            out.append(data[pos:end])
        elif marker == 0xE1 and body.startswith(b"Exif\0"):
            turned, gps = read_exif(body[6:])
            orientation = turned if turned != 1 else orientation
            if body[6:] != small_exif(turned):
                removed.append(exif_label(gps))
        elif 0xE0 <= marker <= 0xEF:
            kind = (
                "XMP"
                if b"ns.adobe.com" in body[:40]
                else f"APP{marker - 0xE0} block"
            )
            removed.append(kind)
        elif marker == 0xFE:
            removed.append("comment")
        else:
            out.append(data[pos:end])
        pos = end
        if marker == 0xDA:  # picture data runs to the next marker
            begin = pos
            while True:
                pos = data.find(b"\xff", pos)
                if pos < 0 or pos + 1 >= len(data):
                    raise PhotoError("damaged JPEG (cut short)")
                if data[pos + 1] == 0 or 0xD0 <= data[pos + 1] <= 0xD7:
                    pos += 2
                else:
                    break
            out.append(data[begin:pos])
    # the orientation goes after the JFIF block, which must stay first
    if orientation != 1:
        block = b"Exif\0\0" + small_exif(orientation)
        at = 1 if out and out[0].startswith(b"\xff\xe0") else 0
        out.insert(at, b"\xff\xe1" + struct.pack(">H", len(block) + 2) + block)
    return b"\xff\xd8" + b"".join(out) + b"\xff\xd9", removed


PNG_KEEP = {
    b"IHDR",
    b"PLTE",
    b"IDAT",
    b"IEND",
    b"tRNS",
    b"gAMA",
    b"cHRM",
    b"sRGB",
    b"iCCP",
    b"cICP",
    b"sBIT",
    b"bKGD",
    b"pHYs",
    b"acTL",
    b"fcTL",
    b"fdAT",
}


def png_chunk(name, body):
    return (
        struct.pack(">I", len(body))
        + name
        + body
        + struct.pack(">I", zlib.crc32(name + body))
    )


def clean_png(data):
    out, removed, pos, name = [data[:8]], [], 8, b""
    while name != b"IEND":
        if pos + 12 > len(data):
            raise PhotoError("damaged PNG")
        size = struct.unpack(">I", data[pos : pos + 4])[0]
        name, end = data[pos + 4 : pos + 8], pos + 12 + size
        if end > len(data):
            raise PhotoError("damaged PNG")
        if name in PNG_KEEP:
            out.append(data[pos:end])
        elif name == b"eXIf":
            turned, gps = read_exif(data[pos + 8 : end - 4])
            if turned != 1:
                out.append(png_chunk(b"eXIf", small_exif(turned)))
            if data[pos + 8 : end - 4] != small_exif(turned):
                removed.append(exif_label(gps))
        elif name in (b"tEXt", b"zTXt", b"iTXt"):
            removed.append(
                "text: "
                + data[pos + 8 : end - 4].split(b"\0")[0][:40].decode("latin-1")
            )
        else:
            removed.append(name.decode("latin-1") + " block")
        pos = end
    if pos < len(data):
        removed.append("data after the picture")
    return b"".join(out), removed


WEBP_KEEP = {b"VP8 ", b"VP8L", b"VP8X", b"ALPH", b"ANIM", b"ANMF", b"ICCP"}


def clean_webp(data):
    chunks, removed, orientation = [], [], 1
    total = 8 + struct.unpack("<I", data[4:8])[0]
    if total > len(data) or total < 12:
        raise PhotoError("damaged WebP")
    if len(data) > total:
        removed.append("data after the picture")
    pos = 12
    while pos + 8 <= total:
        name, size = (
            data[pos : pos + 4],
            struct.unpack("<I", data[pos + 4 : pos + 8])[0],
        )
        body = data[pos + 8 : pos + 8 + size]
        if pos + 8 + size > total:
            raise PhotoError("damaged WebP")
        if name in WEBP_KEEP:
            chunks.append([name, body])
        elif name == b"EXIF":
            tiff = body[6:] if body.startswith(b"Exif\0\0") else body
            orientation, gps = read_exif(tiff)
            if tiff != small_exif(orientation):
                removed.append(exif_label(gps))
        else:
            removed.append(
                "XMP"
                if name == b"XMP "
                else name.decode("latin-1").strip() + " block"
            )
        pos += 8 + size + (size & 1)
    if not any(name in (b"VP8 ", b"VP8L", b"ANMF") for name, _ in chunks):
        raise PhotoError("damaged WebP (no picture)")
    for chunk in chunks:
        if chunk[0] == b"VP8X" and chunk[1]:  # flags: 0x08 EXIF, 0x04 XMP
            flags = chunk[1][0] & ~0x0C | (0x08 if orientation != 1 else 0)
            chunk[1] = bytes([flags]) + chunk[1][1:]
    if orientation != 1:
        chunks.append([b"EXIF", small_exif(orientation)])
    body = b"WEBP" + b"".join(
        name + struct.pack("<I", len(part)) + part + b"\0" * (len(part) & 1)
        for name, part in chunks
    )
    return b"RIFF" + struct.pack("<I", len(body)) + body, removed


def clean(data):
    """Pick the format from the content, never from the file name."""
    if data.startswith(b"\xff\xd8"):
        return clean_jpeg(data)
    if data.startswith(b"\x89PNG\r\n\x1a\n"):
        return clean_png(data)
    if data[:4] == b"RIFF" and data[8:12] == b"WEBP":
        return clean_webp(data)
    raise PhotoError(
        "not a JPEG, PNG or WebP photo (convert HEIC and others first)"
    )


# ---- Files ----


def photos_in(paths):
    for path in paths:
        if os.path.isdir(path):
            yield from (
                os.path.join(path, n)
                for n in sorted(os.listdir(path))
                if n.lower().endswith(SUFFIXES)
            )
        else:
            yield path


def write_file(path, data, mode):
    """Write beside the target, then rename: never a half-written photo."""
    fd, tmp = tempfile.mkstemp(
        dir=os.path.dirname(path) or ".", prefix=".clean-"
    )
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data)
        os.chmod(tmp, mode)
        os.replace(tmp, path)
    except BaseException:
        os.unlink(tmp)
        raise


def main():
    parser = argparse.ArgumentParser(
        description="Remove hidden metadata (GPS, date, device ...) from JPEG, "
        "PNG and WebP photos."
    )
    where = parser.add_mutually_exclusive_group()
    where.add_argument(
        "-o", "--output", metavar="DIR", help="write the clean copies into DIR"
    )
    where.add_argument(
        "-i",
        "--in-place",
        action="store_true",
        help="replace the files themselves",
    )
    where.add_argument(
        "-c",
        "--check",
        action="store_true",
        help="only list what is hidden inside",
    )
    parser.add_argument(
        "-f", "--force", action="store_true", help="overwrite existing copies"
    )
    parser.add_argument(
        "photos",
        nargs="+",
        metavar="PHOTO",
        help="a photo, or a folder of photos",
    )
    args = parser.parse_args()

    status = 0
    for path in photos_in(args.photos):
        try:
            with open(path, "rb") as f:
                data = f.read()
            result, removed = clean(data)
            found = ", ".join(dict.fromkeys(removed)) or "nothing hidden"
            found = "".join(c if c.isprintable() else "?" for c in found)
            if args.check:
                print(f"{path}: {found}")
                status = 1 if removed else status
                continue
            if args.in_place:
                target = os.path.realpath(path)
            elif args.output:
                os.makedirs(args.output, exist_ok=True)
                target = os.path.join(args.output, os.path.basename(path))
            else:
                stem, ext = os.path.splitext(path)
                target = f"{stem}-clean{ext}"
            if not args.in_place and os.path.exists(target) and not args.force:
                raise PhotoError(
                    f"{target} already exists (use -f to overwrite)"
                )
            write_file(target, result, os.stat(path).st_mode & 0o777)
            print(
                f"{path} -> {target}: removed {found}"
                if removed
                else f"{path} -> {target}: {found}"
            )
        except (PhotoError, OSError) as err:
            print(f"librefish-clean: {path}: {err}", file=sys.stderr)
            status = 1
    return status


if __name__ == "__main__":
    sys.exit(main())
