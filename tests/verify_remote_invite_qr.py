#!/usr/bin/env python3
"""Independently decode the synthetic native QR artifact; never print payload."""
import subprocess
import sys
expected = "arsonremote://192.168.1.8:43123/v1#" + "a" * 64 + ":" + "b" * 32
result = subprocess.run(["zbarimg", "--quiet", "--raw", sys.argv[1]], capture_output=True, check=True)
if result.stdout.decode("utf-8").strip() != expected:
    raise SystemExit("ArSonLink QR does not decode to the exact invitation")
print("ARSONLINK_INVITE_QR_INDEPENDENT_ROUNDTRIP_PASS")
