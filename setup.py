"""Build script for the lzrans C extension (setuptools ext_modules).

The extension compiles the same core sources as liblzr (Makefile / CMakeLists.txt);
module.c binds the core API (src/lzrans/core.h) directly, which lets one-shot
decompress write straight into the result bytes object."""
import glob
import os
import re
import sys
from setuptools import Extension, setup


def lib_version():
    """Package version = liblzr version: the LZR_LIB_VERSION_* macros in include/lzr.h."""
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "include", "lzr.h")) as f:
        h = f.read()
    return ".".join(re.search(r"^#define LZR_LIB_VERSION_%s +(\d+)" % k, h, re.M).group(1) for k in ("MAJOR", "MINOR", "PATCH"))


extra = ["/O2"] if sys.platform == "win32" else ["-O3", "-std=gnu11", "-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-missing-field-initializers"]

setup(
    version=lib_version(),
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
            extra_compile_args=extra,
            libraries=[] if sys.platform == "win32" else ["m", "pthread"],
        )
    ],
)
