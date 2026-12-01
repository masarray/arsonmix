"""Stage the owner-approved KeyControl V6.1 visual master without rewriting it.

Native resource only; not a registered audio effect or a native state bridge.
"""
from pathlib import Path
import hashlib

KEYCONTROL_SHA256 = "1355ac38a4f50fe1767c05e7acecb7f7ab77af6dee44be195a7ed42a9a9aea0d"
KEYCONTROL_RESOURCE = "keycontrol-v61.html"


def stage_keycontrol(source: Path, assets: Path) -> Path:
    raw = source.read_bytes()
    if hashlib.sha256(raw).hexdigest() != KEYCONTROL_SHA256:
        raise ValueError("KeyControl V6.1 visual master SHA256 mismatch; owner approval required")
    target = assets / KEYCONTROL_RESOURCE
    if target.exists():
        raise ValueError("KeyControl native resource collision")
    target.write_bytes(raw)
    # The immutable master remains exact; a derived document adds ONLY
    # the native transport script, never a duplicate face or renderer.
    suffix = b"</body></html>"
    if not raw.endswith(suffix):
        raise ValueError("KeyControl master document suffix changed")
    entry = b'<script src="keycontrol-native-frame.js"></script>'
    (assets / "keycontrol-native.html").write_bytes(raw[:-len(suffix)] + entry + suffix)
    for name in ("frame", "host"):
        (assets / ("keycontrol-native-" + name + ".js")).write_bytes(
            (source.parent / ("native-" + name + ".js")).read_bytes())
    return target
