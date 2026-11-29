# Changelog

Versions follow semantic versioning from 1.0.0 (docs/INSTALL.md). The Python package,
liblzr and the lzr CLI share one version number.

## 1.0.0 (unreleased)

First stable release. Frame format LZR 1.2 (frame version 7, docs/FORMAT.md),
frozen with golden vectors and a reference decoder.

- Levels -3..11: ultra-fast (-3..-1), zstd-class fast levels (0-10: Huffman + tANS,
  block types 5/6), xz-class level 11 (LZMA-style token coding, block types 4/7).
- Streaming compression and decompression with bounded memory; windows up to 2 GiB
  (`window_log` 18..31, decoder limit `max_window_log`, default 27).
- Multithreaded compression at every level, output identical for any thread count.
- Parallel decompression: segment reset points with seek index (levels 9-10 default
  48 MiB), pipelined entropy decoding, and level 11 chunked blocks (type 7, 16 MiB).
- Filters: x86 branch conversion, 16-bit delta, `filter="auto"`.
- XXH64 content checksum.
- liblzr C library (`include/lzr.h`), xz-style `lzr` CLI (tar `-I lzr`), man page,
  pkg-config and CMake package files.
- Fuzzing: libFuzzer harnesses, ClusterFuzzLite on pull requests, OSS-Fuzz files.
- Windows support: Win32 threads (all threaded paths, same output as on Linux), MSVC
  and MinGW-w64 builds (CMake, setup.py), `lzr.exe` with Unicode file names and
  binary standard streams; Windows CI.
- Packaging: binary wheels for Linux and macOS (x86-64, arm64) and Windows (x86-64),
  Python 3.10-3.14, and a Windows CLI zip on the GitHub release;
  one version number shared by the package and the library (was 0.4.0.dev0 / 0.17.0).
- liblzr soname is now `liblzr.so.1`.

Development history before 1.0 (phases P1-P25) is in the README roadmap and the
pull requests.
