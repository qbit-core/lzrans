"""Build script for the lzrans C extension (setuptools ext_modules).

The extension compiles the same core sources as liblzr (Makefile / CMakeLists.txt);
module.c binds the core API (src/lzrans/core.h) directly, which lets one-shot
decompress write straight into the result bytes object."""
import glob
import os
import re
from setuptools import Extension, setup
from setuptools.command.build_ext import build_ext


def lib_version():
    """Package version = liblzr version: the LZR_LIB_VERSION_* macros in include/lzr.h."""
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "include", "lzr.h")) as f:
        h = f.read()
    return ".".join(re.search(r"^#define LZR_LIB_VERSION_%s +(\d+)" % k, h, re.M).group(1) for k in ("MAJOR", "MINOR", "PATCH"))


# Flags by compiler, not platform: MSVC on Windows, GCC/Clang elsewhere and for MinGW.
MSVC_FLAGS = ["/O2", "/std:c11", "/D_CRT_SECURE_NO_WARNINGS"]   # C11 for `restrict` (VS 2019 16.8+)
GCC_FLAGS = ["-O3", "-std=gnu11", "-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-missing-field-initializers"]


class BuildExt(build_ext):
    def build_extensions(self):
        msvc = self.compiler.compiler_type == "msvc"
        for ext in self.extensions:
            ext.extra_compile_args = MSVC_FLAGS if msvc else GCC_FLAGS
            # threads: pthreads on POSIX; Windows (MSVC and MinGW) uses Win32 threads (thread.h)
            ext.libraries = [] if os.name == "nt" else ["m", "pthread"]
        super().build_extensions()


setup(
    version=lib_version(),
    cmdclass={"build_ext": BuildExt},
    ext_modules=[
        Extension(
            "lzrans._lzrans",
            sources=[
                "src/lzrans/module.c",
                "src/lzrans/enc.c",
                "src/lzrans/dec.c",
                "src/lzrans/opt.c",
                "src/lzrans/crc32.c",
                "src/lzrans/huf.c",
                "src/lzrans/fse.c",
            ],
            depends=sorted(glob.glob("src/lzrans/*.h")) + ["include/lzr.h"],   # rebuild when a header changes
            include_dirs=["src/lzrans"],
        )
    ],
)
