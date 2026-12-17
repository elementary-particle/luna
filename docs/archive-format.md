# The .luna binary format

This is the revision 2 reference for readers, writers and integrity tests.
For distribution commands and `game.json`, use [Package a game](game-archive.md).
The [reference reader and writer](../src/fs/package_file_source.cpp) reject
other revisions.

## Layout

```text
[32-byte header] [members in index order] [uncompressed index] [48-byte footer]
                  └─ per file: [payloads] [local descriptors] [32-byte trailer]
```

All integers are unsigned little-endian. Stored offsets count from byte zero
of the archive. Offsets in the tables below are local to the named structure.
Structures are packed without alignment gaps. All reserved bytes must be zero.
No timestamps, host permissions or native structs are serialized.

Every CRC uses CRC-32/ISO-HDLC with reflected polynomial `0xEDB88320`, initial
state `0xFFFFFFFF` and final XOR `0xFFFFFFFF`. The check value for ASCII
`123456789` is `0xCBF43926`. Empty input has CRC zero.

## Header and footer

Read the header at offset zero and the footer exactly 48 bytes from EOF.
Check the declared length against the backing file and require
`index_offset + index_size = archive_size - 48`.

| Header offset | Bytes | Content |
| --- | --- | --- |
| 0 | 8 | ASCII `LUNAPACK` |
| 8 | 4 | Revision `2` |
| 12 | 4 | Chunk size `262144` |
| 16 | 12 | Reserved |
| 28 | 4 | CRC over header bytes 0–27 |

| Footer offset | Bytes | Content |
| --- | --- | --- |
| 0 | 8 | ASCII `LUNAEND2` |
| 8 | 8 | Index offset |
| 16 | 8 | Index size |
| 24 | 8 | Archive size including footer |
| 32 | 4 | File count |
| 36 | 4 | CRC over the full index |
| 40 | 4 | Copy of header CRC |
| 44 | 4 | CRC over footer bytes 0–43 |

## Index and paths

Read exactly `file_count` records, in strictly ascending order by unsigned
UTF-8 path bytes. No trailing index bytes are allowed.

| Record offset | Bytes | Content |
| --- | --- | --- |
| 0 | 4 | Path byte length `n` |
| 4 | 4 | Chunk count `k` |
| 8 | 8 | Decoded file size |
| 16 | `n` | UTF-8 path without terminator |
| `16 + n` | `32 × k` | Chunk descriptors in payload order |

A path contains 1–4096 bytes of valid UTF-8 scalar values. Use relative paths
with `/` separators. Reject empty components, `.`, `..`, backslashes, colons,
NUL, ASCII control characters and DEL. Preserve case and Unicode spelling.
Directories are implicit. Empty directories disappear. Duplicate files
and file/directory conflicts are invalid. Treat names as virtual paths,
since even names reserved on Windows can occur.

The file size determines `k = ceil(decoded_size / 262144)`. Each nonfinal
chunk decodes to exactly 262144 bytes. The last holds the remainder up to
that size.

## Members and chunk descriptors

Start the first member at byte 32. Place all chunk payloads back to back,
then repeat the file's index descriptors byte for byte, then append its
trailer. The next member begins immediately after the trailer. The final
member ends at the index. Reject gaps, overlaps, reused ranges, extra bytes
and extents outside the data region.

| Descriptor offset | Bytes | Content |
| --- | --- | --- |
| 0 | 8 | Absolute payload offset |
| 8 | 4 | Stored size |
| 12 | 4 | Decoded size |
| 16 | 4 | Codec, `0` for stored or `1` for an independent LZ4 block |
| 20 | 4 | CRC of decoded bytes |
| 24 | 4 | CRC of stored bytes |
| 28 | 4 | Reserved |

Codec 0 requires identical sizes and CRCs. Codec 1 requires
`0 < stored_size < decoded_size <= 262144` and exactly the declared output
length. Reject any other codec. Empty files have no chunks and still have
a trailer.

| Trailer offset | Bytes | Content |
| --- | --- | --- |
| 0 | 8 | ASCII `LUNAFIL2` |
| 8 | 8 | Decoded file size |
| 16 | 8 | Member size including payloads, local descriptors and trailer |
| 24 | 4 | Chunk count |
| 28 | 4 | CRC over trailer bytes 0–27 |

The overhead is 80 bytes per archive, `48 + n` per file and 64 per chunk.
For example, a single stored three-byte file named `a` occupies 196 bytes.
Its payload begins at 32, local descriptor at 35, trailer at 67, index at 99
and footer at 148.

## Reader limits and checks

The archive and each decoded file must fit in `INT64_MAX` bytes. The index
limit is 64 MiB, optionally reduced with `PackageOpenOptions::max_index_size`.
The reference implementation allows up to one million total entries including
implicit directories and the root. Implicit directory names together must
fit in 64 MiB. Check sizes before allocation and arithmetic before slicing.

| Stage | Validation |
| --- | --- |
| Open archive | Header, footer, index checksum, canonical names, ordering, counts and member extents |
| Open member | Local descriptors against index and trailer against decoded and member lengths |
| Read a stored chunk | Verify CRC on first access, then remember success for this immutable mount |
| Decode an LZ4 block | Verify stored CRC, decoded length and decoded CRC |
| Map a whole file | Check all its chunks before returning the bytes |
| `VerifyPackage` or bypass-cache reads | Repeat integrity checks for the accessed data even after an earlier successful read |

A stream can return verified bytes and a failure together if a later chunk
is corrupt. Native callers must inspect both status and byte count.
Corruption yields `format_error`. I/O errors and budget violations have
separate statuses. An unopened damaged asset can coexist with readable files.
Checksums supply neither authentication nor repair.

## Compression and access costs

`WritePackage` sorts paths, probes each seekable input and reads it again
to emit payloads. A file must save at least 1% overall to enable compression.
Within it, chunks that would grow or stay the same are stored. There is no
shared dictionary. Stable inputs and the same encoder produce deterministic
bytes. Discard partial output on failure. The [CLI](../tools/pack/main.cpp)
does this before publishing a verified file.

- **Stored files** occupy contiguous payload bytes. A direct `MapFile` view
  keeps the read-only archive mapping alive. Streams copy from that mapping
  into the caller's buffer. A first 4 KiB read may checksum 256 KiB.
- **Compressed files** need an owned buffer for whole-file access, subject
  to `ReadOptions::max_size`. Streaming retains at most one decoded chunk
  per cursor.
- **Archive backing** defaults to native mapping. When unavailable or
  disabled via `PackageOpenOptions::prefer_native_mapping`, a seekable stream
  stays open. Seek and read share a short lock. Decoding happens outside it.
- **Asset backing** is selected separately. Set `ReadOptions::prefer_native_mapping`
  to false to request a copy. If a direct mapping is unavailable and owned
  fallback is forbidden, the operation returns `unsupported`. Empty files use
  empty owned buffers.

Replacing a path leaves existing mappings and streams on their original
backing. Never truncate or modify a mounted archive in place. For boundary,
corruption and lifetime cases, see the [package regression](../test/behavior/package.cpp).
