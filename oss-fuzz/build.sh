#!/bin/bash -eu
# OSS-Fuzz build: the harnesses, seed corpora and dictionaries live in the
# lzrans repository (fuzz/); this only calls its build script.
"$SRC/lzrans/fuzz/build.sh"
