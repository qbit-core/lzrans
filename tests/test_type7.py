"""Block type 7, chunked tokens (docs/FORMAT.md 7.7, format 1.2): level 11
output, parallel two-phase decoding, the chunk parameter."""
import os
import random
import struct
import sys

import pytest

import lzrans

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import refdec  # noqa: E402

MB = 1 << 20
FLAG_CHUNKED = 0x10


def mutated(n, seed, every=300):
    rnd = random.Random(seed)
    base = bytes(rnd.choices(b"abcdefghijklmnopqrstuvwxyz ,.\n", k=20000))
    out = bytearray()
    while len(out) < n:
        off = rnd.randrange(len(base) - 4000)
        seg = bytearray(base[off:off + rnd.randrange(500, 4000)])
        for i in range(0, len(seg), every):
            seg[i] = rnd.randrange(256)
        out += seg
    return bytes(out[:n])


def block_types(blob):
    return [(ev[1], ev[3][0] if ev[1] == 7 else None) for ev in refdec.blocks(blob) if ev[0] == "block" and ev[1] != 2]


@pytest.fixture(scope="module")
def data():
    # long-range repeats: chunk 3 copies from chunk 1
    a = mutated(MB + 300000, 1)
    return a + mutated(MB, 2) + a[100000:900000]


@pytest.fixture(scope="module")
def blob(data):
    return lzrans.compress(data, level=11, chunk=MB)


def test_level11_writes_type7(blob, data):
    assert blob[5] & FLAG_CHUNKED
    kinds = block_types(blob)
    assert {t for t, _ in kinds} == {7}
    starts = [i for i, (t, f) in enumerate(kinds) if f == 1]
    assert starts[0] == 0 and len(starts) >= 3   # a new chunk at least every MiB


def test_default_chunk_is_16mib():
    d = mutated(3 * MB, 3)
    kinds = block_types(lzrans.compress(d, level=11))
    assert [f for _, f in kinds].count(1) == 1


@pytest.mark.parametrize("threads", [1, 2, 3, 4, 8])
def test_parallel_decode(blob, data, threads):
    assert lzrans.decompress(blob, threads=threads) == data


def test_streaming_decode(blob, data):
    d = lzrans.Decompressor()
    out = b"".join(d.decompress(blob[i:i + 65537]) for i in range(0, len(blob), 65537))
    assert d.eof and out == data


def test_reference_decoder(blob, data):
    assert refdec.decode(blob) == data


def test_output_independent_of_threads(data):
    one = lzrans.compress(data, level=11, chunk=MB, threads=1)
    assert lzrans.compress(data, level=11, chunk=MB, threads=4) == one
    c = lzrans.Compressor(level=11, chunk=MB, threads=2)
    st = b"".join(c.compress(data[i:i + 300000]) for i in range(0, len(data), 300000)) + c.flush()
    assert lzrans.decompress(st, threads=4) == data


def test_chunk0_writes_type4(data):
    b = lzrans.compress(data[:600000], level=11, chunk=0)
    assert not b[5] & FLAG_CHUNKED
    assert {t for t, _ in block_types(b)} == {4}
    assert lzrans.decompress(b, threads=4) == data[:600000]


def test_chunk_parameter_checks():
    for bad in (-2, 1, MB - 1, 32 * MB + 1):
        with pytest.raises(ValueError):
            lzrans.compress(b"x", level=11, chunk=bad)
        with pytest.raises(ValueError):
            lzrans.Compressor(level=11, chunk=bad)
    # other levels ignore it
    assert lzrans.compress(b"abc" * 1000, level=5, chunk=MB) == lzrans.compress(b"abc" * 1000, level=5)


def test_segments_with_chunks(data):
    b = lzrans.compress(data, level=11, segment=MB, chunk=MB)
    assert b[5] & FLAG_CHUNKED
    for t in (1, 4):
        assert lzrans.decompress(b, threads=t) == data


@pytest.mark.parametrize("filt", ["delta16", "x86"])
def test_filters(filt):
    rnd = random.Random(7)
    d = bytes(rnd.randrange(40) for _ in range(MB + 70000))
    b = lzrans.compress(d, level=11, chunk=MB, filter=filt)
    for t in (1, 4):
        assert lzrans.decompress(b, threads=t) == d


def test_stored_block_closes_chunk():
    rnd = random.Random(8)
    d = mutated(1 << 18, 9) + rnd.randbytes(1 << 18) + mutated(300000, 9)
    b = lzrans.compress(d, level=11, chunk=MB)
    kinds = block_types(b)
    i = [t for t, _ in kinds].index(0)
    assert kinds[i + 1] == (7, 1)        # the block after the stored one starts a chunk
    for t in (1, 3):
        assert lzrans.decompress(b, threads=t) == d


def _blocks_raw(blob):
    """[(type byte, raw, payload)] of a frame without its end block, plus the header."""
    hl = 16 if blob[5] & 2 else 8
    pos, out = hl, []
    while True:
        t, raw, comp = blob[pos], *struct.unpack_from("<II", blob, pos + 1)
        if t == 2:
            return blob[:hl], out
        out.append((t, raw, blob[pos + 9:pos + 9 + comp]))
        pos += 9 + comp


def _join(header, blks, content):
    h = bytearray(header)
    for t, raw, p in blks:
        h += bytes([t]) + struct.pack("<II", raw, len(p)) + p
    return bytes(h) + bytes([2]) + struct.pack("<II", 0, 4) + struct.pack("<I", refdec.xxh64(content) & 0xFFFFFFFF)


def test_chunk_too_long_is_corrupt():
    # a chunk of exactly 32 MiB is valid; turning the next chunk start into a
    # continuation makes it longer than CHUNK_MAX (decoders check this before
    # decoding the block)
    d = bytes(33 * MB)
    b = lzrans.compress(d, level=11, chunk=32 * MB)
    hdr, blks = _blocks_raw(b)
    assert blks[128][2][0] == 1
    assert lzrans.decompress(b, threads=4) == d
    t, raw, p = blks[128]
    blks[128] = (t, raw, b"\x00" + p[14:])
    bad = _join(hdr, blks, d)
    for th in (1, 4):
        with pytest.raises(lzrans.LzransError) as ei:
            lzrans.decompress(bad, threads=th)
        assert not isinstance(ei.value, lzrans.ChecksumError) and "unsupported" not in str(ei.value)


def test_errors_same_in_parallel(blob, data):
    # a damaged payload in the third chunk: same error kind with any thread count
    hdr, blks = _blocks_raw(blob)
    i = [k for k, (t, _, p) in enumerate(blks) if p[0] == 1][2]
    t, raw, p = blks[i + 1]
    blks[i + 1] = (t, raw, p[:-1])
    bad = _join(hdr, blks, data)
    kinds = set()
    for th in (1, 2, 4):
        with pytest.raises(lzrans.LzransError) as ei:
            lzrans.decompress(bad, threads=th)
        kinds.add(type(ei.value))
    assert len(kinds) == 1
