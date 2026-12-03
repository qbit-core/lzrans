#!/bin/bash -eu
# Build the liblzr fuzzers (OSS-Fuzz / ClusterFuzzLite convention).
#
# Uses $CC, $CFLAGS, $LIB_FUZZING_ENGINE, $SRC, $OUT as set by the OSS-Fuzz
# base-builder image. Locally:  make fuzz   (see Makefile), or e.g.
#   CC=clang CFLAGS="-O1 -g -fsanitize=address,undefined" \
#   LIB_FUZZING_ENGINE=-fsanitize=fuzzer OUT=build/fuzz fuzz/build.sh
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${OUT:?set OUT}; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
WORK=${WORK:-$OUT/work}
mkdir -p "$OUT" "$WORK"

CORE="api enc dec opt crc32 huf fse"
EXTRA=""
# MemorySanitizer cannot see through inline assembly: use the C paths.
case "${SANITIZER:-} ${CFLAGS}" in
  *memory*) EXTRA="-DLZR_NO_ASM -DLZR_NO_BMI2" ;;
esac

objs=""
for f in $CORE; do
  $CC $CFLAGS $EXTRA -std=gnu11 -pthread -I"$ROOT/include" -c "$ROOT/src/lzrans/$f.c" -o "$WORK/$f.o"
  objs="$objs $WORK/$f.o"
done

for fz in fuzz_decompress fuzz_decompress_stream fuzz_decompress_mt fuzz_roundtrip; do
  $CC $CFLAGS $EXTRA -std=gnu11 -pthread -I"$ROOT/include" -c "$ROOT/fuzz/$fz.c" -o "$WORK/$fz.o"
  # link with the C++ driver as OSS-Fuzz expects (some engines need libc++)
  ${CXX:-$CC} $CFLAGS "$WORK/$fz.o" $objs $LIB_FUZZING_ENGINE -pthread -lm -o "$OUT/$fz"
done

# Seed corpora: golden vectors + generated frames. The generator is built
# without sanitizers or fuzzing flags.
SEEDS="$WORK/seeds"
rm -rf "$SEEDS" && mkdir -p "$SEEDS"
${SEED_CC:-clang} -O2 -std=gnu11 -pthread -I"$ROOT/include" "$ROOT/fuzz/gen_seeds.c" \
  $(for f in $CORE; do echo "$ROOT/src/lzrans/$f.c"; done) -lm -o "$WORK/gen_seeds"
"$WORK/gen_seeds" "$SEEDS"
cp "$ROOT"/tests/vectors/*.lzr "$SEEDS/"
(cd "$SEEDS" && rm -f "$OUT"/*_seed_corpus.zip &&
  zip -q "$OUT/fuzz_decompress_seed_corpus.zip" *.lzr &&
  cp "$OUT/fuzz_decompress_seed_corpus.zip" "$OUT/fuzz_decompress_stream_seed_corpus.zip" &&
  cp "$OUT/fuzz_decompress_seed_corpus.zip" "$OUT/fuzz_decompress_mt_seed_corpus.zip" &&
  zip -q "$OUT/fuzz_roundtrip_seed_corpus.zip" r-*)

for fz in fuzz_decompress fuzz_decompress_stream fuzz_decompress_mt; do
  cp "$ROOT/fuzz/lzr.dict" "$OUT/$fz.dict"
done
for o in "$ROOT"/fuzz/*.options; do
  if [ -e "$o" ]; then cp "$o" "$OUT/"; fi
done
