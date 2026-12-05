#!/usr/bin/env python3
# Copyright 2026 thpoll83
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify a firmware signature against the public key in a ``fw_pubkey.h``.

``sign_firmware.py`` writes ``<bin>.sig`` and checks nothing. The firmware
verifies an image against the ``FW_SIGNING_PUBKEY`` it was compiled with. When
the signing secret and that key differ, every keyboard refuses the image as
invalid. This tool runs the same check before a release is published.

The key a keyboard holds is the one in the firmware it RUNS, which is the
previous release. So the release workflow passes the header of the previous
release tag, not only the header of the tree it builds (see
``docs/fw-update/signing.md`` -> *Key rotation*: the release that has a new
public key is signed with the old private key).

Usage:
    verify_firmware_sig.py image.bin --pubkey-header keyboards/polykybd/base/fw_pubkey.h
    verify_firmware_sig.py --previous-release-of PolyKybd-fw-v1.14.0 --releases-json releases.json
    verify_firmware_sig.py --selftest

Exit status: 0 the signature is valid, 1 it is not, 2 an input is unusable.

Requires: ``pip install cryptography``.
"""
import argparse
import json
import re
import sys
from pathlib import Path

KEY_ARRAY_RE = re.compile(r"FW_SIGNING_PUBKEY\s*\[\s*32\s*\]\s*=\s*\{([^}]*)\}", re.S)


TAG_RE = re.compile(r"^PolyKybd-fw-v(\d+)\.(\d+)\.(\d+)$")


def previous_release(releases, target_tag):
    """The tag of the firmware release that keyboards run before `target_tag`.

    ``releases`` is the list the GitHub API returns for ``/releases`` (all pages).
    A release counts when it is published, is no prerelease, has a firmware tag
    and has a ``.bin`` asset: a release left empty by a failed workflow shipped
    no firmware, so no keyboard holds its key. With a firmware tag as target the
    result is the highest version below it, so a newer release published in the
    meantime is never used. With any other target (a branch build) it is the
    highest version. Returns None when there is no such release.
    """
    target = TAG_RE.match(target_tag or "")
    below = tuple(int(n) for n in target.groups()) if target else None
    best = None
    for rel in releases:
        m = TAG_RE.match(rel.get("tag_name") or "")
        if not m or rel.get("draft") or rel.get("prerelease"):
            continue
        if not any((a.get("name") or "").endswith(".bin") for a in rel.get("assets") or []):
            continue
        version = tuple(int(n) for n in m.groups())
        if below is not None and version >= below:
            continue
        if best is None or version > best[0]:
            best = (version, rel["tag_name"])
    return best[1] if best else None


def strip_comments(text: str) -> str:
    """Remove C comments, so a key quoted in a comment is never the one read."""
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def pubkey_from_header(text: str) -> bytes:
    """The 32 bytes of ``FW_SIGNING_PUBKEY`` in a ``fw_pubkey.h``."""
    m = KEY_ARRAY_RE.search(strip_comments(text))
    if not m:
        raise ValueError("no FW_SIGNING_PUBKEY[32] array found")
    tokens = [t.strip() for t in m.group(1).split(",") if t.strip()]
    try:
        key = bytes(int(t, 16) for t in tokens)
    except ValueError as exc:
        raise ValueError(f"FW_SIGNING_PUBKEY has a value that is not a byte: {exc}") from None
    if len(key) != 32:
        raise ValueError(f"FW_SIGNING_PUBKEY has {len(key)} bytes, expected 32")
    return key


def signature_is_valid(pubkey: bytes, image: bytes, sig: bytes) -> bool:
    from cryptography.exceptions import InvalidSignature
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey

    if len(sig) != 64:
        return False
    try:
        Ed25519PublicKey.from_public_bytes(pubkey).verify(sig, image)
    except InvalidSignature:
        return False
    return True


def selftest() -> int:
    from cryptography.hazmat.primitives import serialization
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

    ok = True

    def check(name, got, want):
        nonlocal ok
        if got != want:
            print(f"selftest FAIL: {name}: got {got!r}, want {want!r}")
            ok = False

    key = Ed25519PrivateKey.from_private_bytes(bytes(range(32)))
    other = Ed25519PrivateKey.from_private_bytes(bytes(range(1, 33)))
    raw = serialization.Encoding.Raw, serialization.PublicFormat.Raw
    pub, other_pub = key.public_key().public_bytes(*raw), other.public_key().public_bytes(*raw)
    image = b"firmware image bytes" * 100
    sig = key.sign(image)

    check("matching key", signature_is_valid(pub, image, sig), True)
    check("other key", signature_is_valid(other_pub, image, sig), False)
    check("changed image", signature_is_valid(pub, image + b"\x00", sig), False)
    check("changed signature", signature_is_valid(pub, image, bytes([sig[0] ^ 1]) + sig[1:]), False)
    check("short signature", signature_is_valid(pub, image, sig[:63]), False)
    check("empty signature", signature_is_valid(pub, image, b""), False)

    def header(k):
        rows = ",\n".join("    " + ", ".join(f"0x{b:02x}" for b in k[i:i + 8]) for i in range(0, len(k), 8))
        return f"static const uint8_t FW_SIGNING_PUBKEY[32] = {{\n{rows},\n}};\n"

    check("header round trip", pubkey_from_header(header(pub)), pub)
    decoy = "// static const uint8_t FW_SIGNING_PUBKEY[32] = { " + ", ".join(["0x00"] * 32) + " };\n"
    check("a key in a comment is not read", pubkey_from_header(decoy + header(pub)), pub)
    for name, text in (("no array", "int x;\n"), ("31 bytes", header(pub[:31])),
                       ("not a byte", header(pub).replace("0x", "0x1", 1))):
        try:
            pubkey_from_header(text)
        except ValueError:
            continue
        print(f"selftest FAIL: {name}: accepted")
        ok = False

    def rel(tag, assets=("fw.bin",), **extra):
        return {"tag_name": tag, "draft": False, "prerelease": False,
                "assets": [{"name": a} for a in assets], **extra}

    rels = [rel("PolyKybd-fw-v1.14.0"), rel("PolyKybd-fw-v1.13.43"), rel("PolyKybd-fw-v1.9.2"),
            rel("PolyKybd-fw-v1.13.44", assets=()), rel("PolyKybd-fw-v1.13.50", prerelease=True),
            rel("PolyKybd-fw-v1.13.60", draft=True), rel("v9.9.9"), rel("PolyKybd-fw-v1.15.0")]
    check("the version below the target", previous_release(rels, "PolyKybd-fw-v1.14.0"), "PolyKybd-fw-v1.13.43")
    check("a newer release is not used", previous_release(rels, "PolyKybd-fw-v1.13.43"), "PolyKybd-fw-v1.9.2")
    check("numeric order, not text order", previous_release(rels, "PolyKybd-fw-v1.10.0"), "PolyKybd-fw-v1.9.2")
    check("a release without a .bin, a prerelease and a draft are not used",
          previous_release(rels, "PolyKybd-fw-v1.13.70"), "PolyKybd-fw-v1.13.43")
    check("a branch build takes the highest version", previous_release(rels, "my-branch"), "PolyKybd-fw-v1.15.0")
    check("nothing below the first release", previous_release(rels, "PolyKybd-fw-v1.9.2"), None)
    check("no releases", previous_release([], "PolyKybd-fw-v1.0.0"), None)

    print("selftest: OK" if ok else "selftest: FAILED")
    return 0 if ok else 1


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("bin", type=Path, nargs="?", help="signed firmware image (.bin)")
    ap.add_argument("--sig", type=Path, default=None, help="signature file (default: <bin>.sig)")
    ap.add_argument("--pubkey-header", type=Path, default=None, help="fw_pubkey.h to verify against")
    ap.add_argument("--previous-release-of", metavar="TAG", default=None,
                    help="print the tag of the firmware release before TAG (empty when none) and exit")
    ap.add_argument("--releases-json", type=Path, default=None,
                    help="file with the JSON list of releases, all pages (with --previous-release-of)")
    ap.add_argument("--selftest", action="store_true", help="run the built-in checks and exit")
    args = ap.parse_args()

    if args.previous_release_of is None:
        try:
            import cryptography  # noqa: F401
        except ImportError:
            print("error: needs 'cryptography' (pip install cryptography)", file=sys.stderr)
            return 2
    if args.selftest:
        return selftest()
    if args.previous_release_of is not None:
        if args.releases_json is None:
            ap.error("--previous-release-of needs --releases-json")
        try:
            releases = json.loads(args.releases_json.read_text())
            if not isinstance(releases, list):
                raise ValueError("the file does not hold a JSON list")
        except (OSError, ValueError) as exc:
            print(f"error: {args.releases_json}: {exc}", file=sys.stderr)
            return 2
        print(previous_release(releases, args.previous_release_of) or "")
        return 0
    if args.bin is None or args.pubkey_header is None:
        ap.error("an image and --pubkey-header are required")

    sig_path = args.sig or args.bin.with_suffix(args.bin.suffix + ".sig")
    try:
        pubkey = pubkey_from_header(args.pubkey_header.read_text())
        image = args.bin.read_bytes()
        sig = sig_path.read_bytes()
    except (OSError, ValueError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    if signature_is_valid(pubkey, image, sig):
        print(f"{sig_path} is a valid signature of {args.bin} for the key in {args.pubkey_header}")
        return 0
    print(f"{sig_path} is NOT a valid signature of {args.bin} for the key in {args.pubkey_header}")
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
