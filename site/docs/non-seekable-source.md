# Non-seekable source files

How to use a **source** supplied through standard input, a named pipe, or a
FIFO rather than a regular file.

## Overview

It is possible to read the source file from a FIFO or named pipe. The encoder is
designed not to seek backward in the source, but this has implications for the
decoder's memory budget.

Use `-s -` to select standard input as the source:

```sh
source-command | xdelta3 -d -s - delta.vcdiff target
```

The source and the primary input cannot both use standard input. Use `./-` to
refer to a literal file named `-`.

If standard input is a redirected regular file and the caller has already read
a prefix, `-s -` uses the remaining bytes as the source. COPY offsets start at
the first unread byte, and the decoder can still seek within that part of the
file. Use `-a` when encoding from this position: armor hashes whole files.

## Details

Using the encoder's `-B` value or a larger one is sufficient to decode from a
pipe. A particular delta may need less. With `-v`, the encoder prints
`Minimum source window (-B)` when it emits source copies. This is the minimum
for a streaming decoder that splits its window into 32 blocks. Decoders that
use smaller blocks can sometimes stream the same delta with a smaller window.

If a COPY needs source data the decoder has already discarded, it cannot seek
back on a pipe and reports `non-seekable source in decode`. Raise `-B` to keep
more of the source in memory (see [Tuning the memory budget](tuning-memory.md)).

This non-seekable mode is the default for
[external compression](external-compression.md): when you pass a compressed
source file on the command line, xdelta3 forks the decompression command and
reads the source through a pipe.

!!! note "Armor mode requires a seekable source"
    [Armor mode](armor.md) (on by default) reads the source in full to compute
    and verify its BLAKE3 digest, which requires a seekable (regular) file. With
    a non-seekable source the decoder cannot verify it up front, so it warns and
    proceeds; pass `-a` to disable armor for fully streaming use.
