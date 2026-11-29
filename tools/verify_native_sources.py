"""Verify exact owner-authorized native DSP source bytes (no secrets or downloads)."""
from pathlib import Path
import hashlib
ROOT = Path(__file__).resolve().parents[1] / "Source"
FILES = {
    "NativeFlangus/FlangusRT.cpp": "4f61b275000ec453baa4719de4f284c6edc22f69e6bdf064955fd3b22e28eeea",
    "NativeFlangus/Flangus.cpp": "ddc4c62c73778316fec062288391487cbf96b6b490df94342d75dba97c892359",
    "NativeFlangus/SkellFlangusAdapter.h": "3b3682c325e08d58268707359ab62ee62cfb8c9f8a393cbc37f2837f08f43b02",
    "NativeFlangus/core/FlangusFastDist.h": "f307be8fb18320e2ad5751f42b5edcfe6f88f9cf68fde27f0444946b6e189874",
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
