"""One version everywhere: the Python package, liblzr (include/lzr.h) and the man page."""
import os
import re

import lzrans

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def test_package_version_is_lib_version():
    path = os.path.join(ROOT, "include", "lzr.h")
    if not os.path.exists(path):          # installed wheel tested outside the source tree
        return
    h = open(path).read()
    v = ".".join(re.search(r"^#define LZR_LIB_VERSION_%s +(\d+)" % k, h, re.M).group(1) for k in ("MAJOR", "MINOR", "PATCH"))
    assert lzrans.__version__ == v
    man = os.path.join(ROOT, "docs", "lzr.1")
    assert '"lzr %s"' % v in open(man).readline()


def test_version_shape():
    assert re.fullmatch(r"\d+\.\d+\.\d+", lzrans.__version__)
