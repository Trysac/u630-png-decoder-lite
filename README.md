# png-decoder-lite

PNG decoder without dependencies, with its own inflate, all colour types, Adam7 interlace and strict limits for hostile files. C++20, namespace `trysac::png_decoder_lite::png`, CMake target `trysac::png_decoder_lite`.

## Problem

Small tools need to read a PNG without bringing two libraries, and quick decoders read outside their buffers when a file is damaged. This library decodes PNG files from memory, checks every chunk CRC and the zlib Adler-32, bounds its output by caller limits, and reports each failure as a typed error.

## Installation

The package is not published. Add the repository as a subdirectory (or with `FetchContent`) and link the target:

```cmake
add_subdirectory(u630-png-decoder-lite)
target_link_libraries(my_app PRIVATE trysac::png_decoder_lite)
```

## Usage

```cpp
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>
#include "trysac/png_decoder_lite/png.hpp"
int main(int, char** argv) { namespace png = trysac::png_decoder_lite::png;
  std::ifstream in(argv[1], std::ios::binary);
  const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  try { const auto i = png::decode(std::as_bytes(std::span(raw))); std::cout << i.width << 'x' << i.height << '\n'; }
  catch (const png::DecodeError& e) { std::cout << e.what() << '\n'; } }
```

## Public API

- `png::decode(bytes, Limits{})` returns an `Image` with `width`, `height`, `channels`, `bit_depth`, `color_type`, `pixels`, `palette`, `transparent_key` and `gamma`.
- `png::inflate(bytes, limit)` decodes raw deflate data and returns at most `limit` bytes.
- `png::to_rgba8(image)` returns 4 bytes per pixel; palette and tRNS are applied, and sub-byte and 16-bit samples are scaled to 8 bits.
- `png::DecodeError` is a `std::runtime_error` with a stable `code()`: `truncated`, `bad_signature`, `bad_chunk`, `bad_crc`, `bad_header`, `bad_checksum`, `bad_data`, `bad_distance`, `bad_filter`, `too_large`, `unknown_critical_chunk`.
- `Limits::max_pixels` (default 100'000'000) is checked on the IHDR before any pixel memory is taken. Chunk lengths above 2^31-1 and dimensions above 2^31-1 are refused.
- Unknown ancillary chunks are ignored; unknown critical chunks (uppercase first letter) raise `unknown_critical_chunk`.
- Ancillary support: tRNS for colour types 0, 2 and 3; gAMA is stored in `Image::gamma`. Pixel values are not changed by gAMA.

See [docs/SECURITY.md](docs/SECURITY.md) for the threat model and limits.

## Conformance

Tests tagged `[conformance]` read the public suite PngSuite 2017jul19 by Willem van Schaik. `ci/conformance-setup.sh` downloads it and checks its SHA-256 before unpacking. The suite was not run for this change: no result is claimed. The suite is read from `build/conformance/pngsuite`; without it the tests skip with a message. Small hand-written cases always run.

## How to verify

```sh
cmake -P scripts/configure.cmake
cmake -P scripts/check.cmake
# CI only: the PngSuite tier
eval "$(bash ci/conformance-setup.sh)"
FABRICA_CI=1 cmake -P scripts/configure.cmake && cmake -P scripts/check.cmake -- tests
```

## License

MIT.
