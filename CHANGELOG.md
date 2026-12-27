# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project
adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- Add `png::decode`, `png::inflate` and `png::to_rgba8`: a dependency-free PNG decoder with its own inflate, all colour types and bit depths, Adam7, tRNS and gAMA, CRC and Adler-32 checks, and strict limits with typed `DecodeError` codes.
- Initial project structure from the factory utility template.
