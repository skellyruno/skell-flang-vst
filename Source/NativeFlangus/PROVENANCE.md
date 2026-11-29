# Skelly native Flangus

Owner explicitly authorized publication on November 24, 2026. Exact V2 native source; original ownership notices retained. No new third-party redistribution or sublicense terms are asserted. Chorus research and private vocal recordings are excluded from this authorization.

The build dependency validator pins the SHA-256 of each source file.

November 28, 2026: `Flangus.cpp` is retained byte-for-byte as the original reference (SHA-256 `ddc4c62c73778316fec062288391487cbf96b6b490df94342d75dba97c892359`). `FlangusRT.cpp` is the storage-only derivative used by the default build: logical history invalidation, unchanged write cursor and phase reset, and single-step input ring wrap. Full-history rendering retains the original calculation and operation order. The original is compiled into a separate namespace only for the regression test. Both files are pinned; no new license or redistribution rights are asserted.

Additional release candidate optimization: calculate a conservative maximum tap age on structural parameter changes so full-history processing can resume before the entire allocated ring is written. The native adapter also exposes an in-place interleaved route, avoiding redundant planar buffer conversion. Original `Flangus.cpp` remains byte-for-byte unchanged; randomized original/RT comparison and focused sanitizer gates retained.
