#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "trysac/png_decoder_lite/png.hpp"

// NOLINTBEGIN(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,readability-math-missing-parentheses,modernize-use-designated-initializers,readability-trailing-comma,bugprone-signed-bitwise)
namespace support {

namespace png = trysac::png_decoder_lite::png;

using Bytes = std::vector<std::uint8_t>;

inline std::uint32_t crc32(const Bytes& data) {
  std::uint32_t c = 0xFFFFFFFFU;
  for (const std::uint8_t b : data) {
    c ^= b;
    for (int k = 0; k < 8; ++k) {
      c = (c & 1U) != 0U ? (0xEDB88320U ^ (c >> 1U)) : (c >> 1U);
    }
  }
  return c ^ 0xFFFFFFFFU;
}

inline std::uint32_t adler32(const Bytes& data) {
  std::uint32_t a = 1;
  std::uint32_t b = 0;
  for (const std::uint8_t v : data) {
    a = (a + v) % 65521U;
    b = (b + a) % 65521U;
  }
  return (b << 16U) | a;
}

inline void put32(Bytes& out, std::uint32_t v) {
  for (int s = 24; s >= 0; s -= 8) {
    out.push_back(static_cast<std::uint8_t>((v >> s) & 0xFFU));
  }
}

inline void append(Bytes& out, const Bytes& more) { out.insert(out.end(), more.begin(), more.end()); }

inline Bytes bytes_of(std::string_view text) {
  Bytes out;
  for (const char c : text) {
    out.push_back(static_cast<std::uint8_t>(c));
  }
  return out;
}

inline Bytes chunk(std::string_view type, const Bytes& data) {
  Bytes body = bytes_of(type);
  append(body, data);
  Bytes out;
  put32(out, static_cast<std::uint32_t>(data.size()));
  append(out, body);
  put32(out, crc32(body));
  return out;
}

inline Bytes signature() { return Bytes{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'}; }

inline Bytes zlib_stored(const Bytes& raw, bool bad_adler = false) {
  Bytes out{0x78, 0x01};
  std::size_t pos = 0;
  do {
    const std::size_t n = std::min<std::size_t>(65535, raw.size() - pos);
    const bool final_block = pos + n >= raw.size();
    out.push_back(final_block ? 1 : 0);
    out.push_back(static_cast<std::uint8_t>(n & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((n >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>(~n & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((~n >> 8U) & 0xFFU));
    out.insert(out.end(), raw.begin() + static_cast<std::ptrdiff_t>(pos),
               raw.begin() + static_cast<std::ptrdiff_t>(pos + n));
    pos += n;
  } while (pos < raw.size());
  put32(out, adler32(raw) ^ (bad_adler ? 1U : 0U));
  return out;
}

class BitWriter {
 public:
  void bits(std::uint32_t value, int count) {
    for (int i = 0; i < count; ++i) {
      push((value >> i) & 1U);
    }
  }
  void code(std::uint32_t value, int length) {
    for (int i = length - 1; i >= 0; --i) {
      push((value >> i) & 1U);
    }
  }
  [[nodiscard]] Bytes finish() const { return bytes_; }

 private:
  void push(std::uint32_t bit) {
    if (used_ == 0) {
      bytes_.push_back(0);
    }
    bytes_.back() = static_cast<std::uint8_t>(bytes_.back() | (bit << used_));
    used_ = (used_ + 1) % 8;
  }
  Bytes bytes_;
  int used_ = 0;
};

struct Combo {
  std::uint8_t color_type;
  std::uint8_t depth;
};

inline const std::vector<Combo>& combos() {
  static const std::vector<Combo> all{{0, 1}, {0, 2}, {0, 4}, {0, 8}, {0, 16}, {2, 8}, {2, 16}, {3, 1},
                                      {3, 2}, {3, 4}, {3, 8}, {4, 8}, {4, 16}, {6, 8}, {6, 16}};
  return all;
}

inline unsigned channels_of(unsigned color_type) {
  switch (color_type) {
    case 2:
      return 3;
    case 4:
      return 2;
    case 6:
      return 4;
    default:
      return 1;
  }
}

struct Spec {
  std::uint32_t width = 1;
  std::uint32_t height = 1;
  std::uint8_t color_type = 0;
  std::uint8_t depth = 8;
  bool interlace = false;
  std::vector<std::uint16_t> samples;
};

inline void fill_samples(std::mt19937& rng, Spec& spec) {
  const std::size_t n = static_cast<std::size_t>(spec.width) * spec.height * channels_of(spec.color_type);
  std::uniform_int_distribution<unsigned> dist(0, (1U << spec.depth) - 1U);
  spec.samples.clear();
  for (std::size_t i = 0; i < n; ++i) {
    spec.samples.push_back(static_cast<std::uint16_t>(dist(rng)));
  }
}

inline Bytes expected_pixels(const Spec& spec) {
  Bytes out;
  for (const std::uint16_t v : spec.samples) {
    if (spec.depth == 16) {
      out.push_back(static_cast<std::uint8_t>(v >> 8U));
    }
    out.push_back(static_cast<std::uint8_t>(v & 0xFFU));
  }
  return out;
}

inline Bytes pack_row(const std::vector<std::uint16_t>& row, unsigned depth) {
  Bytes out;
  if (depth == 16) {
    for (const std::uint16_t v : row) {
      out.push_back(static_cast<std::uint8_t>(v >> 8U));
      out.push_back(static_cast<std::uint8_t>(v & 0xFFU));
    }
    return out;
  }
  out.assign((row.size() * depth + 7U) / 8U, 0);
  for (std::size_t i = 0; i < row.size(); ++i) {
    const std::size_t bit = i * depth;
    out[bit / 8U] = static_cast<std::uint8_t>(out[bit / 8U] | (row[i] << (8U - depth - bit % 8U)));
  }
  return out;
}

inline int paeth_predictor(int a, int b, int c) {
  const int p = a + b - c;
  const int pa = std::abs(p - a);
  const int pb = std::abs(p - b);
  const int pc = std::abs(p - c);
  if (pa <= pb && pa <= pc) {
    return a;
  }
  return pb <= pc ? b : c;
}

inline Bytes filter_rows(const std::vector<Bytes>& rows, std::size_t bpp, int mode) {
  Bytes out;
  for (std::size_t r = 0; r < rows.size(); ++r) {
    const int type = mode >= 0 ? mode : static_cast<int>(r % 5);
    out.push_back(static_cast<std::uint8_t>(type));
    for (std::size_t i = 0; i < rows[r].size(); ++i) {
      const int a = i >= bpp ? rows[r][i - bpp] : 0;
      const int b = r > 0 ? rows[r - 1][i] : 0;
      const int c = (r > 0 && i >= bpp) ? rows[r - 1][i - bpp] : 0;
      int predictor = 0;
      if (type == 1) {
        predictor = a;
      } else if (type == 2) {
        predictor = b;
      } else if (type == 3) {
        predictor = (a + b) / 2;
      } else if (type == 4) {
        predictor = paeth_predictor(a, b, c);
      }
      out.push_back(static_cast<std::uint8_t>((rows[r][i] - predictor) & 0xFF));
    }
  }
  return out;
}

struct PassGeometry {
  std::uint32_t x0;
  std::uint32_t y0;
  std::uint32_t dx;
  std::uint32_t dy;
};

inline Bytes encode_scanlines(const Spec& s, int mode) {
  const unsigned channels = channels_of(s.color_type);
  const std::size_t bpp = std::max<std::size_t>(1, channels * s.depth / 8U);
  std::vector<PassGeometry> passes{{0, 0, 1, 1}};
  if (s.interlace) {
    passes = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4}, {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};
  }
  Bytes out;
  for (const PassGeometry& p : passes) {
    const std::size_t pw = s.width > p.x0 ? (s.width - p.x0 + p.dx - 1U) / p.dx : 0U;
    const std::size_t ph = s.height > p.y0 ? (s.height - p.y0 + p.dy - 1U) / p.dy : 0U;
    if (pw == 0 || ph == 0) {
      continue;
    }
    std::vector<Bytes> rows;
    for (std::size_t r = 0; r < ph; ++r) {
      std::vector<std::uint16_t> row;
      for (std::size_t c = 0; c < pw; ++c) {
        for (std::size_t k = 0; k < channels; ++k) {
          const std::size_t y = p.y0 + r * p.dy;
          const std::size_t x = p.x0 + c * p.dx;
          row.push_back(s.samples[(y * s.width + x) * channels + k]);
        }
      }
      rows.push_back(pack_row(row, s.depth));
    }
    append(out, filter_rows(rows, bpp, mode));
  }
  return out;
}

inline Bytes ihdr_data(const Spec& s) {
  Bytes d;
  put32(d, s.width);
  put32(d, s.height);
  d.push_back(s.depth);
  d.push_back(s.color_type);
  d.push_back(0);
  d.push_back(0);
  d.push_back(s.interlace ? 1 : 0);
  return d;
}

inline std::vector<Bytes> extra_chunks(const Spec& s) {
  std::vector<Bytes> out;
  if (s.color_type == 3) {
    Bytes plte;
    for (unsigned i = 0; i < (1U << s.depth); ++i) {
      plte.push_back(static_cast<std::uint8_t>(i & 0xFFU));
      plte.push_back(static_cast<std::uint8_t>((i * 2U) & 0xFFU));
      plte.push_back(static_cast<std::uint8_t>((i * 3U) & 0xFFU));
    }
    out.push_back(chunk("PLTE", plte));
  }
  return out;
}

inline Bytes assemble(const Bytes& header, const std::vector<Bytes>& mid, const Bytes& payload, bool with_iend = true) {
  Bytes out = signature();
  append(out, chunk("IHDR", header));
  for (const Bytes& c : mid) {
    append(out, c);
  }
  append(out, chunk("IDAT", payload));
  if (with_iend) {
    append(out, chunk("IEND", Bytes{}));
  }
  return out;
}

inline Bytes png_file(const Spec& spec, const std::vector<Bytes>& mid = {}, int filter_mode = -1) {
  return assemble(ihdr_data(spec), mid, zlib_stored(encode_scanlines(spec, filter_mode)));
}

inline std::vector<std::byte> to_std(const Bytes& b) {
  std::vector<std::byte> out;
  out.reserve(b.size());
  for (const std::uint8_t v : b) {
    out.push_back(static_cast<std::byte>(v));
  }
  return out;
}

inline png::Image decode_bytes(const Bytes& b, const png::Limits& limits = png::Limits{}) {
  const std::vector<std::byte> s = to_std(b);
  return png::decode(s, limits);
}

inline png::ErrorCode error_of(const Bytes& b, const png::Limits& limits = png::Limits{}) {
  try {
    static_cast<void>(decode_bytes(b, limits));
  } catch (const png::DecodeError& e) {
    return e.code();
  }
  throw std::logic_error("expected a DecodeError");
}

inline Bytes inflate_bytes(const Bytes& in, std::size_t limit = 1U << 20U) {
  const std::vector<std::byte> s = to_std(in);
  return png::inflate(s, limit);
}

inline png::ErrorCode inflate_error(const Bytes& in, std::size_t limit = 1U << 20U) {
  try {
    static_cast<void>(inflate_bytes(in, limit));
  } catch (const png::DecodeError& e) {
    return e.code();
  }
  throw std::logic_error("expected a DecodeError");
}

}  // namespace support
// NOLINTEND(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,readability-math-missing-parentheses,modernize-use-designated-initializers,readability-trailing-comma,bugprone-signed-bitwise)
