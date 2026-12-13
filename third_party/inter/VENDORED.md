# Inter (two font files)

| | |
|---|---|
| Source | https://github.com/rsms/inter, release v4.1 (`Inter-4.1.zip`, SHA-256 `9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e`) |
| Files | `extras/ttf/Inter-Regular.ttf`, `extras/ttf/Inter-SemiBold.ttf`, `LICENSE.txt` |
| License | SIL Open Font License 1.1, see `LICENSE.txt` |
| Copied | 2026-12-13 |
| Changes | none: the files are byte for byte those in the release archive |

The typeface of the optional native UI's menus (`ui/`). The build embeds both files into the
program (`ui/cmake/embed_fonts.cmake` turns them into byte arrays at configure time); nothing is loaded at run time.
