#!/usr/bin/env python3
"""Firmware update files (.fhu) for Bluetooth updates from the phone page.

    python tools/fhupdate.py keygen [--out update-key.pem]
        Make a signing key pair. Keep the .pem file private (a password manager, or the
        FH_UPDATE_KEY secret of the release workflow). Prints the public key for
        include/update_key.h.

    python tools/fhupdate.py pubkey --key update-key.pem
        Print include/update_key.h for an existing key.

    python tools/fhupdate.py make --key update-key.pem --env heltec_v3 \\
            [--version 0.36.0] firmware.bin out.fhu
        Sign one board's app image (.pio/build/<env>/firmware.bin). The version is read
        from include/config.h when left out. --key - reads the PEM from the
        FH_UPDATE_KEY environment variable.

    python tools/fhupdate.py info file.fhu [--pubkey include/update_key.h]
        Show what a file is for, and check its hash (and signature, with --pubkey).

Needs the Python package "cryptography" (pip install cryptography).
File layout: src/fwfile.h.
"""

import argparse
import hashlib
import os
import re
import struct
import sys

HEADER_LEN = 128
SIG_LEN = 64
MAGIC = b"FHU1"
FORMAT = 1
ESP_IMAGE_MAGIC = 0xE9

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)


def _crypto():
    try:
        from cryptography.hazmat.primitives import hashes, serialization
        from cryptography.hazmat.primitives.asymmetric import ec, utils
    except ImportError:
        sys.exit("fhupdate: needs the Python package 'cryptography': pip install cryptography")
    return hashes, serialization, ec, utils


def load_key(path):
    hashes, serialization, ec, utils = _crypto()
    if path == "-":
        pem = os.environ.get("FH_UPDATE_KEY", "")
        if not pem.strip():
            sys.exit("fhupdate: FH_UPDATE_KEY is empty")
        data = pem.encode()
    else:
        with open(path, "rb") as f:
            data = f.read()
    key = serialization.load_pem_private_key(data, password=None)
    if not isinstance(key, ec.EllipticCurvePrivateKey) or key.curve.name != "secp256r1":
        sys.exit("fhupdate: the key must be an ECDSA P-256 (secp256r1) private key")
    return key


def public_point(key):
    _, serialization, _, _ = _crypto()
    return key.public_key().public_bytes(serialization.Encoding.X962,
                                         serialization.PublicFormat.UncompressedPoint)


def key_header(point):
    fp = hashlib.sha256(point).hexdigest()[:8]
    rows = []
    for i in range(0, len(point), 13):
        rows.append("    " + ", ".join("0x%02x" % b for b in point[i:i + 13]) + ",")
    return ("#pragma once\n"
            "// Public half of the key that signs firmware update files (.fhu). A board takes an\n"
            "// update over Bluetooth only if its file is signed with the matching private key.\n"
            "// The private key never goes in this repository (docs/firmware-update.md).\n"
            "// Key fingerprint %s (the `update` command shows it).\n"
            "#include <stdint.h>\n\n"
            "static const uint8_t UPDATE_PUBKEY[65] = {\n%s\n};\n" % (fp, "\n".join(rows)))


def read_pubkey_header(path):
    with open(path, encoding="utf-8") as f:
        text = f.read()
    body = text[text.index("UPDATE_PUBKEY"):]
    vals = [int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", body)]
    return bytes(vals[:65]) if len(vals) >= 65 else bytes(65)


def fw_version():
    with open(os.path.join(ROOT, "include", "config.h"), encoding="utf-8") as f:
        m = re.search(r'#define\s+FW_VERSION\s+"([^"]+)"', f.read())
    if not m:
        sys.exit("fhupdate: FW_VERSION not found in include/config.h: pass --version")
    return m.group(1)


def build_header(env, version, image):
    if len(env.encode()) > 23 or len(version.encode()) > 15:
        sys.exit("fhupdate: board env (max 23) or version (max 15) too long")
    h = MAGIC + struct.pack("<HH", HEADER_LEN, FORMAT)
    h += env.encode().ljust(24, b"\0") + version.encode().ljust(16, b"\0")
    h += struct.pack("<I", len(image)) + hashlib.sha256(image).digest()
    return h.ljust(HEADER_LEN, b"\0")


def sign(key, header):
    hashes, _, ec, utils = _crypto()
    der = key.sign(header, ec.ECDSA(hashes.SHA256()))
    r, s = utils.decode_dss_signature(der)
    return r.to_bytes(32, "big") + s.to_bytes(32, "big")


def verify(point, header, sig):
    hashes, _, ec, utils = _crypto()
    from cryptography.exceptions import InvalidSignature
    try:
        pub = ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(), point)
        der = utils.encode_dss_signature(int.from_bytes(sig[:32], "big"), int.from_bytes(sig[32:], "big"))
        pub.verify(der, header, ec.ECDSA(hashes.SHA256()))
        return True
    except (InvalidSignature, ValueError):
        return False


def parse(data):
    if len(data) < HEADER_LEN + SIG_LEN or data[:4] != MAGIC:
        raise ValueError("not a firmware update file")
    hl, fmt = struct.unpack_from("<HH", data, 4)
    if hl != HEADER_LEN or fmt != FORMAT:
        raise ValueError("unknown header size %d or format %d" % (hl, fmt))
    env = data[8:32].rstrip(b"\0").decode()
    ver = data[32:48].rstrip(b"\0").decode()
    (n,) = struct.unpack_from("<I", data, 48)
    return {"env": env, "version": ver, "image_len": n, "image_sha": data[52:84],
            "header": data[:HEADER_LEN], "sig": data[HEADER_LEN:HEADER_LEN + SIG_LEN],
            "image": data[HEADER_LEN + SIG_LEN:]}


def make(key, env, version, image):
    if not image or image[0] != ESP_IMAGE_MAGIC:
        sys.exit("fhupdate: not an ESP32 app image (firmware.bin)")
    header = build_header(env, version, image)
    return header + sign(key, header) + image


def cmd_keygen(a):
    _, serialization, ec, _ = _crypto()
    if os.path.exists(a.out):
        sys.exit("fhupdate: %s exists: not overwriting a key" % a.out)
    key = ec.generate_private_key(ec.SECP256R1())
    pem = key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                            serialization.NoEncryption())
    fd = os.open(a.out, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "wb") as f:
        f.write(pem)
    print("Private key written to %s: keep it private, never commit it.\n" % a.out, file=sys.stderr)
    print(key_header(public_point(key)), end="")


def cmd_pubkey(a):
    print(key_header(public_point(load_key(a.key))), end="")


def cmd_make(a):
    with open(a.image, "rb") as f:
        image = f.read()
    out = make(load_key(a.key), a.env, a.version or fw_version(), image)
    with open(a.out, "wb") as f:
        f.write(out)
    print("%s: %s firmware %s, %d bytes" % (a.out, a.env, a.version or fw_version(), len(image)))


def cmd_info(a):
    with open(a.file, "rb") as f:
        d = parse(f.read())
    ok_len = len(d["image"]) == d["image_len"]
    ok_sha = hashlib.sha256(d["image"]).digest() == d["image_sha"]
    print("board    %s\nversion  %s\nimage    %d bytes, %s" % (
        d["env"], d["version"], d["image_len"],
        "hash ok" if ok_len and ok_sha else "DAMAGED (length or hash wrong)"))
    good = ok_len and ok_sha
    if a.pubkey:
        point = read_pubkey_header(a.pubkey)
        sig_ok = any(point) and verify(point, d["header"], d["sig"])
        print("signature %s (key %s)" % ("ok" if sig_ok else "NOT VALID", hashlib.sha256(point).hexdigest()[:8]))
        good = good and sig_ok
    sys.exit(0 if good else 1)


def main():
    p = argparse.ArgumentParser(description="FH-TDMA firmware update files (.fhu)")
    sub = p.add_subparsers(dest="cmd", required=True)
    k = sub.add_parser("keygen")
    k.add_argument("--out", default="update-key.pem")
    k.set_defaults(fn=cmd_keygen)
    k = sub.add_parser("pubkey")
    k.add_argument("--key", required=True)
    k.set_defaults(fn=cmd_pubkey)
    m = sub.add_parser("make")
    m.add_argument("--key", required=True, help="private key .pem, or - for $FH_UPDATE_KEY")
    m.add_argument("--env", required=True, help="PlatformIO env, e.g. heltec_v3")
    m.add_argument("--version")
    m.add_argument("image")
    m.add_argument("out")
    m.set_defaults(fn=cmd_make)
    i = sub.add_parser("info")
    i.add_argument("file")
    i.add_argument("--pubkey", help="include/update_key.h to check the signature against")
    i.set_defaults(fn=cmd_info)
    a = p.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
