"""Stage exact V6.1 and native-only derived transport resources.

The master remains immutable. No second renderer or standalone demo authority.
"""
from pathlib import Path
import hashlib

KEYCONTROL_SHA256 = "1355ac38a4f50fe1767c05e7acecb7f7ab77af6dee44be195a7ed42a9a9aea0d"
KEYCONTROL_RESOURCE = "keycontrol-v61.html"


def stage_keycontrol(source: Path, assets: Path) -> Path:
    raw = source.read_bytes()
    if hashlib.sha256(raw).hexdigest() != KEYCONTROL_SHA256:
        raise ValueError("KeyControl V6.1 visual master SHA256 mismatch; owner approval required")
    suffix = b"</body></html>"
    if not raw.endswith(suffix):
        raise ValueError("KeyControl master document suffix changed")
    names = (KEYCONTROL_RESOURCE, "keycontrol-native.html",
             "keycontrol-native-frame.js", "keycontrol-native-host.js")
    if any((assets / name).exists() for name in names):
        raise ValueError("KeyControl native resource collision")
    entry = b'<script src="keycontrol-native-frame.js"></script>'
    # Read/validate all inputs before writing any part of the bundle.
    contents = (raw, raw[:-len(suffix)] + entry + suffix,
                (source.parent / "native-frame.js").read_bytes(),
                (source.parent / "native-host.js").read_bytes())
    for name, content in zip(names, contents):
        (assets / name).write_bytes(content)
    return assets / KEYCONTROL_RESOURCE
