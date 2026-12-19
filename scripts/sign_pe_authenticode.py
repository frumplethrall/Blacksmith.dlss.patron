#!/usr/bin/env python3
"""
dlss.patron/scripts/sign_pe_authenticode.py
Generates a local Blacksmith NGX code-signing X.509 certificate (via openssl),
embeds a standard Microsoft PE32+ Authenticode SHA-256 PKCS#7 signature into a
PE DLL (e.g. _nvngx.dll), and writes the Wine CryptoAPI ROOT-store certificate
metadata so nvsdk_ngx_l.lib's CryptQueryObject + WinVerifyTrust succeed cleanly.
"""
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile


def der_len(n: int) -> bytes:
    if n < 0x80:
        return bytes([n])
    enc = n.to_bytes((n.bit_length() + 7) // 8, "big")
    return bytes([0x80 | len(enc)]) + enc


def der_tlv(tag: int, body: bytes) -> bytes:
    return bytes([tag]) + der_len(len(body)) + body


def der_oid(oid_str: str) -> bytes:
    parts = [int(x) for x in oid_str.split(".")]
    out = bytearray([parts[0] * 40 + parts[1]])
    for v in parts[2:]:
        if v == 0:
            out.append(0)
        else:
            tmp = []
            while v > 0:
                tmp.append(v & 0x7F)
                v >>= 7
            tmp.reverse()
            for i in range(len(tmp) - 1):
                out.append(tmp[i] | 0x80)
            out.append(tmp[-1])
    return der_tlv(0x06, bytes(out))


def der_read_tlv(buf: bytes, off: int) -> tuple[int, int, int, int]:
    """Return (tag, header_len, content_len, next_off)."""
    tag = buf[off]
    first = buf[off + 1]
    if first < 0x80:
        hl, cl = 2, first
    else:
        nbytes = first & 0x7F
        cl = int.from_bytes(buf[off + 2:off + 2 + nbytes], "big")
        hl = 2 + nbytes
    return tag, hl, cl, off + hl + cl


def extract_cert_issuer_and_serial(cert_der: bytes) -> tuple[bytes, bytes]:
    _t, hl, _cl, _ = der_read_tlv(cert_der, 0)
    _t, tbs_hl, _cl, _ = der_read_tlv(cert_der, hl)
    pos = hl + tbs_hl
    if cert_der[pos] == 0xA0:
        _, _, _, pos = der_read_tlv(cert_der, pos)
    _, _, _, next_pos = der_read_tlv(cert_der, pos)
    serial_der = cert_der[pos:next_pos]
    pos = next_pos
    _, _, _, pos = der_read_tlv(cert_der, pos)
    _, _, _, next_pos = der_read_tlv(cert_der, pos)
    issuer_der = cert_der[pos:next_pos]
    return issuer_der, serial_der


def build_authenticode_pkcs7_v1(pe_sha256: bytes, key_path: str, der_path: str) -> bytes:
    spc_string = der_tlv(0x80, b"")
    spc_link = der_tlv(0xA2, spc_string)
    spc_file = der_tlv(0xA0, spc_link)
    spc_flags = der_tlv(0x03, b"\x00")
    pe_image_data = der_tlv(0x30, spc_flags + spc_file)
    data_attr = der_tlv(0x30, der_oid("1.3.6.1.4.1.311.2.1.15") + pe_image_data)
    sha256_alg = der_tlv(0x30, der_oid("2.16.840.1.101.3.4.2.1") + b"\x05\x00")
    digest_info = der_tlv(0x30, sha256_alg + der_tlv(0x04, pe_sha256))
    spc_inner = data_attr + digest_info
    spc_full = der_tlv(0x30, spc_inner)

    with open(der_path, "rb") as f:
        cert_der = f.read()
    issuer_der, serial_der = extract_cert_issuer_and_serial(cert_der)

    attr_ctype = der_tlv(0x30, der_oid("1.2.840.113549.1.9.3") + der_tlv(0x31, der_oid("1.3.6.1.4.1.311.2.1.4")))
    attr_md = der_tlv(0x30, der_oid("1.2.840.113549.1.9.4") + der_tlv(0x31, der_tlv(0x04, hashlib.sha256(spc_inner).digest())))
    attrs_sorted = sorted([attr_ctype, attr_md])
    attrs_body = b"".join(attrs_sorted)
    attrs_for_sig = der_tlv(0x31, attrs_body)

    openssl = find_openssl()
    with tempfile.TemporaryDirectory() as td:
        in_path = os.path.join(td, "attrs.der")
        sig_path = os.path.join(td, "sig.bin")
        with open(in_path, "wb") as f:
            f.write(attrs_for_sig)
        subprocess.run(
            [openssl, "dgst", "-sha256", "-sign", key_path, "-out", sig_path, in_path],
            check=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
        )
        with open(sig_path, "rb") as f:
            sig_bytes = f.read()

    rsa_alg = der_tlv(0x30, der_oid("1.2.840.113549.1.1.1") + b"\x05\x00")
    signer_info = der_tlv(
        0x30,
        der_tlv(0x02, b"\x01")
        + der_tlv(0x30, issuer_der + serial_der)
        + sha256_alg
        + der_tlv(0xA0, attrs_body)
        + rsa_alg
        + der_tlv(0x04, sig_bytes),
    )
    content_info = der_tlv(0x30, der_oid("1.3.6.1.4.1.311.2.1.4") + der_tlv(0xA0, spc_full))
    signed_data = der_tlv(
        0x30,
        der_tlv(0x02, b"\x01")
        + der_tlv(0x31, sha256_alg)
        + content_info
        + der_tlv(0xA0, cert_der)
        + der_tlv(0x31, signer_info),
    )
    return der_tlv(0x30, der_oid("1.2.840.113549.1.7.2") + der_tlv(0xA0, signed_data))


def find_openssl() -> str:
    for cand in ("/opt/homebrew/bin/openssl", "/usr/local/bin/openssl", shutil.which("openssl") or "openssl"):
        if cand and os.path.isfile(cand) and os.access(cand, os.X_OK):
            return cand
    return "openssl"


def ensure_cert(cert_dir: str) -> tuple[str, str, str]:
    os.makedirs(cert_dir, exist_ok=True)
    key_path = os.path.join(cert_dir, "bs_ngx.key")
    crt_path = os.path.join(cert_dir, "bs_ngx.crt")
    der_path = os.path.join(cert_dir, "bs_ngx_root.der")
    meta_path = os.path.join(cert_dir, "bs_ngx_root.json")

    openssl = find_openssl()
    if not (os.path.isfile(key_path) and os.path.isfile(crt_path) and os.path.isfile(der_path)):
        cnf_path = os.path.join(cert_dir, "bs_ngx_openssl.cnf")
        with open(cnf_path, "w", encoding="ascii") as f:
            f.write(
                "[req]\n"
                "distinguished_name = dn\n"
                "x509_extensions = v3_ext\n"
                "prompt = no\n"
                "[dn]\n"
                "CN = Blacksmith NGX Shim\n"
                "O = Blacksmith\n"
                "[v3_ext]\n"
                "basicConstraints = critical, CA:TRUE\n"
                "keyUsage = critical, digitalSignature, keyCertSign\n"
                "extendedKeyUsage = codeSigning\n"
                "subjectKeyIdentifier = hash\n"
                "authorityKeyIdentifier = keyid:always,issuer\n"
            )
        subprocess.run(
            [
                openssl, "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                "-keyout", key_path, "-out", crt_path,
                "-days", "3650", "-sha256", "-config", cnf_path,
            ],
            check=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
        )
        subprocess.run(
            [openssl, "x509", "-in", crt_path, "-outform", "DER", "-out", der_path],
            check=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
        )

    with open(der_path, "rb") as f:
        der = f.read()
    sha1_raw = hashlib.sha1(der).digest()
    sha1_hex = sha1_raw.hex().upper()

    blob = (
        struct.pack("<III", 3, 1, len(sha1_raw)) + sha1_raw
        + struct.pack("<III", 32, 1, len(der)) + der
    )
    meta = {
        "sha1": sha1_hex,
        "blob_hex": ",".join(f"{b:02x}" for b in blob),
    }
    tmp_meta = meta_path + ".tmp"
    with open(tmp_meta, "w", encoding="ascii") as f:
        json.dump(meta, f, indent=2)
    os.replace(tmp_meta, meta_path)
    return key_path, der_path, meta_path


def pe_checksum(buf: bytes, checksum_off: int) -> int:
    total = 0
    n = len(buf)
    padded = buf + (b"\x00" if (n & 1) else b"")
    for off in range(0, len(padded), 2):
        if off == checksum_off or off == checksum_off + 2:
            continue
        word = padded[off] | (padded[off + 1] << 8)
        total += word
        total = (total & 0xFFFF) + (total >> 16)
    total = (total & 0xFFFF) + (total >> 16)
    return (total + n) & 0xFFFFFFFF


def sign_pe_file(pe_path: str, key_path: str, der_path: str) -> None:
    with open(pe_path, "rb") as f:
        raw = bytearray(f.read())

    if len(raw) < 0x40 or raw[:2] != b"MZ":
        raise ValueError(f"{pe_path}: not a PE file")
    pe_off = struct.unpack_from("<I", raw, 0x3C)[0]
    if raw[pe_off:pe_off + 4] != b"PE\x00\x00":
        raise ValueError(f"{pe_path}: missing PE signature")

    nsec = struct.unpack_from("<H", raw, pe_off + 6)[0]
    opt_sz = struct.unpack_from("<H", raw, pe_off + 20)[0]
    opt_off = pe_off + 24
    magic = struct.unpack_from("<H", raw, opt_off)[0]
    if magic != 0x20B:
        raise ValueError(f"{pe_path}: expected PE32+ (0x20B), got 0x{magic:x}")

    size_of_headers = struct.unpack_from("<I", raw, opt_off + 60)[0]
    checksum_off = opt_off + 64
    dd_off = opt_off + 112
    secdir_off = dd_off + 4 * 8

    old_cert_off, old_cert_sz = struct.unpack_from("<II", raw, secdir_off)
    if old_cert_off and old_cert_sz and old_cert_off + old_cert_sz == len(raw):
        del raw[old_cert_off:]
        struct.pack_into("<II", raw, secdir_off, 0, 0)

    rem = len(raw) & 7
    if rem:
        raw.extend(b"\x00" * (8 - rem))

    h = hashlib.sha256()
    h.update(raw[0:checksum_off])
    h.update(raw[checksum_off + 4:secdir_off])
    h.update(raw[secdir_off + 8:size_of_headers])

    sec_table_off = opt_off + opt_sz
    sections = []
    for i in range(nsec):
        so = sec_table_off + i * 40
        raw_sz, raw_ptr = struct.unpack_from("<II", raw, so + 16)
        if raw_sz > 0:
            sections.append((raw_ptr, raw_sz))
    sections.sort(key=lambda s: s[0])

    bytes_hashed = size_of_headers
    for raw_ptr, raw_sz in sections:
        h.update(raw[raw_ptr:raw_ptr + raw_sz])
        bytes_hashed = max(bytes_hashed, raw_ptr + raw_sz)
    if len(raw) > bytes_hashed:
        h.update(raw[bytes_hashed:])

    pkcs7 = build_authenticode_pkcs7_v1(h.digest(), key_path, der_path)

    cert_unpadded = 8 + len(pkcs7)
    cert_padded = (cert_unpadded + 7) & ~7
    win_cert = struct.pack("<IHH", cert_padded, 0x0200, 0x0002) + pkcs7 + (b"\x00" * (cert_padded - cert_unpadded))

    cert_off = len(raw)
    raw.extend(win_cert)
    struct.pack_into("<II", raw, secdir_off, cert_off, cert_padded)
    csum = pe_checksum(bytes(raw), checksum_off)
    struct.pack_into("<I", raw, checksum_off, csum)

    tmp_pe = pe_path + ".signed.tmp"
    with open(tmp_pe, "wb") as f:
        f.write(raw)
    os.replace(tmp_pe, pe_path)


def main() -> None:
    if len(sys.argv) < 2:
        print("Usage: sign_pe_authenticode.py <cert_dir> [pe_file...]", file=sys.stderr)
        sys.exit(2)
    cert_dir = os.path.abspath(sys.argv[1])
    key_path, der_path, _meta_path = ensure_cert(cert_dir)
    for pe_path in sys.argv[2:]:
        sign_pe_file(pe_path, key_path, der_path)


if __name__ == "__main__":
    main()
