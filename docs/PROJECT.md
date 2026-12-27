# Project record

## Objective

Provide a dependency-free PNG decoder with its own inflate, support for all standard colour types and bit depths, Adam7 interlace, and strict limits so that hostile files fail with typed errors instead of reading outside their buffers.

## Scope

- In scope: decoding PNG from memory into `Image`, raw deflate via `png::inflate`, conversion to RGBA8 via `to_rgba8`, the typed `DecodeError` codes, and the ancillary chunks tRNS (types 0, 2, 3) and gAMA. The public API is documented in [README.md](../README.md) and tested.
- Out of scope: encoding as public API, animation, colour profiles and other image formats, and anything that needs dependencies or I/O without an accepted ADR.

## Timeline

| Date | Event                                                 |
| ---- | ----------------------------------------------------- |
| 2026 | Repository created from the factory utility template. |

## Effort metrics

Measured values only; a value that has not been measured stays "pending measurement".

| Metric                  | Value               |
| ----------------------- | ------------------- |
| Tokens (input / output) | 254881 / 104913     |
| Hours (human)           | pending measurement |
| Cost (USD)              | 0.8184              |
