# Installing lzrans

lzrans ships three things built from the same C core (`src/lzrans/`); all three
write byte-identical LZR frames (docs/FORMAT.md).

| Part | What it is | How to get it |
|---|---|---|
| `lzrans` | Python package (CPython extension) | `pip install lzrans` |
| `liblzr` | C library, public header `include/lzr.h` | build from source (make or CMake) |
| `lzr` | xz-style command-line tool (`unlzr`, `lzrcat` aliases) | build from source |

## Python package

```sh
pip install lzrans
python -c "import lzrans; print(lzrans.__version__)"
```

Binary wheels (no compiler needed):

| Platform | Architectures | Python |
|---|---|---|
| Linux (manylinux glibc 2.28+, musllinux 1.2+) | x86-64, aarch64 | 3.10-3.14 |
| macOS 10.13+ (x86-64), 11+ (Apple silicon) | x86-64, arm64 | 3.10-3.14 |
| Windows 10+ | x86-64 (AMD64) | 3.10-3.14 |

Elsewhere pip builds the source distribution, which needs a C11 compiler (GCC,
Clang, or on Windows Visual Studio 2019 16.8+ / Build Tools) and the Python headers:

```sh
pip install --no-binary lzrans lzrans      # force a source build
pip install "lzrans @ git+https://github.com/qbit-core/lzrans"   # latest main
```

From a checkout, for development:

```sh
pip install -e .[test]
pytest
```

## liblzr and the lzr CLI

Needs a C11 compiler and `make` or CMake 3.13+. Threads are POSIX threads, or
Win32 threads on Windows (no extra library).

```sh
make                       # build/c/liblzr.a, liblzr.so (.dylib on macOS), lzr, unlzr, lzrcat
make check                 # C API tests + CLI / tar round trips
sudo make install          # PREFIX=/usr/local, DESTDIR supported
```

or with CMake:

```sh
cmake -B build/cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build/cmake -j
ctest --test-dir build/cmake
sudo cmake --install build/cmake
```

### Windows

The GitHub release has `lzr-X.Y.Z-windows-x64.zip` (`lzr.exe`, `unlzr.exe`,
`lzrcat.exe`; no runtime DLLs needed). To build with Visual Studio 2019 16.8+ or the
Build Tools (CMake ships with them):

```bat
cmake -B build\cmake
cmake --build build\cmake --config Release
ctest --test-dir build\cmake -C Release
cmake --install build\cmake --config Release --prefix C:\lzr
```

With MinGW-w64 (MSYS2 UCRT64 or similar): `cmake -B build/cmake -G Ninja` (or
`"MinGW Makefiles"`), then the same build steps. The library is `lzr.dll` + `lzr.lib`
(import library) and `lzr_static.lib` with MSVC; `liblzr.dll`, `liblzr.dll.a` and
`liblzr_static.a` with MinGW. The Makefile is POSIX only.

On Windows `lzr` takes UTF-8 / Unicode file names, reads and writes standard input
and output in binary mode, and copies the input's timestamps to the output file
(not permissions or owner). Wildcards are not expanded by `lzr` itself; use a shell
that expands them (PowerShell: `lzr -9 (Get-ChildItem *.log)`).

### Installed files

`make install` / `cmake --install` put `lzr.h`, the static and shared library
(`liblzr.so.1`: the soname follows the major version), `lzr.pc` for pkg-config,
`lzrConfig.cmake` (CMake: `find_package(lzr)`, target `lzr::lzr_shared` or
`lzr::lzr_static`), the CLI and its man page in place.

```sh
cc app.c $(pkg-config --cflags --libs lzr)
```

Build options: `CFLAGS` (default `-O3`), `-DLZR_NO_ASM`, `-DLZR_NO_BMI2`,
`-DLZR_NO_SIMD` disable the x86-64 specific code paths (output is the same).

## Using lzr with other tools

```sh
tar -I 'lzr -11 -T0' -cf src.tar.lzr src/     # create
tar -I lzr -xf src.tar.lzr                    # extract
lzr -dc big.lzr | sha256sum
```

## Versions and compatibility

- The Python package version is the liblzr version (`LZR_LIB_VERSION_*` in
  `include/lzr.h`, `lzr_version_string()`, `lzrans.__version__`).
- Semantic versioning from 1.0.0: a minor release may add API and frame features
  (new flags or block types are additive, see FORMAT.md section 2), a patch release
  only fixes bugs. The shared library ABI is stable within a major version.
- Every 1.x decoder reads every frame any 1.x encoder writes with the same or an
  older feature set; a frame that uses a newer feature is reported as
  "unsupported", not as corrupt. Frames from pre-1.0 versions 5 and 6 still decode.
- Compressed output for a given input, level and options is stable within a minor
  release and identical across platforms and thread counts.
