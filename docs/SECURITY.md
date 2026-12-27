# Security notes

## Threat model

`png-decoder-lite` is a pure library without I/O. The inputs it trusts are none: every byte passed to `png::decode` or `png::inflate` is treated as hostile.

Defended:

- **Malformed or truncated files**: the signature, chunk framing, chunk CRC-32, zlib header and Adler-32 are checked; failures throw `DecodeError` with a specific code.
- **Oversized images**: IHDR dimensions above 2^31-1 are refused, and `Limits::max_pixels` (default 100'000'000) plus a hard cap of 2^56 pixels are checked before pixel memory is allocated.
- **Decompression bombs**: inflate output is capped by the caller's limit (for `decode`, the exact raw size the header implies).
- **Out-of-range back-references**: a distance before the start of the output gives `bad_distance`; invalid Huffman codes, filter types and palette indexes are rejected.
- **Unknown critical chunks**: refused with `unknown_critical_chunk`.

Not defended:

- Memory use up to `Limits::max_pixels` times the channel and sample size is accepted by design; callers who need less must lower the limit.
- Images within the limits are decoded fully in memory; there is no streaming API.
- The CRC and Adler-32 detect accidental corruption, not deliberate forgery.
- Side channels and timing are not considered.
- Ancillary chunk contents other than tRNS and gAMA are ignored, not validated.

## Supply chain and tooling

Standard library only, no runtime dependencies. The build and CI gates use pinned tools: every vcpkg port pinned by `vcpkg.json`'s `builtin-baseline`, OSV advisories, Dependabot weekly updates, actions pinned by commit SHA, minimal workflow permissions. `gitleaks` runs in the local gates and in CI; `.env` files are git-ignored. clang-tidy and the compiler run with warnings as errors, and the factory's Semgrep rules are applied.

## Publishing

Releases are git tags; publishing to a vcpkg registry or ConanCenter needs a maintainer account and a reviewed port, which are never stored in the repository.

To report a vulnerability, see [SECURITY.md](../SECURITY.md).
