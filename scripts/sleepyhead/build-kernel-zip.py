#!/usr/bin/env python3
"""Package qualified Exynos 990 boot and DTBO pairs in one recovery ZIP."""

import argparse
import gzip
import hashlib
import io
import json
import re
import struct
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

META = "META-INF/com/google/android"
MAP = Path(__file__).with_name("exynos990-devices.json")


def require(condition, description):
    if not condition:
        raise ValueError(description)


def fit_kernel(blob):
    require(len(blob) >= 40, "Invalid FIT header")
    magic, total, start, strings, _, _, _, _, strings_size, struct_size = struct.unpack_from(
        ">10I", blob
    )
    require(magic == 0xD00DFEED and total <= len(blob), "Missing kernel 7 boot FIT")
    require(40 <= start <= start + struct_size <= total, "Invalid FIT structure")
    require(40 <= strings <= strings + strings_size <= total, "Invalid FIT strings")
    end = start + struct_size
    path = []
    kernel = None
    compression = None
    while start + 4 <= end:
        token, = struct.unpack_from(">I", blob, start)
        start += 4
        if token == 1:
            stop = blob.index(b"\0", start, end)
            path.append(blob[start:stop])
            start = (stop + 4) & ~3
        elif token == 2:
            require(path, "Invalid FIT node stack")
            path.pop()
        elif token == 3:
            require(start + 8 <= end, "Truncated FIT property")
            size, name = struct.unpack_from(">2I", blob, start)
            start += 8
            require(start + size <= end and name < strings_size, "FIT property outside bounds")
            if path == [b"", b"images", b"kernel"]:
                stop = blob.index(b"\0", strings + name, strings + strings_size)
                property_name = blob[strings + name:stop]
                if property_name == b"data":
                    kernel = blob[start:start + size]
                elif property_name == b"compression":
                    compression = blob[start:start + size].rstrip(b"\0")
            start = (start + size + 3) & ~3
        elif token == 9:
            break
        elif token != 4:
            raise ValueError("Unknown FIT token")
    require(kernel and compression in (b"none", b"gzip"), "Missing kernel data in the FIT")
    return kernel, compression


def validate_boot(image, board, common_image):
    require(len(image) >= 2048 and image[:8] == b"ANDROID!", "Invalid boot header")
    page_size, version = struct.unpack_from("<2I", image, 36)
    require(page_size == 2048 and version == 2, "Expected Samsung Android boot v2")
    require(image[48:64].split(b"\0")[0] == board.encode(), f"Boot board must be {board}")
    section_sizes = [struct.unpack_from("<I", image, offset)[0]
                     for offset in (8, 16, 24, 1632, 1648)]
    kernel, ramdisk, second, recovery_dtbo, dtb = section_sizes
    require(kernel and ramdisk and dtb and not second and not recovery_dtbo,
            "Expected a kernel, ramdisk and board DT table")
    offset = page_size
    digest = hashlib.sha1()
    for size in section_sizes:
        require(offset + size <= len(image), "Truncated boot section")
        digest.update(image[offset:offset + size])
        digest.update(struct.pack("<I", size))
        offset += (size + page_size - 1) // page_size * page_size
    require(offset == len(image), "Unexpected boot footer")
    require(image[576:596] == digest.digest(), "Invalid boot image section checksum")
    kernel_section = image[page_size:page_size + kernel]
    if kernel_section != common_image:
        start = page_size + (kernel + page_size - 1) // page_size * page_size
        payload, compression = fit_kernel(image[start:start + ramdisk])
        if compression == b"gzip":
            with gzip.GzipFile(fileobj=io.BytesIO(payload)) as uncompressed:
                payload = uncompressed.read(len(common_image) + 1)
        require(payload == common_image, "Boot does not contain the qualified common Image")


def validate_dtbo(image, codename):
    require(32 <= len(image) <= 8388608, "DTBO size invalid")
    magic, total, header, stride, count, entries, page, version = struct.unpack_from(">8I", image)
    require(magic == 0xD7B7AB1E and header == stride == 32 and version == 0,
            "Invalid Samsung DTBO table")
    end = entries + count * stride
    require(count and 32 <= entries < end <= total <= len(image) and page in (2048, 4096),
            "DTBO table bounds invalid")
    require(not image[total:].strip(b"\x00\xff"), "Unexpected data after DTBO table")
    families = {codename.upper().encode(), codename.removesuffix("lte").upper().encode()}
    for index in range(count):
        size, offset = struct.unpack_from(">2I", image, entries + index * stride)
        require(end <= offset and 4 <= size <= total - offset, "DTBO payload out of bounds")
        dtb = image[offset:offset + size]
        require(dtb[:4] == b"\xd0\x0d\xfe\xed", "Invalid DTBO payload")
        require(any(b"samsung," + family + b" " in dtb for family in families),
                f"DTBO does not describe {codename}")


def add_entry(archive, name, contents, permission=0o644):
    entry = ZipInfo(name)
    entry.external_attr = (0o100000 | permission) << 16
    archive.writestr(entry, contents, compress_type=ZIP_DEFLATED, compresslevel=6)


def build(pairs, image, output):
    devices = json.loads(MAP.read_text())
    absent = [code for code in devices if any(
        not (pairs / code / filename).is_file() for filename in ("boot.img", "dtbo.img")
    )]
    require(not absent, "Missing complete boot/DTBO pairs for: " + ", ".join(absent))
    common_image = image.read_bytes()
    require(common_image[56:60] == b"ARMd" and b"Linux version 7." in common_image,
            "A compiled Linux 7 ARM64 Image is required")
    rows = []
    for code, device in devices.items():
        model = device["model"]
        require(re.fullmatch(r"[a-z0-9]+", code) and re.fullmatch(r"SM-[A-Z0-9]+", model),
                "Invalid device identity")
        rows.append(f"{code} {model} {model.removeprefix('SM-')}\n")
    created = False
    try:
        with output.open("xb") as file:
            created = True
            with ZipFile(file, "w") as archive:
                installer = Path(__file__).with_name("recovery-update-binary").read_bytes()
                add_entry(archive, f"{META}/update-binary", installer, 0o755)
                add_entry(archive, f"{META}/updater-script", b"# Installed by update-binary.\n")
                add_entry(archive, "files/devices.tsv", "".join(rows).encode())
                for code, device in devices.items():
                    boot = (pairs / code / "boot.img").read_bytes()
                    dtbo = (pairs / code / "dtbo.img").read_bytes()
                    validate_boot(boot, device["boot_board"], common_image)
                    validate_dtbo(dtbo, code)
                    directory = f"files/{code}"
                    add_entry(archive, f"{directory}/boot.img", boot)
                    add_entry(archive, f"{directory}/dtbo.img", dtbo)
                    checksums = (f"{hashlib.sha256(boot).hexdigest()}  boot.img\n"
                                 f"{hashlib.sha256(dtbo).hexdigest()}  dtbo.img\n")
                    add_entry(archive, f"{directory}/SHA256SUMS", checksums.encode())
    except Exception:
        if created:
            output.unlink()
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pairs", type=Path, help="Directory with a boot and DTBO pair per device")
    parser.add_argument("image", type=Path, help="Qualified shared Linux 7 Image")
    parser.add_argument("output", type=Path, help="New recovery ZIP")
    args = parser.parse_args()
    try:
        build(args.pairs, args.image, args.output)
    except (EOFError, OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
