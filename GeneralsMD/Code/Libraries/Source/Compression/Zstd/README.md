# Zstandard 1.5.7 (single file)

2026-12-01: the replay's quick saves are packed with Zstandard (lossless), which packs a save
about 1.7 times smaller than LZ4 at a similar speed.  zstd.c is the library's own amalgamation
(build/single_file_libs, combine.py) of facebook/zstd v1.5.7, without zstd's own threads and without
the dictionary builder: the game packs on its own writer threads.  zstd.h and zstd_errors.h are the
library's public headers.  BSD licence (LICENSE).
