# LZ4 1.10.0 (lib/lz4.c, lib/lz4.h), vendored unchanged

From https://github.com/lz4/lz4, tag v1.10.0. BSD 2-Clause License (LICENSE here, as in the
library's lib/ folder).

2026-11-23 (Multi-Core 6): a replay's rewind points are written compressed with it
(GameState.cpp, CheckpointWriter). Lossless: every file is unpacked again on the writer
thread and compared with the bytes saved before it is written, and written as saved if
the two differ. A rewind point compressed about 4.4 to 1 in a test: 100 GB a run-through
becomes about 23 GB.
