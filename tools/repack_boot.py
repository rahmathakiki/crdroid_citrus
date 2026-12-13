#!/usr/bin/env python3
"""
Repack an Android boot.img (header v0-v2) with a new kernel.

Keeps the stock header, ramdisk, second and dtb sections. Replaces the kernel
section, gzips a raw Image automatically, and recomputes the header id (SHA1)
the same way AOSP mkbootimg does.

Usage:
  python3 tools/repack_boot.py --stock boot_stock.img --kernel out/arch/arm64/boot/Image --out boot.img
  python3 tools/repack_boot.py --stock boot_stock.img --kernel Image.gz --dtb new.dtb --out boot.img
"""
import argparse
import gzip
import hashlib
import struct
import sys

BOOT_MAGIC = b"ANDROID!"
HDR_SIZE_V0 = 1632
OFF_KERNEL_SIZE = 8
OFF_RAMDISK_SIZE = 16
OFF_SECOND_SIZE = 24
OFF_PAGE_SIZE = 36
OFF_HEADER_VERSION = 40
OFF_ID = 576
OFF_RECOVERY_DTBO_SIZE = 1632
OFF_RECOVERY_DTBO_OFFSET = 1636
OFF_HEADER_SIZE = 1644
OFF_DTB_SIZE = 1648
OFF_DTB_ADDR = 1652
GZIP_MAGIC = b"\x1f\x8b"


def align(n, page):
    return (n + page - 1) // page * page


def pad(data, page):
    return data + b"\x00" * (align(len(data), page) - len(data))


def parse(data):
    if data[:8] != BOOT_MAGIC:
        sys.exit("error: stock bukan boot image Android (magic tidak cocok)")
    version = struct.unpack_from("<I", data, OFF_HEADER_VERSION)[0]
    if version > 2:
        sys.exit(f"error: header v{version} belum didukung, script ini untuk v0-v2")
    page = struct.unpack_from("<I", data, OFF_PAGE_SIZE)[0]
    ks = struct.unpack_from("<I", data, OFF_KERNEL_SIZE)[0]
    rs = struct.unpack_from("<I", data, OFF_RAMDISK_SIZE)[0]
    ss = struct.unpack_from("<I", data, OFF_SECOND_SIZE)[0]
    dtb_size = 0
    if version >= 2:
        dtb_size = struct.unpack_from("<I", data, OFF_DTB_SIZE)[0]
    rdtbo_size = 0
    if version >= 1:
        rdtbo_size = struct.unpack_from("<I", data, OFF_RECOVERY_DTBO_SIZE)[0]
    hdr_size = struct.unpack_from("<I", data, OFF_HEADER_SIZE)[0] if version >= 1 else HDR_SIZE_V0
    return dict(version=version, page=page, ks=ks, rs=rs, ss=ss,
                dtb_size=dtb_size, rdtbo_size=rdtbo_size, hdr_size=hdr_size)


def sections(data, info):
    """Return (header_bytes, kernel, ramdisk, second, recovery_dtbo, dtb) from stock."""
    page = info["page"]
    off = page  # header occupies first page
    out = {}
    for name, size in [("kernel", info["ks"]), ("ramdisk", info["rs"]), ("second", info["ss"])]:
        out[name] = data[off:off + size]
        off += align(size, page)
    if info["version"] >= 1:
        out["recovery_dtbo"] = data[off:off + info["rdtbo_size"]]
        off += align(info["rdtbo_size"], page)
    if info["version"] >= 2:
        out["dtb"] = data[off:off + info["dtb_size"]]
    return out


def compute_id(sec, info):
    h = hashlib.sha1()
    for name in ["kernel", "ramdisk", "second"]:
        h.update(sec[name])
        h.update(struct.pack("<I", len(sec[name])))
    if info["version"] >= 1:
        h.update(sec["recovery_dtbo"])
        h.update(struct.pack("<I", len(sec["recovery_dtbo"])))
    if info["version"] >= 2:
        h.update(sec["dtb"])
        h.update(struct.pack("<I", len(sec["dtb"])))
    return h.digest()  # 20 bytes, rest of 32-byte id field stays zero


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--stock", required=True, help="boot.img stock sebagai template")
    ap.add_argument("--kernel", required=True, help="kernel baru: Image atau Image.gz")
    ap.add_argument("--dtb", help="dtb baru (opsional, default pakai dtb stock)")
    ap.add_argument("--out", required=True, help="output boot.img")
    args = ap.parse_args()

    stock = open(args.stock, "rb").read()
    info = parse(stock)
    sec = sections(stock, info)

    kernel = open(args.kernel, "rb").read()
    if not kernel.startswith(GZIP_MAGIC):
        kernel = gzip.compress(kernel, compresslevel=9, mtime=0)
    sec["kernel"] = kernel

    if args.dtb:
        if info["version"] < 2:
            sys.exit("error: --dtb hanya untuk header v2 ke atas")
        sec["dtb"] = open(args.dtb, "rb").read()
        info["dtb_size"] = len(sec["dtb"])

    info["ks"] = len(sec["kernel"])
    info["rs"] = len(sec["ramdisk"])
    info["ss"] = len(sec["second"])

    page = info["page"]
    header = bytearray(stock[:info["hdr_size"]])
    struct.pack_into("<I", header, OFF_KERNEL_SIZE, info["ks"])
    struct.pack_into("<I", header, OFF_RAMDISK_SIZE, info["rs"])
    struct.pack_into("<I", header, OFF_SECOND_SIZE, info["ss"])
    if info["version"] >= 2:
        struct.pack_into("<I", header, OFF_DTB_SIZE, info["dtb_size"])
    header[OFF_ID:OFF_ID + 32] = compute_id(sec, info).ljust(32, b"\x00")

    body = bytearray(pad(bytes(header), page))
    body += pad(sec["kernel"], page)
    body += pad(sec["ramdisk"], page)
    body += pad(sec["second"], page)
    if info["version"] >= 1:
        body += pad(sec["recovery_dtbo"], page)
    if info["version"] >= 2:
        body += pad(sec["dtb"], page)

    open(args.out, "wb").write(bytes(body))
    print(f"ok: {args.out} ({len(body)} bytes), kernel {info['ks']} bytes, dtb {info['dtb_size']} bytes")


if __name__ == "__main__":
    main()
