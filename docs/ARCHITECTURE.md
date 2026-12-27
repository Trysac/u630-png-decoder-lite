# Architecture

`png-decoder-lite` is a single C++20 library with one public header, `include/trysac/png_decoder_lite/png.hpp`, and one implementation file, `src/png.cpp`.

## Pipeline

1. `read_chunks` checks the signature and walks the chunks. Each chunk length (at most 2^31-1), its CRC-32 and its four-letter type are validated before the data is used. A state machine enforces the order rules (IHDR first, PLTE and tRNS before IDAT, contiguous IDAT, IEND last).
2. IHDR is checked against `Limits::max_pixels` and a hard cap of 2^56 pixels before any pixel memory exists.
3. The IDAT payloads are joined and decoded by `inflate_zlib`: zlib header, the library's own inflate (stored, fixed and dynamic blocks, bounded by the exact size the header implies) and the Adler-32.
4. `unfilter` reverses the five filters in place, pass by pass (one pass, or the seven Adam7 passes), and `scatter` writes the samples into the image.
5. `to_rgba8` converts any image to four bytes per pixel using the palette and the tRNS key.

## Safety

The decoder throws only `DecodeError` (a `std::runtime_error` with a stable `ErrorCode`). Messages are fixed strings and never copy the input. Output of inflate is capped by a caller limit, the pixel count by `Limits`, and no allocation depends on an unchecked header field.

## Tests

`tests/support.hpp` holds a small encoder (stored blocks, all filters, Adam7) used by the round-trip property test `encode_decode`, and the `hostile_input` test cuts and mutates a sample file. PngSuite tests are tagged `[conformance]` and run only in CI.
