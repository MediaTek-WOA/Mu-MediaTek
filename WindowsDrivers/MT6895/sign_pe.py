#!/usr/bin/env python3
"""
Authenticode PE (SHA-256) test-signer for Windows 11 ARM64 kernel drivers (.sys).
Uses standard `openssl` + `pefile` + `pyasn1` (no osslsigncode required).

Usage:
  sign_pe.py --cert-dir /tmp/mu-tools/mt6895-testcert --reg-out cert.reg file1.sys [file2.sys ...]
"""
import argparse
import hashlib
import os
import struct
import subprocess
import sys
import tempfile

import pefile
from pyasn1.codec.der import encoder as der_encoder
from pyasn1.type import univ, tag


def der_seq(*items):
    seq = univ.Sequence()
    for i, item in enumerate(items):
        seq.setComponentByPosition(i, item)
    return seq


def build_spc_indirect_data_sha256(digest_bytes: bytes) -> bytes:
    """
    SpcIndirectDataContent ::= SEQUENCE {
        data          SpcAttributeTypeAndOptionalValue,
        messageDigest DigestInfo
    }
    """
    # SpcPeImageData: flags BIT STRING (0), file [0] EXPLICIT SpcLink ([2] IMPLICIT SpcString ([0] IMPLICIT BMPString ""))
    spc_str = univ.OctetString(b"").subtype(
        implicitTag=tag.Tag(tag.tagClassContext, tag.tagFormatSimple, 0)
    )
    spc_link = univ.SequenceOf().subtype(
        explicitTag=tag.Tag(tag.tagClassContext, tag.tagFormatConstructed, 2)
    )
    # Build minimal SpcPeImageData: SEQUENCE { BIT STRING '0'B }
    pe_image_data = der_seq(univ.BitString("'0'B"))
    spc_attr = der_seq(
        univ.ObjectIdentifier("1.3.6.1.4.1.311.2.1.15"),  # SPC_PE_IMAGE_DATA_OBJID
        pe_image_data,
    )
    alg_id = der_seq(
        univ.ObjectIdentifier("2.16.840.1.101.3.4.2.1"),  # id-sha256
        univ.Null(""),
    )
    digest_info = der_seq(alg_id, univ.OctetString(digest_bytes))
    indirect = der_seq(spc_attr, digest_info)
    return der_encoder.encode(indirect)


def compute_pe_authenticode_sha256(data: bytes) -> tuple[bytes, int, int]:
    """Return (sha256_digest, checksum_off, sec_dir_off) for an unsigned PE32+ image."""
    pe = pefile.PE(data=data, fast_load=True)
    opt_off = pe.OPTIONAL_HEADER.get_file_offset()
    checksum_off = opt_off + 64  # CheckSum offset in OptionalHeader
    # Security DataDirectory is entry index 4 (offset 112 + 4*8 = 144 in PE32+ OptionalHeader)
    sec_dir_off = opt_off + 112 + 4 * 8

    # Strip existing cert table if present
    sec_va, sec_sz = struct.unpack_from("<II", data, sec_dir_off)
    end_of_image = sec_va if (sec_va and sec_sz and sec_va + sec_sz == len(data)) else len(data)
    img = data[:end_of_image]

    h = hashlib.sha256()
    # 1. Start to CheckSum
    h.update(img[:checksum_off])
    # 2. After CheckSum (4B) to Security DataDirectory
    h.update(img[checksum_off + 4 : sec_dir_off])
    # 3. After Security DataDirectory (8B) to end of headers
    hdr_size = pe.OPTIONAL_HEADER.SizeOfHeaders
    h.update(img[sec_dir_off + 8 : hdr_size])

    # 4. Sections sorted by PointerToRawData
    sections = sorted(
        [s for s in pe.sections if s.SizeOfRawData > 0],
        key=lambda s: s.PointerToRawData,
    )
    sum_bytes = hdr_size
    for s in sections:
        h.update(img[s.PointerToRawData : s.PointerToRawData + s.SizeOfRawData])
        sum_bytes += s.SizeOfRawData

    # 5. Any trailing data after sections (up to cert table)
    if sum_bytes < len(img):
        h.update(img[sum_bytes:])

    return h.digest(), checksum_off, sec_dir_off


def calc_pe_checksum(buf: bytearray, checksum_off: int) -> int:
    # Zero out checksum field before computing
    struct.pack_into("<I", buf, checksum_off, 0)
    total = 0
    n = len(buf)
    for i in range(0, n - (n % 2), 2):
        total += buf[i] | (buf[i + 1] << 8)
        total = (total & 0xFFFF) + (total >> 16)
    if n % 2:
        total += buf[-1]
        total = (total & 0xFFFF) + (total >> 16)
    total = (total & 0xFFFF) + (total >> 16)
    return (total + n) & 0xFFFFFFFF


def ensure_test_cert(cert_dir: str) -> tuple[str, str, str]:
    os.makedirs(cert_dir, exist_ok=True)
    key_pem = os.path.join(cert_dir, "mt6895_test.key")
    cert_pem = os.path.join(cert_dir, "mt6895_test.pem")
    cert_der = os.path.join(cert_dir, "mt6895_test.cer")
    cnf = os.path.join(cert_dir, "openssl.cnf")

    if not (os.path.exists(key_pem) and os.path.exists(cert_pem) and os.path.exists(cert_der)):
        with open(cnf, "w") as f:
            f.write(
                "[req]\n"
                "distinguished_name = dn\n"
                "x509_extensions = ext\n"
                "prompt = no\n"
                "[dn]\n"
                "CN = mytiantian001\n"
                "O = MediaTek / mytiantian001\n"
                "[ext]\n"
                "basicConstraints = critical, CA:TRUE\n"
                "keyUsage = critical, digitalSignature, keyCertSign\n"
                "extendedKeyUsage = codeSigning\n"
                "subjectKeyIdentifier = hash\n"
            )
        subprocess.run(
            [
                "openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                "-keyout", key_pem, "-out", cert_pem,
                "-days", "3650", "-sha256", "-config", cnf,
            ],
            check=True,
        )
        subprocess.run(
            ["openssl", "x509", "-in", cert_pem, "-outform", "DER", "-out", cert_der],
            check=True,
        )
    return key_pem, cert_pem, cert_der


def set_not_paged_sections(path: str):
    """Ensure .text and .rdata carry IMAGE_SCN_MEM_NOT_PAGED (0x08000000) like WDK drivers."""
    raw = bytearray(open(path, "rb").read())
    pe = pefile.PE(data=bytes(raw), fast_load=True)
    changed = False
    for s in pe.sections:
        name = s.Name.rstrip(b"\x00").decode("ascii", "ignore")
        if name in (".text", ".rdata", ".data", ".pdata", ".idata"):
            chars_off = s.get_file_offset() + 36
            chars = struct.unpack_from("<I", raw, chars_off)[0]
            if not (chars & 0x08000000):
                struct.pack_into("<I", raw, chars_off, chars | 0x08000000)
                changed = True
    if changed:
        with open(path, "wb") as f:
            f.write(raw)


def sign_pe_file(path: str, key_pem: str, cert_pem: str):
    set_not_paged_sections(path)
    raw = open(path, "rb").read()
    digest, checksum_off, sec_dir_off = compute_pe_authenticode_sha256(raw)

    # Strip old signature if re-signing
    sec_va, sec_sz = struct.unpack_from("<II", raw, sec_dir_off)
    if sec_va and sec_sz and sec_va + sec_sz == len(raw):
        raw = raw[:sec_va]

    spc_der = build_spc_indirect_data_sha256(digest)

    with tempfile.NamedTemporaryFile(delete=False) as tf_in, tempfile.NamedTemporaryFile(delete=False) as tf_out:
        tf_in.write(spc_der)
        tf_in.flush()
        in_name, out_name = tf_in.name, tf_out.name

    try:
        subprocess.run(
            [
                "openssl", "cms", "-sign", "-nodetach", "-binary",
                "-in", in_name, "-out", out_name, "-outform", "DER",
                "-signer", cert_pem, "-inkey", key_pem,
                "-md", "sha256", "-noattr",
                "-econtent_type", "1.3.6.1.4.1.311.2.1.4",
            ],
            check=True,
        )
        pkcs7 = open(out_name, "rb").read()
    finally:
        os.unlink(in_name)
        os.unlink(out_name)

    buf = bytearray(raw)
    # Pad image to 8-byte boundary before WIN_CERTIFICATE
    while len(buf) % 8 != 0:
        buf.append(0)

    cert_off = len(buf)
    # WIN_CERTIFICATE: dwLength (4), wRevision=0x0200 (2), wCertificateType=0x0002 (2), bCertificate
    win_cert = bytearray(struct.pack("<IHH", 8 + len(pkcs7), 0x0200, 0x0002)) + bytearray(pkcs7)
    while len(win_cert) % 8 != 0:
        win_cert.append(0)
    struct.pack_into("<I", win_cert, 0, len(win_cert))

    buf.extend(win_cert)
    struct.pack_into("<II", buf, sec_dir_off, cert_off, len(win_cert))
    csum = calc_pe_checksum(buf, checksum_off)
    struct.pack_into("<I", buf, checksum_off, csum)

    with open(path, "wb") as f:
        f.write(buf)
    print(f"Signed {path}: sha256={digest.hex()[:16]}... cert_len={len(win_cert)} csum=0x{csum:08x}")


def write_cert_reg(cert_der_path: str, reg_out: str):
    der = open(cert_der_path, "rb").read()
    thumb = hashlib.sha1(der).hexdigest().upper()
    # Microsoft Cert Store Blob: [PropID=0x20 (CERT_CERT_PROP_ID), Reserved=1, Length, DER]
    blob = struct.pack("<III", 0x20, 1, len(der)) + der
    hex_str = ",".join(f"{b:02x}" for b in blob)
    with open(reg_out, "w") as f:
        f.write("Windows Registry Editor Version 5.00\n\n")
        for store in ("ROOT", "TrustedPublisher"):
            f.write(f"[Microsoft\\SystemCertificates\\{store}]\n\n")
            f.write(f"[Microsoft\\SystemCertificates\\{store}\\Certificates]\n\n")
            f.write(f"[Microsoft\\SystemCertificates\\{store}\\Certificates\\{thumb}]\n")
            f.write(f'"Blob"=hex(3):{hex_str}\n\n')
    print(f"Wrote cert registry file {reg_out} (thumbprint={thumb})")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cert-dir", required=True)
    ap.add_argument("--reg-out", default=None)
    ap.add_argument("files", nargs="+")
    args = ap.parse_args()

    key_pem, cert_pem, cert_der = ensure_test_cert(args.cert_dir)
    for f in args.files:
        sign_pe_file(f, key_pem, cert_pem)
    if args.reg_out:
        write_cert_reg(cert_der, args.reg_out)


if __name__ == "__main__":
    main()
