#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright © 2026 Belisoful
"""Writes the StoreKit signed-transaction test fixtures.

A test root, an intermediate with Apple's intermediate marker extension, and a leaf with Apple's
App Store receipt-signing marker extension sign a set of transaction JWS strings the way the App
Store signs them (ES256, the x5c chain in the header). The tests verify them with the test root as
the anchor in place of Apple Root CA - G3. A second leaf without the marker and a second root test
the refusals.

    scripts/make-storekit-fixtures.py --cpp tests/core/StoreKitFixtures.hpp [--swift <file>]

Needs the openssl command line (OpenSSL 3 or LibreSSL 3.5 or later). Every run makes new keys, so
the outputs change wholesale.
"""
import argparse
import base64
import json
import os
import subprocess
import sys
import tempfile
from datetime import datetime, timezone

INTERMEDIATE_OID = "1.2.840.113635.100.6.2.1"
LEAF_OID = "1.2.840.113635.100.6.11.1"
BUNDLE_ID = "com.example.forge"


def run(*args, cwd):
    subprocess.run(args, cwd=cwd, check=True, capture_output=True)


def ms(text):
    return int(datetime.strptime(text, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=timezone.utc).timestamp() * 1000)


def b64url(data):
    return base64.urlsafe_b64encode(data).rstrip(b"=").decode()


def der_to_raw(signature):
    """An ECDSA signature from DER (SEQUENCE of two INTEGERs) to the JWS form r || s."""
    assert signature[0] == 0x30
    index = 2 if signature[1] < 0x80 else 2 + (signature[1] & 0x7F)
    parts = []
    for _ in range(2):
        assert signature[index] == 0x02
        length = signature[index + 1]
        value = signature[index + 2:index + 2 + length].lstrip(b"\x00")
        parts.append(value.rjust(32, b"\x00"))
        index += 2 + length
    return parts[0] + parts[1]


def make_chain(work):
    cnf = os.path.join(work, "ext.cnf")
    with open(cnf, "w") as out:
        out.write("[ca]\nbasicConstraints = critical, CA:TRUE\nkeyUsage = critical, keyCertSign, cRLSign\nsubjectKeyIdentifier = hash\n")
        out.write(f"[intermediate]\nbasicConstraints = critical, CA:TRUE, pathlen:0\nkeyUsage = critical, keyCertSign, cRLSign\nsubjectKeyIdentifier = hash\nauthorityKeyIdentifier = keyid\n{INTERMEDIATE_OID} = DER:0500\n")
        out.write(f"[leaf]\nbasicConstraints = critical, CA:FALSE\nkeyUsage = critical, digitalSignature\nsubjectKeyIdentifier = hash\nauthorityKeyIdentifier = keyid\n{LEAF_OID} = DER:0500\n")
        out.write("[plainleaf]\nbasicConstraints = critical, CA:FALSE\nkeyUsage = critical, digitalSignature\nsubjectKeyIdentifier = hash\nauthorityKeyIdentifier = keyid\n")
    for name in ("root", "other", "intermediate", "leaf", "plain"):
        run("openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", f"{name}.key", cwd=work)
    dates = ["-not_before", "20200101000000Z", "-not_after", "20400101000000Z"]
    for name, subject in (("root", "OfxGrip Test Root"), ("other", "OfxGrip Other Root")):
        run("openssl", "req", "-new", "-key", f"{name}.key", "-subj", f"/CN={subject}/O=Belisoful", "-out", f"{name}.csr", cwd=work)
        run("openssl", "x509", "-req", "-in", f"{name}.csr", "-key", f"{name}.key", *dates, "-extfile", cnf, "-extensions", "ca", "-set_serial", "1", "-out", f"{name}.pem", cwd=work)
    for name, issuer, section, subject, serial in (
        ("intermediate", "root", "intermediate", "OfxGrip Test Intermediate", "2"),
        ("leaf", "intermediate", "leaf", "OfxGrip Test Leaf", "3"),
        ("plain", "intermediate", "plainleaf", "OfxGrip Test Leaf Without Marker", "4"),
    ):
        run("openssl", "req", "-new", "-key", f"{name}.key", "-subj", f"/CN={subject}/O=Belisoful", "-out", f"{name}.csr", cwd=work)
        run("openssl", "x509", "-req", "-in", f"{name}.csr", "-CA", f"{issuer}.pem", "-CAkey", f"{issuer}.key", *dates, "-extfile", cnf, "-extensions", section, "-set_serial", serial, "-out", f"{name}.pem", cwd=work)
    der = {}
    for name in ("root", "other", "intermediate", "leaf", "plain"):
        run("openssl", "x509", "-in", f"{name}.pem", "-outform", "DER", "-out", f"{name}.der", cwd=work)
        with open(os.path.join(work, f"{name}.der"), "rb") as file:
            der[name] = file.read()
    return der


def sign(work, der, key, leaf, payload):
    header = {"alg": "ES256", "x5c": [base64.b64encode(der[leaf]).decode(), base64.b64encode(der["intermediate"]).decode(), base64.b64encode(der["root"]).decode()]}
    signing_input = b64url(json.dumps(header, separators=(",", ":")).encode()) + "." + b64url(json.dumps(payload, separators=(",", ":")).encode())
    data = os.path.join(work, "input")
    with open(data, "wb") as out:
        out.write(signing_input.encode())
    signature = subprocess.run(["openssl", "dgst", "-sha256", "-sign", f"{key}.key", data], cwd=work, check=True, capture_output=True).stdout
    return signing_input + "." + b64url(der_to_raw(signature))


def transactions():
    base = {
        "bundleId": BUNDLE_ID,
        "environment": "Production",
        "inAppOwnershipType": "PURCHASED",
        "originalTransactionId": "2000000123456789",
        "productId": "com.example.forge.pro",
        "purchaseDate": ms("2026-11-01T09:30:00Z"),
        "originalPurchaseDate": ms("2026-11-01T09:30:00Z"),
        "signedDate": ms("2026-12-20T08:00:00Z"),
        "transactionId": "2000000123456789",
        "type": "Non-Consumable",
    }
    monthly = dict(base, productId="com.example.forge.monthly", originalTransactionId="2000000987654321", transactionId="2000000987654399",
                   purchaseDate=ms("2026-12-01T00:00:00Z"), originalPurchaseDate=ms("2026-12-01T00:00:00Z"), expiresDate=ms("2026-12-31T00:00:00Z"),
                   signedDate=ms("2026-12-22T12:00:00Z"), type="Auto-Renewable Subscription", offerType=1, environment="Sandbox")
    return [
        ("Perpetual", "leaf", "leaf", base),
        ("Monthly", "leaf", "leaf", monthly),
        ("Revoked", "leaf", "leaf", dict(base, revocationDate=ms("2026-12-02T00:00:00Z"), revocationReason=0)),
        ("WithoutMarker", "plain", "plain", base),
        ("SignedAfterTheChain", "leaf", "leaf", dict(base, signedDate=ms("2041-01-01T00:00:00Z"))),
        ("XcodeEnvironment", "leaf", "leaf", dict(base, environment="Xcode")),
    ]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cpp", required=True)
    parser.add_argument("--swift")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        der = make_chain(work)
        signed = [(name, sign(work, der, key, leaf, payload)) for name, key, leaf, payload in transactions()]
    roots = [("TestRoot", der["root"]), ("OtherRoot", der["other"])]
    with open(args.cpp, "w") as out:
        out.write("// SPDX-License-Identifier: MIT\n// Copyright © 2026 Belisoful\n")
        out.write("// Generated by scripts/make-storekit-fixtures.py. Test keys only; no Apple signature.\n#pragma once\n\n")
        out.write("namespace ofxgrip::testing::storekit {\n\n")
        out.write(f"constexpr const char* kBundleId = \"{BUNDLE_ID}\";\n")
        for name, data in roots:
            out.write(f"constexpr const char* k{name} = \"{base64.b64encode(data).decode()}\";\n")
        for name, jws in signed:
            out.write(f"constexpr const char* k{name} = \"{jws}\";\n")
        out.write("\n}  // namespace ofxgrip::testing::storekit\n")
    if args.swift:
        with open(args.swift, "w") as out:
            out.write("// Generated by OfxGrip's scripts/make-storekit-fixtures.py. Test keys only; no Apple signature.\n\n")
            out.write("enum StoreKitFixtures {\n")
            out.write(f"\tstatic let bundleID = \"{BUNDLE_ID}\"\n")
            for name, data in roots:
                out.write(f"\tstatic let {name[0].lower() + name[1:]} = \"{base64.b64encode(data).decode()}\"\n")
            for name, jws in signed:
                out.write(f"\tstatic let {name[0].lower() + name[1:]} = \"{jws}\"\n")
            out.write("}\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
