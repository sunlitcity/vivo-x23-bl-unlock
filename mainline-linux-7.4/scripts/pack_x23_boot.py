#!/usr/bin/env python3
"""
Pack & AVB-sign a Mainline Linux ARM64 Image into a vivo X23 (PD1809) boot.img.

Key vivo X23 ABL (LinuxLoader.efi) requirements handled automatically:
1. Patches ARM64 Image header offset 8 (text_offset) from 0x0 -> 0x80000.
2. Preserves stock boot.img outer header, 7 appended stock DTBs, and stock ramdisk
   so ABL's Device Tree & DTBO overlay check passes 100% reliably (mainline DTB
   is embedded inside the kernel via setup.c).
3. Compresses Image with pure FLG=0x00 gzip (NO FEXTRA flag!) whose compressed length
   is naturally divisible by 4 with zero trailing garbage before 0xd00dfeed.
4. Recomputes Android boot header SHA-1 ID, AVB Hash Descriptor digest, and signs
   the AVB VBMeta header using your custom RSA-2048 private key.

Usage:
  python3 pack_x23_boot.py \
      --template stock_or_signed_boot.img \
      --image build/arch/arm64/boot/Image \
      --key avb_custom_key.pem \
      --output boot_mainline_linux74.img
"""
import argparse
import gzip
import hashlib
import struct
import zlib
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding


def build_abl_safe_gzip(image_bytes: bytes) -> bytes:
    """Return a pure FLG=0x00 gzip stream whose length is a multiple of 4."""
    for lvl in (9, 8, 7, 6):
        cand = gzip.compress(image_bytes, compresslevel=lvl)
        if cand[3] == 0x00 and len(cand) % 4 == 0:
            return cand
    for pad_n in range(1, 64):
        cand = gzip.compress(image_bytes + (b"\x00" * pad_n), compresslevel=9)
        if cand[3] == 0x00 and len(cand) % 4 == 0:
            return cand
    raise RuntimeError("Failed to find FLG=0x00 4-byte-aligned gzip stream")


def main():
    ap = argparse.ArgumentParser(description="Pack mainline ARM64 Image for vivo X23 ABL")
    ap.add_argument("--template", required=True, help="Known-good vivo X23 boot.img (64 MiB with AVB footer)")
    ap.add_argument("--image", required=True, help="Compiled ARM64 arch/arm64/boot/Image")
    ap.add_argument("--key", required=True, help="Custom RSA-2048 PEM private key matching flashed vbmeta")
    ap.add_argument("--output", required=True, help="Output 64 MiB AVB-signed boot image")
    args = ap.parse_args()

    priv = serialization.load_pem_private_key(open(args.key, "rb").read(), password=None)
    good = open(args.template, "rb").read()
    psize = struct.unpack_from("<I", good, 36)[0]
    g_ksize = struct.unpack_from("<I", good, 8)[0]
    g_rsize = struct.unpack_from("<I", good, 16)[0]
    f_magic, f_vmaj, f_vmin, _, b_vb_off, b_vb_sz = struct.unpack_from(">4sIIQQQ", good, len(good) - 64)
    assert f_magic == b"AVBf", "Template boot.img does not have a valid AVBf footer"

    pad = lambda b: b if len(b) % psize == 0 else b + b"\x00" * (psize - len(b) % psize)

    decomp = zlib.decompressobj(16 + zlib.MAX_WBITS)
    _ = decomp.decompress(good[psize : psize + g_ksize])
    stock_dtbs = decomp.unused_data
    assert stock_dtbs[:4] == b"\xd0\x0d\xfe\xed", "Failed to locate stock appended DTBs"

    r_off = psize + len(pad(good[psize : psize + g_ksize]))
    stock_ramdisk = good[r_off : r_off + g_rsize]
    hdr = bytearray(good[:psize])

    # Patch ARM64 Image text_offset = 0x80000 for vivo 2018 ABL
    m_img = bytearray(open(args.image, "rb").read())
    struct.pack_into("<Q", m_img, 8, 0x80000)

    img_gz = build_abl_safe_gzip(bytes(m_img))
    kblob = img_gz + stock_dtbs

    # Self-verify gzip lands directly on 0xd00dfeed
    vd = zlib.decompressobj(16 + zlib.MAX_WBITS)
    _ = vd.decompress(kblob)
    assert vd.unused_data[:4] == b"\xd0\x0d\xfe\xed"

    struct.pack_into("<I", hdr, 8, len(kblob))
    h = hashlib.sha1()
    h.update(kblob)
    h.update(struct.pack("<I", len(kblob)))
    h.update(stock_ramdisk)
    h.update(struct.pack("<I", len(stock_ramdisk)))
    h.update(b"")
    h.update(struct.pack("<I", 0))
    hdr[576:596] = h.digest()

    boot_core = bytes(hdr) + pad(kblob) + pad(stock_ramdisk)
    vb = bytearray(good[b_vb_off : b_vb_off + b_vb_sz])
    auth_blk_size, aux_blk_size, _, hash_off, hash_size, sig_off, sig_size = struct.unpack_from(">QQIQQQQ", vb, 12)
    aux_start = 256 + auth_blk_size
    pos = aux_start
    while pos < aux_start + aux_blk_size:
        tag, nbf = struct.unpack_from(">QQ", vb, pos)
        if tag == 2:
            _, hash_alg_raw, part_name_len, salt_len, digest_len, _ = struct.unpack_from(">Q32sIIII", vb, pos + 16)
            hash_alg = hash_alg_raw.split(b"\x00", 1)[0].decode()
            salt_off = pos + 132 + part_name_len
            digest_off = salt_off + salt_len
            salt = bytes(vb[salt_off : salt_off + salt_len])
            struct.pack_into(">Q", vb, pos + 16, len(boot_core))
            vb[digest_off : digest_off + digest_len] = hashlib.new(hash_alg, salt + boot_core).digest()
            break
        pos += 16 + nbf

    to_hash = bytes(vb[:256]) + bytes(vb[aux_start : aux_start + aux_blk_size])
    vb[256 + hash_off : 256 + hash_off + hash_size] = hashlib.sha256(to_hash).digest()
    sig = priv.sign(to_hash, padding.PKCS1v15(), hashes.SHA256())
    vb[256 + sig_off : 256 + sig_off + sig_size] = sig

    part_size = len(good)
    vb_off = (len(boot_core) + 4095) // 4096 * 4096
    out = bytearray(part_size)
    out[: len(boot_core)] = boot_core
    out[vb_off : vb_off + len(vb)] = vb
    struct.pack_into(">4sIIQQQ", out, part_size - 64, b"AVBf", f_vmaj, f_vmin, len(boot_core), vb_off, len(vb))

    open(args.output, "wb").write(out)
    print(f"OK: {args.output} ({part_size} B, gz={len(img_gz)} B, FLG=0x{img_gz[3]:02x}, sha256={hashlib.sha256(out).hexdigest()})")


if __name__ == "__main__":
    main()
