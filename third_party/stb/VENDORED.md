# stb_image (single file)

| | |
|---|---|
| Source | https://github.com/nothings/stb (master) |
| Commit | `21866938dc8288aec83f31bb02e655a0d3847cd7` (2026-12-11), stb_image v2.34 |
| License | public domain or MIT, at your choice; see `LICENSE` |
| Copied | 2026-12-13 |
| Changes | none: `stb_image.h` and `LICENSE` are byte for byte the upstream files at that commit |

Used only by the optional native UI (`ui/`) to load the menus' theme pictures. The implementation is
compiled once in `ui/src/stb_image_impl.c` with PNG support alone (`STBI_ONLY_PNG`), from memory
(`STBI_NO_STDIO`). Pictures are files the build or the player supplies; ps2ui reads at most 32 MB
and refuses pictures larger than 8192 pixels a side before decoding.
