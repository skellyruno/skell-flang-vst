"""Verify exact owner-authorized native DSP source bytes (no secrets or downloads)."""
from pathlib import Path
import hashlib
ROOT = Path(__file__).resolve().parents[1] / "Source"
FILES = {
    "NativeFlangus/FlangusRT.cpp": "4f61b275000ec453baa4719de4f284c6edc22f69e6bdf064955fd3b22e28eeea",
    "NativeFlangus/Flangus.cpp": "357d1d5e2759cb70d9f579c67daf3c1bdfa06240a009689efca47d992f1c3ec3",
    "NativeFlangus/SkellFlangusAdapter.h": "561043b89ed5c28ad97997581ff19f8199d2960939a74f4b2cd450b924548097",
    "NativeFlangus/core/FlangusFastDist.h": "bf12eec5fba1bb8f4f9d7bfa2117b109d088937c50bcc108220e4b2b50fcb6b0",
    "NativeChorus/ChorusFx.cpp": "781f27549fefb01eca6e2adf105f9fe187dabba4995b2ed4df7fbad180adea60",
    "NativeChorus/core/ChorusFx.h": "ff68b7e2f07b7ecb8030a2f00abd03408b07f0260d3ae06a4f530a34399bfb5b",
    "NativeChorus/core/Simd.h": "b24e516aaaab9b8114699be002031b5f8e80880f0f143319f8632360f493656b",
    "NativeFlanger/Flanger.cpp": "d674f13aa6b055826900259f715ce0c43e270f3b7cd8807873aa6150e3ca2dfe",
    "NativeFlanger/FlangerRT.cpp": "a9489078dccc054c96db19a4d13c01e39f221f87279e3cbbbb0e30b7efb6b84c",
    "NativeFlanger/Flanger.h": "f99c01dd7f97f4a1311f51b2711efd4a58267937af1f7ce699961f4b6a6a2991"
}
for name, digest in FILES.items():
    path = ROOT / name
    if not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != digest:
        raise SystemExit("Native source absent or changed: " + name)
print("All ten pinned original/optimized native source SHA256 checks passed")
