# Fuzzing liblzr

Four [libFuzzer](https://llvm.org/docs/LibFuzzer.html) harnesses in `fuzz/` test
the public C API (`include/lzr.h`). They run under AddressSanitizer,
UndefinedBehaviorSanitizer and MemorySanitizer, locally, in GitHub Actions
(ClusterFuzzLite) and, once the project is accepted, on OSS-Fuzz.

| Harness | Input | What it checks |
|---|---|---|
| `fuzz_decompress` | any bytes | `lzr_get_frame_info`, `lzr_decompress`, `lzr_decompress_ds` with exact, larger and too small buffers; no memory errors, only documented error codes, the two one-shot decoders agree |
| `fuzz_decompress_stream` | any bytes | `lzr_decompress_stream` with input and output handed over in random pieces (0 B .. 1 MiB), concatenated frames; the stream decodes a frame **iff** the one-shot decoder does, to the same bytes and frame length; every call with input and room makes progress |
| `fuzz_decompress_mt` | any bytes | `lzr_decompress_ds` with 2..8 threads (segment-parallel and pipelined decoders) against one thread: same result, same bytes |
| `fuzz_roundtrip` | 4 parameter bytes + content | level -3..11, window log, x86 or delta16 filter, threads 1..4, segment mode, pledged size; content sometimes expanded to 2.5 MiB to reach segments and jobs. Streaming compression with random buffer sizes gives the bytes of one-shot compression; the frame fits `lzr_compress_bound`; it decodes back one-shot, streamed and with threads |

Sizes and thread counts that are not in the fuzzed bytes come from a PRNG
seeded by a hash of the input, so a crashing input always reproduces.

Seed corpora: the 122 golden vectors (`tests/vectors/*.lzr`) plus frames that
`fuzz/gen_seeds.c` writes at every level, with and without content size, x86
filter, segment mode (reset points + seek index) and concatenated frames.
`fuzz/lzr.dict` holds frame tokens for the decoder harnesses.

## Running locally

Needs clang with the libFuzzer runtime (Ubuntu: `apt install clang libclang-rt-18-dev`).

```sh
make fuzz                                  # ASan + UBSan, into build/fuzz
make fuzz FUZZ_SAN=memory FUZZ_OUT=build/fuzz-msan
cd build/fuzz
mkdir -p corpus && unzip -o fuzz_decompress_seed_corpus.zip -d corpus
./fuzz_decompress corpus -dict=fuzz_decompress.dict -max_len=1048576 -rss_limit_mb=3072 -jobs=4
./fuzz_decompress crash-<sha1>              # reproduce a crash
```

`fuzz/build.sh` follows the OSS-Fuzz conventions (`$CC`, `$CFLAGS`,
`$LIB_FUZZING_ENGINE`, `$OUT`), so the same script serves all three setups.
MemorySanitizer builds define `LZR_NO_ASM` and `LZR_NO_BMI2` (it cannot see
through inline assembly). Decoded output is capped at 32 MiB per input, and
the round trip keeps windows at or below 4 MiB, levels 9-11 at or below
96 KiB and levels 7-8 at or below 1 MiB of content, and compresses content
that segment mode cuts into several segments with one thread (parallel
segment compression runs 8-10x slower under libFuzzer's instrumentation).
This keeps it fast: about a second per input under ASan. The nightly corpus
prune runs every input once and must finish in its time budget, and the
target that happens to run first gets only `fuzz-seconds / 4`.

## Continuous fuzzing in GitHub Actions (ClusterFuzzLite)

* `.github/workflows/cflite_pr.yml`: every pull request that touches the
  library, the harnesses or the fuzzing setup fuzzes the changed code for 10
  minutes per sanitizer (address, undefined, memory); crashes fail the check
  and are uploaded as artifacts.
* `.github/workflows/cflite_batch.yml`: one hour per sanitizer every day on
  `main`, then a corpus prune. The corpus is kept between runs as a workflow
  artifact (ClusterFuzzLite's default storage); no secrets are needed.

Both build in `.clusterfuzzlite/Dockerfile` (the OSS-Fuzz base image).

## OSS-Fuzz

`oss-fuzz/` holds the three files of an OSS-Fuzz project. To submit:

1. Fork <https://github.com/google/oss-fuzz> and copy `oss-fuzz/*` to
   `projects/lzrans/`.
2. In `project.yaml`, replace `MAINTAINER_EMAIL` with the maintainer's
   address (it must be linked to a Google account; crash reports and
   ClusterFuzz access go there).
3. Check the build: `python infra/helper.py build_image lzrans`,
   `python infra/helper.py build_fuzzers --sanitizer address lzrans`,
   `python infra/helper.py check_build lzrans` (repeat with `memory` and
   `undefined`).
4. Open a pull request against google/oss-fuzz.

OSS-Fuzz accepts projects that are widely used or critical to
infrastructure, so a young project may be asked to wait; ClusterFuzzLite
gives the same fuzzing on every pull request in the meantime.

## Findings

Bugs found and fixed while the harnesses were written (none changes the
format or the compressed output):

* `lzr_decompress_stream` buffered all output of each 64 KiB input piece
  before draining it: ~26-byte blocks expand to 256 KiB, so one call with a
  4 KiB output buffer could allocate ~650 MB, against the documented bound
  (about the window). The decoder now stops after ~1 MiB of output and
  leaves the rest of the input with the caller (`lzr_dctx_set_out_limit`).
* `lzr_decompress` / `lzr_decompress_ds` decoded frames without a content
  size completely before checking `dst_cap`, so a 4 KiB destination could
  cost the full decoded size in memory. Decoding now stops at `dst_cap`
  (`LZR_ERR_DST_SIZE`).
* UBSan: pointer arithmetic on a NULL buffer when a block produced 0 bytes
  (`buf_append`).
* MSan: the optimal parser read an uninitialized model state at levels that
  do not price it (block type 5 parse); it never reached the output.
* MSan: after a corrupt block, the pipelined decoder still finalized a
  checksum over output that was never decoded; the hash is now only
  computed on success (the result was an error either way).
