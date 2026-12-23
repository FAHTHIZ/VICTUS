# KTX2 test fixtures (ADR-0803)

Made for Gamut's tests (Apache-2.0, like the rest of the repository). `pattern.png` (64x48 RGBA
gradient with an alpha ramp on the right half) and `pattern.hdr` (64x48 flat RGBE, red 0..4,
green 0..2, blue 0.25) were written by a short Python script. The KTX2 files were encoded from
them with the Basis Universal v2_50 `basisu` tool:

| File | Command |
| --- | --- |
| `uastc_zstd_mips.ktx2` | `basisu pattern.png -uastc -ktx2 -ktx2_zstandard_level 6 -mipmap -output_file uastc_zstd_mips.ktx2` |
| `etc1s_alpha.ktx2` | `basisu pattern.png -etc1s -ktx2 -output_file etc1s_alpha.ktx2` |
| `uastc_hdr.ktx2` | `basisu pattern.hdr -hdr -ktx2 -output_file uastc_hdr.ktx2` |

The tests also read `test_files/kodim23.ktx2` (ETC1S), `kodim01.ktx2` (XUASTC LDR) and
`base_xuastc_zstd.ktx2` from the pinned Basis Universal source download.
