# Write the PNG decoder and inflate by hand with one error type

Status: accepted (generated, pending human review)

## Context

Small tools want to read a PNG without pulling in zlib and libpng, and fast decoders read outside their buffers on damaged files. The library must have no dependencies and must treat every input as hostile.

## Decision

Implement chunk parsing, CRC-32, Adler-32, inflate, unfiltering and Adam7 in one translation unit using only the standard library. Every failure throws DecodeError carrying a stable ErrorCode. Sizes are checked before allocation: Limits::max_pixels on the IHDR, and the exact expected raw size as the inflate output limit. Limits has a single field so that designated initialisation stays warning-free. Image keeps raw samples (one byte per sample up to depth 8, two big-endian bytes for depth 16) and to_rgba8 does the conversion.

## Consequences

No third-party code to audit and no memory unsafety from untrusted input, at the cost of a slower decoder than libpng and no support for encoding, animation or colour profiles. Palette and transparency stay available in the Image, and the unscaled samples keep the decode lossless.
