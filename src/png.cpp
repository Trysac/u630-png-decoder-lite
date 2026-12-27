#include "trysac/png_decoder_lite/png.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace trysac::png_decoder_lite::png {

std::string_view to_string(ErrorCode code) noexcept {
  switch (code) {
    case ErrorCode::truncated:
      return "truncated";
    case ErrorCode::bad_signature:
      return "bad_signature";
    case ErrorCode::bad_chunk:
      return "bad_chunk";
    case ErrorCode::bad_crc:
      return "bad_crc";
    case ErrorCode::bad_header:
      return "bad_header";
    case ErrorCode::bad_checksum:
      return "bad_checksum";
    case ErrorCode::bad_data:
      return "bad_data";
    case ErrorCode::bad_distance:
      return "bad_distance";
    case ErrorCode::bad_filter:
      return "bad_filter";
    case ErrorCode::too_large:
      return "too_large";
    case ErrorCode::unknown_critical_chunk:
      return "unknown_critical_chunk";
  }
  return "unknown";
}

DecodeError::DecodeError(ErrorCode code, std::string_view detail)
    : std::runtime_error(std::string(to_string(code)) + ": " + std::string(detail)), code_(code) {}

ErrorCode DecodeError::code() const noexcept { return code_; }

namespace {

constexpr std::size_t kMaxChunkLength = 0x7FFFFFFFU;
constexpr std::uint64_t kMaxDimension = 0x7FFFFFFFU;
constexpr std::uint64_t kHardPixelCap = std::uint64_t{1} << 56U;
constexpr std::array<std::uint8_t, 8> kSignature{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};

[[noreturn]] void fail(ErrorCode code, std::string_view detail) { throw DecodeError(code, detail); }

std::uint8_t octet(std::byte b) { return std::to_integer<std::uint8_t>(b); }

// Bounds-checked read of one input byte; a read past the end is reported as truncated input.
std::byte byte_at(std::span<const std::byte> d, std::size_t off) {
  if (off >= d.size()) {
    fail(ErrorCode::truncated, "read past the end of the input");
  }
  return d.subspan(off).front();
}

unsigned read16(std::span<const std::byte> d, std::size_t off) {
  const auto hi = static_cast<unsigned>(octet(byte_at(d, off)));
  const auto lo = static_cast<unsigned>(octet(byte_at(d, off + 1)));
  return (hi << 8U) | lo;
}

std::uint32_t read32(std::span<const std::byte> d, std::size_t off) {
  const auto b0 = static_cast<std::uint32_t>(octet(byte_at(d, off)));
  const auto b1 = static_cast<std::uint32_t>(octet(byte_at(d, off + 1)));
  const auto b2 = static_cast<std::uint32_t>(octet(byte_at(d, off + 2)));
  const auto b3 = static_cast<std::uint32_t>(octet(byte_at(d, off + 3)));
  return (b0 << 24U) | (b1 << 16U) | (b2 << 8U) | b3;
}

constexpr std::array<std::uint32_t, 256> make_crc_table() {
  std::array<std::uint32_t, 256> table{};
  for (std::uint32_t n = 0; n < 256; ++n) {
    std::uint32_t c = n;
    for (int k = 0; k < 8; ++k) {
      c = (c & 1U) != 0U ? (0xEDB88320U ^ (c >> 1U)) : (c >> 1U);
    }
    table.at(n) = c;
  }
  return table;
}

constexpr auto kCrcTable = make_crc_table();

std::uint32_t crc32(std::span<const std::byte> data) {
  std::uint32_t c = 0xFFFFFFFFU;
  for (const std::byte b : data) {
    c = kCrcTable.at((c ^ octet(b)) & 0xFFU) ^ (c >> 8U);
  }
  return c ^ 0xFFFFFFFFU;
}

std::uint32_t adler32(const std::vector<std::uint8_t>& data) {
  std::uint32_t a = 1;
  std::uint32_t b = 0;
  for (const std::uint8_t v : data) {
    a = (a + v) % 65521U;
    b = (b + a) % 65521U;
  }
  return (b << 16U) | a;
}

// ---------------------------------------------------------------- inflate

constexpr std::array<std::uint16_t, 29> kLenBase{
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258,
};
constexpr std::array<std::uint8_t, 29> kLenExtra{
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
};
constexpr std::array<std::uint16_t, 30> kDistBase{
    1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
    193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577,
};
constexpr std::array<std::uint8_t, 30> kDistExtra{
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
};
constexpr std::array<std::uint8_t, 19> kClOrder{16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

class BitReader {
 public:
  explicit BitReader(std::span<const std::byte> data) : data_(data) {}

  std::uint32_t bits(unsigned n) {
    while (count_ < n) {
      const auto next = static_cast<std::uint32_t>(octet(byte_at(data_, pos_)));
      buffer_ |= next << count_;
      ++pos_;
      count_ += 8;
    }
    const std::uint32_t value = buffer_ & ((1U << n) - 1U);
    buffer_ >>= n;
    count_ -= n;
    return value;
  }

  void align() {
    buffer_ = 0;
    count_ = 0;
  }

  unsigned byte() {
    const unsigned v = octet(byte_at(data_, pos_));
    ++pos_;
    return v;
  }

  [[nodiscard]] std::size_t position() const { return pos_; }

 private:
  std::span<const std::byte> data_;
  std::size_t pos_ = 0;
  std::uint32_t buffer_ = 0;
  unsigned count_ = 0;
};

struct Huffman {
  std::array<std::uint16_t, 16> count{};
  std::array<std::uint16_t, 288> symbol{};
};

struct Tables {
  Huffman literal;
  Huffman distance;
};

struct Output {
  std::vector<std::uint8_t> data;
  std::size_t limit = 0;
};

struct Inflated {
  std::vector<std::uint8_t> data;
  std::size_t consumed = 0;
};

Huffman build(std::span<const std::uint8_t> lengths) {
  Huffman h;
  for (const std::uint8_t len : lengths) {
    ++h.count.at(len);
  }
  int left = 1;
  unsigned used = 0;
  for (std::size_t len = 1; len < 16; ++len) {
    left = (left * 2) - static_cast<int>(h.count.at(len));
    if (left < 0) {
      fail(ErrorCode::bad_data, "over-subscribed Huffman code");
    }
    used += h.count.at(len);
  }
  if (left > 0 && used > 1) {
    fail(ErrorCode::bad_data, "incomplete Huffman code");
  }
  std::array<std::uint16_t, 16> offsets{};
  for (std::size_t len = 1; len < 15; ++len) {
    offsets.at(len + 1) = static_cast<std::uint16_t>(offsets.at(len) + h.count.at(len));
  }
  for (std::size_t s = 0; s < lengths.size(); ++s) {
    const std::uint8_t len = lengths.subspan(s).front();
    if (len != 0) {
      h.symbol.at(offsets.at(len)) = static_cast<std::uint16_t>(s);
      ++offsets.at(len);
    }
  }
  return h;
}

int decode_symbol(BitReader& br, const Huffman& h) {
  int code = 0;
  int first = 0;
  int index = 0;
  for (std::size_t len = 1; len < 16; ++len) {
    code += static_cast<int>(br.bits(1));
    const int count = h.count.at(len);
    if (code - count < first) {
      const int position = index + (code - first);
      return h.symbol.at(static_cast<std::size_t>(position));
    }
    index += count;
    first += count;
    first *= 2;
    code *= 2;
  }
  fail(ErrorCode::bad_data, "invalid Huffman code");
}

std::uint8_t fixed_literal_length(std::size_t i) {
  if (i < 144) {
    return 8;
  }
  if (i < 256) {
    return 9;
  }
  if (i < 280) {
    return 7;
  }
  return 8;
}

const Tables& fixed_tables() {
  static const Tables tables = [] {
    std::array<std::uint8_t, 288> lit{};
    for (std::size_t i = 0; i < lit.size(); ++i) {
      lit.at(i) = fixed_literal_length(i);
    }
    std::array<std::uint8_t, 32> dist{};
    dist.fill(5);
    return Tables{
        .literal = build(lit),
        .distance = build(dist),
    };
  }();
  return tables;
}

unsigned read_u16_bytes(BitReader& br) {
  const unsigned lo = br.byte();
  const unsigned hi = br.byte();
  return lo | (hi << 8U);
}

void inflate_stored(BitReader& br, Output& out) {
  br.align();
  const unsigned len = read_u16_bytes(br);
  const unsigned nlen = read_u16_bytes(br);
  if ((len ^ nlen) != 0xFFFFU) {
    fail(ErrorCode::bad_data, "stored block length mismatch");
  }
  if (len > out.limit - out.data.size()) {
    fail(ErrorCode::too_large, "inflate output limit exceeded");
  }
  for (unsigned i = 0; i < len; ++i) {
    out.data.push_back(static_cast<std::uint8_t>(br.byte()));
  }
}

void inflate_codes(BitReader& br, Output& out, const Tables& tables) {
  for (;;) {
    int sym = decode_symbol(br, tables.literal);
    if (sym < 256) {
      if (out.data.size() >= out.limit) {
        fail(ErrorCode::too_large, "inflate output limit exceeded");
      }
      out.data.push_back(static_cast<std::uint8_t>(sym));
      continue;
    }
    if (sym == 256) {
      return;
    }
    sym -= 257;
    if (sym >= 29) {
      fail(ErrorCode::bad_data, "invalid length symbol");
    }
    const auto s = static_cast<std::size_t>(sym);
    const std::size_t length = kLenBase.at(s) + br.bits(kLenExtra.at(s));
    const int dsym = decode_symbol(br, tables.distance);
    if (dsym >= 30) {
      fail(ErrorCode::bad_data, "invalid distance symbol");
    }
    const auto d = static_cast<std::size_t>(dsym);
    const std::size_t distance = kDistBase.at(d) + br.bits(kDistExtra.at(d));
    if (distance > out.data.size()) {
      fail(ErrorCode::bad_distance, "distance points before the start of the output");
    }
    if (length > out.limit - out.data.size()) {
      fail(ErrorCode::too_large, "inflate output limit exceeded");
    }
    const std::size_t from = out.data.size() - distance;
    for (std::size_t i = 0; i < length; ++i) {
      const std::uint8_t v = out.data.at(from + i);
      out.data.push_back(v);
    }
  }
}

Tables read_dynamic_tables(BitReader& br) {
  const std::size_t nlen = br.bits(5) + 257U;
  const std::size_t ndist = br.bits(5) + 1U;
  const std::size_t ncode = br.bits(4) + 4U;
  if (nlen > 286 || ndist > 30) {
    fail(ErrorCode::bad_data, "too many length or distance codes");
  }
  std::array<std::uint8_t, 19> cl{};
  for (std::size_t i = 0; i < ncode; ++i) {
    cl.at(kClOrder.at(i)) = static_cast<std::uint8_t>(br.bits(3));
  }
  const Huffman clh = build(cl);
  std::array<std::uint8_t, 320> lengths{};
  const std::size_t total = nlen + ndist;
  std::size_t idx = 0;
  while (idx < total) {
    const int sym = decode_symbol(br, clh);
    if (sym < 16) {
      lengths.at(idx) = static_cast<std::uint8_t>(sym);
      ++idx;
      continue;
    }
    std::uint8_t value = 0;
    std::size_t repeat = 0;
    if (sym == 16) {
      if (idx == 0) {
        fail(ErrorCode::bad_data, "repeat with no previous length");
      }
      value = lengths.at(idx - 1);
      repeat = 3U + br.bits(2);
    } else if (sym == 17) {
      repeat = 3U + br.bits(3);
    } else {
      repeat = 11U + br.bits(7);
    }
    if (repeat > total - idx) {
      fail(ErrorCode::bad_data, "code length repeat overflows");
    }
    for (std::size_t r = 0; r < repeat; ++r) {
      lengths.at(idx) = value;
      ++idx;
    }
  }
  if (lengths.at(256) == 0) {
    fail(ErrorCode::bad_data, "no end-of-block code");
  }
  const std::span<const std::uint8_t> all(lengths);
  return Tables{
      .literal = build(all.first(nlen)),
      .distance = build(all.subspan(nlen, ndist)),
  };
}

Inflated run_inflate(std::span<const std::byte> data, std::size_t limit) {
  BitReader br(data);
  Output out;
  out.limit = limit;
  bool last = false;
  while (!last) {
    last = br.bits(1) == 1U;
    switch (br.bits(2)) {
      case 0:
        inflate_stored(br, out);
        break;
      case 1:
        inflate_codes(br, out, fixed_tables());
        break;
      case 2:
        inflate_codes(br, out, read_dynamic_tables(br));
        break;
      default:
        fail(ErrorCode::bad_data, "invalid block type");
    }
  }
  return Inflated{
      .data = std::move(out.data),
      .consumed = br.position(),
  };
}

std::vector<std::uint8_t> inflate_zlib(const std::vector<std::byte>& z, std::size_t expected) {
  if (z.size() < 6) {
    fail(ErrorCode::truncated, "zlib stream too short");
  }
  const std::span<const std::byte> zs(z);
  const auto cmf = static_cast<unsigned>(octet(byte_at(zs, 0)));
  const auto flg = static_cast<unsigned>(octet(byte_at(zs, 1)));
  if ((cmf & 0x0FU) != 8U || (cmf >> 4U) > 7U || (((cmf << 8U) | flg) % 31U) != 0U || (flg & 0x20U) != 0U) {
    fail(ErrorCode::bad_data, "invalid zlib header");
  }
  Inflated r = run_inflate(zs.subspan(2), expected);
  const std::size_t at = 2 + r.consumed;
  if (z.size() - at < 4) {
    fail(ErrorCode::truncated, "missing Adler-32");
  }
  if (adler32(r.data) != read32(zs, at)) {
    fail(ErrorCode::bad_checksum, "Adler-32 mismatch");
  }
  if (r.data.size() != expected) {
    fail(ErrorCode::bad_data, "decoded size does not match the header");
  }
  return std::move(r.data);
}

// ---------------------------------------------------------------- PNG

struct Header {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint8_t depth = 0;
  std::uint8_t color_type = 0;
  bool interlaced = false;
  unsigned channels = 0;
};

struct Pass {
  std::uint32_t x0;
  std::uint32_t y0;
  std::uint32_t dx;
  std::uint32_t dy;
};

constexpr std::array<Pass, 7> kAdam7{
    {
        {.x0 = 0, .y0 = 0, .dx = 8, .dy = 8},
        {.x0 = 4, .y0 = 0, .dx = 8, .dy = 8},
        {.x0 = 0, .y0 = 4, .dx = 4, .dy = 8},
        {.x0 = 2, .y0 = 0, .dx = 4, .dy = 4},
        {.x0 = 0, .y0 = 2, .dx = 2, .dy = 4},
        {.x0 = 1, .y0 = 0, .dx = 2, .dy = 2},
        {.x0 = 0, .y0 = 1, .dx = 1, .dy = 2},
    },
};
constexpr std::array<Pass, 1> kSingle{
    {
        {.x0 = 0, .y0 = 0, .dx = 1, .dy = 1},
    },
};

unsigned channels_for(unsigned color_type) {
  switch (color_type) {
    case 0:
    case 3:
      return 1;
    case 2:
      return 3;
    case 4:
      return 2;
    case 6:
      return 4;
    default:
      return 0;
  }
}

bool one_of(unsigned v, std::initializer_list<unsigned> list) { return std::ranges::find(list, v) != list.end(); }

bool depth_allowed(unsigned color_type, unsigned depth) {
  switch (color_type) {
    case 0:
      return one_of(depth, {1, 2, 4, 8, 16});
    case 3:
      return one_of(depth, {1, 2, 4, 8});
    default:
      return one_of(depth, {8, 16});
  }
}

std::span<const Pass> passes_of(const Header& h) {
  return h.interlaced ? std::span<const Pass>(kAdam7) : std::span<const Pass>(kSingle);
}

std::size_t pass_width(const Header& h, const Pass& p) {
  return h.width > p.x0 ? static_cast<std::size_t>((h.width - p.x0 + p.dx - 1U) / p.dx) : 0U;
}

std::size_t pass_height(const Header& h, const Pass& p) {
  return h.height > p.y0 ? static_cast<std::size_t>((h.height - p.y0 + p.dy - 1U) / p.dy) : 0U;
}

std::size_t row_bytes(std::size_t pass_w, const Header& h) { return (((pass_w * h.channels) * h.depth) + 7U) / 8U; }

std::uint64_t expected_raw_size(const Header& h) {
  std::uint64_t total = 0;
  for (const Pass& p : passes_of(h)) {
    const std::size_t pw = pass_width(h, p);
    const std::size_t ph = pass_height(h, p);
    if (pw != 0 && ph != 0) {
      total += static_cast<std::uint64_t>(ph) * (1U + row_bytes(pw, h));
    }
  }
  return total;
}

Header parse_header(std::span<const std::byte> d, const Limits& limits) {
  Header h;
  h.width = read32(d, 0);
  h.height = read32(d, 4);
  h.depth = octet(byte_at(d, 8));
  h.color_type = octet(byte_at(d, 9));
  if (octet(byte_at(d, 10)) != 0 || octet(byte_at(d, 11)) != 0 || octet(byte_at(d, 12)) > 1) {
    fail(ErrorCode::bad_header, "unsupported compression, filter or interlace method");
  }
  h.interlaced = octet(byte_at(d, 12)) == 1;
  h.channels = channels_for(h.color_type);
  if (h.channels == 0 || !depth_allowed(h.color_type, h.depth)) {
    fail(ErrorCode::bad_header, "invalid colour type or bit depth");
  }
  if (h.width == 0 || h.height == 0) {
    fail(ErrorCode::bad_header, "zero dimension");
  }
  const std::uint64_t pixels = static_cast<std::uint64_t>(h.width) * h.height;
  if (pixels > limits.max_pixels || pixels > kHardPixelCap) {
    fail(ErrorCode::too_large, "image exceeds the pixel limit");
  }
  if (h.width > kMaxDimension || h.height > kMaxDimension) {
    fail(ErrorCode::bad_header, "dimension above 2^31-1");
  }
  return h;
}

unsigned mask_sample(unsigned v, const Header& h) { return h.depth >= 16 ? v : (v & ((1U << h.depth) - 1U)); }

struct Parsed {
  Header header;
  Image image;
  std::vector<std::byte> idat;
};

struct State {
  bool ihdr = false;
  bool plte = false;
  bool trns = false;
  bool idat = false;
  bool idat_done = false;
  bool iend = false;
};

struct Chunk {
  std::string type;
  std::span<const std::byte> data;
};

void on_ihdr(Parsed& p, State& s, std::span<const std::byte> data, const Limits& limits) {
  if (s.ihdr || data.size() != 13) {
    fail(ErrorCode::bad_chunk, "malformed IHDR");
  }
  p.header = parse_header(data, limits);
  s.ihdr = true;
}

void on_plte(Parsed& p, State& s, std::span<const std::byte> data) {
  const unsigned ct = p.header.color_type;
  if (s.plte || s.idat || ct == 0 || ct == 4) {
    fail(ErrorCode::bad_chunk, "unexpected PLTE");
  }
  if (data.empty() || data.size() % 3 != 0 || data.size() / 3 > 256) {
    fail(ErrorCode::bad_chunk, "bad PLTE size");
  }
  for (std::size_t i = 0; i < data.size(); i += 3) {
    p.image.palette.push_back(std::array<std::uint8_t, 4>{
        octet(byte_at(data, i)),
        octet(byte_at(data, i + 1)),
        octet(byte_at(data, i + 2)),
        255,
    });
  }
  s.plte = true;
}

void on_trns(Parsed& p, State& s, std::span<const std::byte> data) {
  if (s.trns || s.idat) {
    fail(ErrorCode::bad_chunk, "unexpected tRNS");
  }
  const Header& h = p.header;
  const std::size_t n = data.size();
  if (h.color_type == 0 && n == 2) {
    p.image.transparent_key =
        std::array<std::uint16_t, 3>{static_cast<std::uint16_t>(mask_sample(read16(data, 0), h)), 0, 0};
  } else if (h.color_type == 2 && n == 6) {
    p.image.transparent_key = std::array<std::uint16_t, 3>{
        static_cast<std::uint16_t>(mask_sample(read16(data, 0), h)),
        static_cast<std::uint16_t>(mask_sample(read16(data, 2), h)),
        static_cast<std::uint16_t>(mask_sample(read16(data, 4), h)),
    };
  } else if (h.color_type == 3 && s.plte && n <= p.image.palette.size()) {
    for (std::size_t i = 0; i < n; ++i) {
      p.image.palette.at(i).at(3) = octet(byte_at(data, i));
    }
  } else {
    fail(ErrorCode::bad_chunk, "bad tRNS");
  }
  s.trns = true;
}

void on_gama(Parsed& p, std::span<const std::byte> data) {
  if (data.size() != 4) {
    fail(ErrorCode::bad_chunk, "bad gAMA size");
  }
  p.image.gamma = static_cast<double>(read32(data, 0)) / 100000.0;
}

void on_idat(Parsed& p, State& s, std::span<const std::byte> data) {
  if (s.idat_done) {
    fail(ErrorCode::bad_chunk, "IDAT chunks are not contiguous");
  }
  if (!s.idat && p.header.color_type == 3 && !s.plte) {
    fail(ErrorCode::bad_chunk, "palette image without PLTE");
  }
  s.idat = true;
  p.idat.insert(p.idat.end(), data.begin(), data.end());
}

void on_iend(State& s, std::span<const std::byte> data) {
  if (!data.empty() || !s.idat) {
    fail(ErrorCode::bad_chunk, "bad IEND");
  }
  s.iend = true;
}

void dispatch(Parsed& p, State& s, const Chunk& chunk, const Limits& limits) {
  if (!s.ihdr && chunk.type != "IHDR") {
    fail(ErrorCode::bad_chunk, "IHDR must be the first chunk");
  }
  if (s.idat && chunk.type != "IDAT") {
    s.idat_done = true;
  }
  if (chunk.type == "IHDR") {
    on_ihdr(p, s, chunk.data, limits);
  } else if (chunk.type == "PLTE") {
    on_plte(p, s, chunk.data);
  } else if (chunk.type == "tRNS") {
    on_trns(p, s, chunk.data);
  } else if (chunk.type == "gAMA") {
    on_gama(p, chunk.data);
  } else if (chunk.type == "IDAT") {
    on_idat(p, s, chunk.data);
  } else if (chunk.type == "IEND") {
    on_iend(s, chunk.data);
  } else if (chunk.type.front() >= 'A' && chunk.type.front() <= 'Z') {
    fail(ErrorCode::unknown_critical_chunk, "unknown critical chunk");
  }
}

std::string read_type(std::span<const std::byte> bytes) {
  std::string type;
  for (const std::byte b : bytes) {
    const auto c = static_cast<char>(octet(b));
    if ((c < 'A' || c > 'Z') && (c < 'a' || c > 'z')) {
      fail(ErrorCode::bad_chunk, "invalid chunk type");
    }
    type.push_back(c);
  }
  return type;
}

Parsed read_chunks(std::span<const std::byte> bytes, const Limits& limits) {
  const std::size_t prefix = std::min(bytes.size(), kSignature.size());
  for (std::size_t i = 0; i < prefix; ++i) {
    if (octet(byte_at(bytes, i)) != kSignature.at(i)) {
      fail(ErrorCode::bad_signature, "not a PNG signature");
    }
  }
  if (bytes.size() < kSignature.size()) {
    fail(ErrorCode::truncated, "input shorter than the PNG signature");
  }
  Parsed parsed;
  State state;
  std::size_t pos = kSignature.size();
  while (!state.iend) {
    const std::size_t remaining = bytes.size() - pos;
    if (remaining < 12) {
      fail(ErrorCode::truncated, "input ends before IEND");
    }
    const std::size_t length = read32(bytes, pos);
    if (length > kMaxChunkLength) {
      fail(ErrorCode::bad_chunk, "chunk length above 2^31-1");
    }
    if (length > remaining - 12) {
      fail(ErrorCode::truncated, "chunk data cut short");
    }
    if (crc32(bytes.subspan(pos + 4, length + 4)) != read32(bytes, pos + 8 + length)) {
      fail(ErrorCode::bad_crc, "chunk CRC mismatch");
    }
    const Chunk chunk{
        .type = read_type(bytes.subspan(pos + 4, 4)),
        .data = bytes.subspan(pos + 8, length),
    };
    dispatch(parsed, state, chunk, limits);
    pos += length + 12;
  }
  return parsed;
}

struct Rows {
  std::size_t offset;
  std::size_t count;
  std::size_t row_bytes;
  std::size_t bpp;
};

struct Neighbours {
  int a;
  int b;
  int c;
};

int paeth(const Neighbours& n) {
  const int p = n.a + n.b - n.c;
  const int pa = p > n.a ? p - n.a : n.a - p;
  const int pb = p > n.b ? p - n.b : n.b - p;
  const int pc = p > n.c ? p - n.c : n.c - p;
  if (pa <= pb && pa <= pc) {
    return n.a;
  }
  return pb <= pc ? n.b : n.c;
}

void unfilter(std::vector<std::uint8_t>& raw, const Rows& rows) {
  const std::size_t stride = rows.row_bytes + 1;
  for (std::size_t r = 0; r < rows.count; ++r) {
    const std::size_t base = rows.offset + (r * stride);
    const unsigned type = raw.at(base);
    if (type > 4) {
      fail(ErrorCode::bad_filter, "unknown filter type");
    }
    if (type == 0) {
      continue;
    }
    const std::size_t cur = base + 1;
    for (std::size_t i = 0; i < rows.row_bytes; ++i) {
      const bool has_left = i >= rows.bpp;
      const bool has_up = r > 0;
      const int a = has_left ? raw.at(cur + i - rows.bpp) : 0;
      const int b = has_up ? raw.at(cur + i - stride) : 0;
      const int c = (has_left && has_up) ? raw.at(cur + i - stride - rows.bpp) : 0;
      int predictor = a;
      if (type == 2) {
        predictor = b;
      } else if (type == 3) {
        predictor = (a + b) / 2;
      } else if (type == 4) {
        predictor = paeth(Neighbours{.a = a, .b = b, .c = c});
      }
      raw.at(cur + i) = static_cast<std::uint8_t>((raw.at(cur + i) + predictor) % 256);
    }
  }
}

struct Layout {
  Pass pass;
  std::size_t offset;
  std::size_t width;
  std::size_t height;
  std::size_t row_bytes;
};

void scatter(const Header& h, const Layout& l, const std::vector<std::uint8_t>& raw, Image& image) {
  const unsigned mask = (1U << h.depth) - 1U;
  for (std::size_t r = 0; r < l.height; ++r) {
    const std::size_t row = l.offset + (r * (l.row_bytes + 1)) + 1;
    const std::size_t y = l.pass.y0 + (r * l.pass.dy);
    for (std::size_t c = 0; c < l.width; ++c) {
      const std::size_t x = l.pass.x0 + (c * l.pass.dx);
      for (std::size_t k = 0; k < h.channels; ++k) {
        const std::size_t index = (c * h.channels) + k;
        unsigned value = 0;
        if (h.depth == 16) {
          const auto hi = static_cast<unsigned>(raw.at(row + (2 * index)));
          const auto lo = static_cast<unsigned>(raw.at(row + (2 * index) + 1));
          value = (hi << 8U) | lo;
        } else {
          const std::size_t bit = index * h.depth;
          const auto shift = static_cast<unsigned>(8U - h.depth - (bit % 8U));
          value = (static_cast<unsigned>(raw.at(row + (bit / 8U))) >> shift) & mask;
        }
        if (h.color_type == 3 && value >= image.palette.size()) {
          fail(ErrorCode::bad_data, "palette index out of range");
        }
        const std::size_t target = (((y * h.width) + x) * h.channels) + k;
        if (h.depth == 16) {
          image.pixels.at(2 * target) = static_cast<std::uint8_t>(value >> 8U);
          image.pixels.at((2 * target) + 1) = static_cast<std::uint8_t>(value & 0xFFU);
        } else {
          image.pixels.at(target) = static_cast<std::uint8_t>(value);
        }
      }
    }
  }
}

void reconstruct(const Header& h, std::vector<std::uint8_t>& raw, Image& image) {
  const std::size_t bytes_per_sample = h.depth == 16 ? 2 : 1;
  image.pixels.assign(std::size_t{h.width} * h.height * h.channels * bytes_per_sample, 0);
  const std::size_t bpp = std::max<std::size_t>(1, (h.channels * h.depth) / 8U);
  std::size_t offset = 0;
  for (const Pass& pass : passes_of(h)) {
    const std::size_t pw = pass_width(h, pass);
    const std::size_t ph = pass_height(h, pass);
    if (pw == 0 || ph == 0) {
      continue;
    }
    const std::size_t rb = row_bytes(pw, h);
    unfilter(raw, Rows{
                      .offset = offset,
                      .count = ph,
                      .row_bytes = rb,
                      .bpp = bpp,
                  });
    scatter(h,
            Layout{
                .pass = pass,
                .offset = offset,
                .width = pw,
                .height = ph,
                .row_bytes = rb,
            },
            raw, image);
    offset += ph * (rb + 1);
  }
}

unsigned sample_at(const Image& im, std::size_t idx) {
  if (im.bit_depth == 16) {
    const auto hi = static_cast<unsigned>(im.pixels.at(2 * idx));
    const auto lo = static_cast<unsigned>(im.pixels.at((2 * idx) + 1));
    return (hi << 8U) | lo;
  }
  return im.pixels.at(idx);
}

std::uint8_t scale8(const Image& im, unsigned v) {
  if (im.bit_depth == 16) {
    return static_cast<std::uint8_t>(v >> 8U);
  }
  if (im.bit_depth == 8) {
    return static_cast<std::uint8_t>(v);
  }
  return static_cast<std::uint8_t>((v * 255U) / ((1U << im.bit_depth) - 1U));
}

bool key_matches(const Image& im, std::size_t pixel) {
  if (!im.transparent_key.has_value()) {
    return false;
  }
  const auto& key = *im.transparent_key;
  if (im.color_type == 0) {
    return sample_at(im, pixel) == key.at(0);
  }
  return sample_at(im, 3 * pixel) == key.at(0) && sample_at(im, (3 * pixel) + 1) == key.at(1) &&
         sample_at(im, (3 * pixel) + 2) == key.at(2);
}

}  // namespace

Image decode(std::span<const std::byte> bytes, const Limits& limits) {
  Parsed parsed = read_chunks(bytes, limits);
  const Header& h = parsed.header;
  const std::uint64_t expected = expected_raw_size(h);
  std::vector<std::uint8_t> raw = inflate_zlib(parsed.idat, static_cast<std::size_t>(expected));
  Image image = std::move(parsed.image);
  image.width = h.width;
  image.height = h.height;
  image.channels = static_cast<std::uint8_t>(h.channels);
  image.bit_depth = h.depth;
  image.color_type = h.color_type;
  reconstruct(h, raw, image);
  return image;
}

std::vector<std::uint8_t> inflate(std::span<const std::byte> bytes, std::size_t limit) {
  return run_inflate(bytes, limit).data;
}

std::vector<std::uint8_t> to_rgba8(const Image& image) {
  const unsigned channels = channels_for(image.color_type);
  const std::size_t pixels = std::size_t{image.width} * image.height;
  const std::size_t per_sample = image.bit_depth == 16 ? 2 : 1;
  if (channels == 0 || channels != image.channels || !depth_allowed(image.color_type, image.bit_depth) ||
      image.pixels.size() != (pixels * channels * per_sample)) {
    fail(ErrorCode::bad_data, "inconsistent image");
  }
  std::vector<std::uint8_t> out;
  out.reserve(pixels * 4);
  for (std::size_t i = 0; i < pixels; ++i) {
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    std::uint8_t alpha = 255;
    switch (image.color_type) {
      case 0:
        red = green = blue = scale8(image, sample_at(image, i));
        alpha = key_matches(image, i) ? 0 : 255;
        break;
      case 2:
        red = scale8(image, sample_at(image, 3 * i));
        green = scale8(image, sample_at(image, (3 * i) + 1));
        blue = scale8(image, sample_at(image, (3 * i) + 2));
        alpha = key_matches(image, i) ? 0 : 255;
        break;
      case 3: {
        const unsigned index = sample_at(image, i);
        if (index >= image.palette.size()) {
          fail(ErrorCode::bad_data, "palette index out of range");
        }
        const auto& entry = image.palette.at(index);
        red = entry.at(0);
        green = entry.at(1);
        blue = entry.at(2);
        alpha = entry.at(3);
        break;
      }
      case 4:
        red = green = blue = scale8(image, sample_at(image, 2 * i));
        alpha = scale8(image, sample_at(image, (2 * i) + 1));
        break;
      default:
        red = scale8(image, sample_at(image, 4 * i));
        green = scale8(image, sample_at(image, (4 * i) + 1));
        blue = scale8(image, sample_at(image, (4 * i) + 2));
        alpha = scale8(image, sample_at(image, (4 * i) + 3));
        break;
    }
    out.push_back(red);
    out.push_back(green);
    out.push_back(blue);
    out.push_back(alpha);
  }
  return out;
}

}  // namespace trysac::png_decoder_lite::png
