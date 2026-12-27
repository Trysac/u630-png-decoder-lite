/// @file
/// @brief Dependency-free PNG decoder with its own inflate and strict limits for hostile files.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

/// @brief The public API of this library.
namespace trysac::png_decoder_lite::png {

/// @brief Stable machine-readable reason of a DecodeError.
enum class ErrorCode : std::uint8_t {
  truncated,               ///< The input ends before the data is complete.
  bad_signature,           ///< The first bytes are not the PNG signature.
  bad_chunk,               ///< A chunk is malformed or in the wrong place.
  bad_crc,                 ///< The CRC-32 of a chunk does not match.
  bad_header,              ///< The IHDR holds an invalid or unsupported value.
  bad_checksum,            ///< The Adler-32 of the zlib stream does not match.
  bad_data,                ///< The compressed or pixel data is invalid.
  bad_distance,            ///< A deflate match points before the start of the output.
  bad_filter,              ///< A scanline uses a filter type outside 0..4.
  too_large,               ///< A size limit (pixels or output bytes) is exceeded.
  unknown_critical_chunk,  ///< A critical chunk that this decoder does not know.
};

/// @brief Returns the stable name of an error code, for example `bad_crc`.
/// @param code The code to name.
/// @return A view of a string literal.
[[nodiscard]] std::string_view to_string(ErrorCode code) noexcept;

/// @brief The only exception type thrown for invalid or hostile input.
class DecodeError : public std::runtime_error {
 public:
  /// @brief Creates the error.
  /// @param code The machine-readable reason.
  /// @param detail A short fixed description; never a copy of the input.
  DecodeError(ErrorCode code, std::string_view detail);

  /// @brief The machine-readable reason.
  /// @return The error code.
  [[nodiscard]] ErrorCode code() const noexcept;

 private:
  ErrorCode code_;
};

/// @brief Resource limits applied while decoding.
struct Limits {
  /// Largest accepted width times height, checked on the IHDR before any memory is taken.
  std::uint64_t max_pixels = 100'000'000;
};

/// @brief A decoded image.
///
/// `pixels` is row-major with `channels` samples per pixel. A sample is one byte for bit depths 1 to 8
/// (the raw value, not scaled; for palette images the palette index) and two big-endian bytes for depth 16.
struct Image {
  std::uint32_t width = 0;                                      ///< Width in pixels.
  std::uint32_t height = 0;                                     ///< Height in pixels.
  std::uint8_t channels = 0;                                    ///< Samples per pixel (1, 2, 3 or 4).
  std::uint8_t bit_depth = 0;                                   ///< Bits per sample in the file (1, 2, 4, 8 or 16).
  std::uint8_t color_type = 0;                                  ///< PNG colour type: 0, 2, 3, 4 or 6.
  std::vector<std::uint8_t> pixels;                             ///< Samples as described above.
  std::vector<std::array<std::uint8_t, 4>> palette;             ///< RGBA palette entries (colour type 3).
  std::optional<std::array<std::uint16_t, 3>> transparent_key;  ///< tRNS colour key of types 0 and 2.
  std::optional<double> gamma;                                  ///< The gAMA value divided by 100000, if present.
};

/// @brief Decodes a PNG file.
/// @param bytes The whole file.
/// @param limits Resource limits.
/// @return The decoded image.
/// @throws DecodeError for every invalid, truncated, unsupported or over-limit input.
[[nodiscard]] Image decode(std::span<const std::byte> bytes, const Limits& limits = Limits{});

/// @brief Decompresses a raw deflate stream (RFC 1951): stored, fixed and dynamic blocks.
/// @param bytes The deflate data without zlib header.
/// @param limit The largest accepted output size in bytes.
/// @return The decompressed bytes.
/// @throws DecodeError with `bad_distance`, `too_large`, `truncated` or `bad_data`.
[[nodiscard]] std::vector<std::uint8_t> inflate(std::span<const std::byte> bytes, std::size_t limit);

/// @brief Converts an image to 8-bit RGBA, four bytes per pixel.
/// @param image An image returned by decode.
/// @return Width times height times four bytes.
/// @throws DecodeError with `bad_data` when the image is internally inconsistent.
[[nodiscard]] std::vector<std::uint8_t> to_rgba8(const Image& image);

}  // namespace trysac::png_decoder_lite::png
