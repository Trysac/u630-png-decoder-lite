# Testing

## Running

```sh
cmake -P scripts/check.cmake -- tests   # Catch2 tests under llvm-cov
cmake -P scripts/check.cmake            # every gate, as CI and the factory run it
```

## Test files

- `tests/png_decode_test.cpp`: colour types and bit depths, `to_rgba8` conversions, the five filters, Adam7 for 1x1 to 9x9 images, inflate (stored, fixed, dynamic and rejected streams), checksums, zlib errors, tRNS and gAMA, limits, chunk handling and structural errors.
- `tests/png_properties_test.cpp`: the `encode_decode` round-trip property test (random size, colour type, depth, filter and interlace) and the `hostile_input` test (cut at every length, changed bytes, changed header bytes).
- `tests/pngsuite_conformance_test.cpp`: the `[conformance]` test that decodes PngSuite 2017jul19 files; it skips unless `build/conformance/pngsuite` exists.
- `tests/support.hpp`: a small encoder (stored blocks, all filters, Adam7) and bit writer used by the tests.

## Policy

- Line coverage of the library (`include/` and `src/`, measured by llvm-cov) must stay at or above 80 %; the gate fails below it.
- Tests exercise the public API and assert returned values and thrown `DecodeError` codes.
- Property tests draw inputs with Catch2 generators and check round trips.
- Tests are deterministic: no network, no wall clock, no dependence on test order.

## Tiers

- Local tier: unit and property tests, plus hand-written cases that always run.
- CI tier: the `[conformance]` test, which needs the PngSuite folder downloaded by `ci/conformance-setup.sh` (verified against a pinned SHA-256). The CI job sets `FABRICA_CI=1`; the test skips cleanly when `build/conformance/pngsuite` is missing.

## Layout

Tests live in `tests/`, one `*_test.cpp` file per area, all linked into one Catch2 executable. Fixtures go in `tests/fixtures/` and are opened relative to the repository root.
