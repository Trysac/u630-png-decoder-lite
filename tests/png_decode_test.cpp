#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "support.hpp"

namespace png = trysac::png_decoder_lite::png;
using png::ErrorCode;
// NOLINTBEGIN(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp,modernize-use-designated-initializers,misc-const-correctness,bugprone-unchecked-optional-access,bugprone-implicit-widening-of-multiplication-result)
using support::Bytes;

namespace {

support::Spec gray8(std::uint32_t width, std::uint32_t height, std::vector<std::uint16_t> samples) {
  support::Spec spec;
  spec.width = width;
  spec.height = height;
  spec.samples = std::move(samples);
  return spec;
}

Bytes dynamic_abba() {
  support::BitWriter w;
  w.bits(1, 1);
  w.bits(2, 2);
  w.bits(0, 5);
  w.bits(1, 5);
  w.bits(14, 4);
  const std::array<std::uint32_t, 18> cl{0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 1};
  for (const std::uint32_t v : cl) {
    w.bits(v, 3);
  }
  w.code(3, 2);
  w.bits(86, 7);
  w.code(0, 1);
  w.code(2, 2);
  w.code(3, 2);
  w.bits(127, 7);
  w.code(3, 2);
  w.bits(8, 7);
  w.code(2, 2);
  w.code(0, 1);
  w.code(0, 1);
  w.code(0, 1);
  w.code(2, 2);
  w.code(2, 2);
  w.code(0, 1);
  w.code(3, 2);
  return w.finish();
}

Bytes fixed_aaaa() {
  support::BitWriter w;
  w.bits(1, 1);
  w.bits(1, 2);
  w.code(0x30 + 97, 8);
  w.code(1, 7);
  w.code(0, 5);
  w.code(0, 7);
  return w.finish();
}

}  // namespace

TEST_CASE("every colour type and bit depth is decoded", "[decode]") {
  std::mt19937 rng(7);
  for (const auto& combo : support::combos()) {
    INFO("colour type " << int{combo.color_type} << " depth " << int{combo.depth});
    support::Spec spec;
    spec.width = 5;
    spec.height = 3;
    spec.color_type = combo.color_type;
    spec.depth = combo.depth;
    support::fill_samples(rng, spec);
    const auto image = support::decode_bytes(support::png_file(spec, support::extra_chunks(spec)));
    CHECK(image.width == 5);
    CHECK(image.height == 3);
    CHECK(image.channels == support::channels_of(combo.color_type));
    CHECK(image.bit_depth == combo.depth);
    CHECK(image.color_type == combo.color_type);
    CHECK(image.pixels == support::expected_pixels(spec));
    CHECK(png::to_rgba8(image).size() == 5U * 3U * 4U);
  }
}

TEST_CASE("to_rgba8 converts every colour type", "[rgba]") {
  SECTION("rgba 8") {
    support::Spec spec;
    spec.color_type = 6;
    spec.samples = {10, 20, 30, 40};
    const Bytes want{10, 20, 30, 40};
    CHECK(png::to_rgba8(support::decode_bytes(support::png_file(spec))) == want);
  }
  SECTION("gray 1 bit scales to 0 and 255") {
    support::Spec spec;
    spec.width = 2;
    spec.depth = 1;
    spec.samples = {0, 1};
    const Bytes want{0, 0, 0, 255, 255, 255, 255, 255};
    CHECK(png::to_rgba8(support::decode_bytes(support::png_file(spec))) == want);
  }
  SECTION("gray 2 bit scales") {
    support::Spec spec;
    spec.depth = 2;
    spec.samples = {2};
    const Bytes want{170, 170, 170, 255};
    CHECK(png::to_rgba8(support::decode_bytes(support::png_file(spec))) == want);
  }
  SECTION("gray alpha 16 keeps the high bytes") {
    support::Spec spec;
    spec.color_type = 4;
    spec.depth = 16;
    spec.samples = {0x1234, 0xABCD};
    const Bytes want{0x12, 0x12, 0x12, 0xAB};
    CHECK(png::to_rgba8(support::decode_bytes(support::png_file(spec))) == want);
  }
  SECTION("rgb 16") {
    support::Spec spec;
    spec.color_type = 2;
    spec.depth = 16;
    spec.samples = {0x0100, 0x0200, 0x0300};
    const Bytes want{1, 2, 3, 255};
    CHECK(png::to_rgba8(support::decode_bytes(support::png_file(spec))) == want);
  }
  SECTION("palette") {
    support::Spec spec;
    spec.color_type = 3;
    spec.depth = 2;
    spec.samples = {3};
    const Bytes want{3, 6, 9, 255};
    CHECK(png::to_rgba8(support::decode_bytes(support::png_file(spec, support::extra_chunks(spec)))) == want);
  }
  SECTION("inconsistent images are refused") {
    png::Image bad;
    bad.width = 2;
    bad.height = 2;
    bad.channels = 4;
    bad.bit_depth = 8;
    bad.color_type = 6;
    CHECK_THROWS_AS(static_cast<void>(png::to_rgba8(bad)), png::DecodeError);
    png::Image indexed;
    indexed.width = 1;
    indexed.height = 1;
    indexed.channels = 1;
    indexed.bit_depth = 8;
    indexed.color_type = 3;
    indexed.pixels = {5};
    CHECK_THROWS_AS(static_cast<void>(png::to_rgba8(indexed)), png::DecodeError);
  }
}

TEST_CASE("all five filters are decoded", "[filters]") {
  std::mt19937 rng(3);
  for (int mode = -1; mode <= 4; ++mode) {
    for (const support::Combo combo :
         {support::Combo{2, 8}, support::Combo{0, 1}, support::Combo{6, 16}, support::Combo{4, 8}}) {
      support::Spec spec;
      spec.width = 7;
      spec.height = 6;
      spec.color_type = combo.color_type;
      spec.depth = combo.depth;
      support::fill_samples(rng, spec);
      const auto image = support::decode_bytes(support::png_file(spec, {}, mode));
      INFO("filter mode " << mode);
      CHECK(image.pixels == support::expected_pixels(spec));
    }
  }
}

TEST_CASE("the seven Adam7 passes are decoded for 1x1 to 9x9", "[interlace]") {
  std::mt19937 rng(11);
  for (std::uint32_t w = 1; w <= 9; ++w) {
    for (std::uint32_t h = 1; h <= 9; ++h) {
      for (const support::Combo combo : {support::Combo{2, 8}, support::Combo{0, 4}, support::Combo{4, 16}}) {
        support::Spec spec;
        spec.width = w;
        spec.height = h;
        spec.color_type = combo.color_type;
        spec.depth = combo.depth;
        spec.interlace = true;
        support::fill_samples(rng, spec);
        const auto image = support::decode_bytes(support::png_file(spec));
        INFO(w << "x" << h);
        CHECK(image.pixels == support::expected_pixels(spec));
      }
    }
  }
}

TEST_CASE("inflate decodes stored, fixed and dynamic blocks", "[inflate]") {
  SECTION("stored") {
    const Bytes in{0x01, 0x03, 0x00, 0xFC, 0xFF, 'a', 'b', 'c'};
    CHECK(support::inflate_bytes(in) == support::bytes_of("abc"));
  }
  SECTION("two stored blocks") {
    const Bytes in{0x00, 0x01, 0x00, 0xFE, 0xFF, 'x', 0x01, 0x01, 0x00, 0xFE, 0xFF, 'y'};
    CHECK(support::inflate_bytes(in) == support::bytes_of("xy"));
  }
  SECTION("fixed") {
    const Bytes in{0x4B, 0x04, 0x00};
    CHECK(support::inflate_bytes(in) == support::bytes_of("a"));
  }
  SECTION("fixed with a match") { CHECK(support::inflate_bytes(fixed_aaaa()) == support::bytes_of("aaaa")); }
  SECTION("dynamic") { CHECK(support::inflate_bytes(dynamic_abba()) == support::bytes_of("abba")); }
}

TEST_CASE("inflate rejects bad streams", "[inflate]") {
  CHECK(support::inflate_error(Bytes{0x03, 0x02, 0x00}) == ErrorCode::bad_distance);
  CHECK(support::inflate_error(Bytes{0x07}) == ErrorCode::bad_data);
  CHECK(support::inflate_error(Bytes{}) == ErrorCode::truncated);
  CHECK(support::inflate_error(Bytes{0x4B}) == ErrorCode::truncated);
  CHECK(support::inflate_error(Bytes{0x01, 0x03, 0x00, 0xFC, 0xFF, 'a'}) == ErrorCode::truncated);
  CHECK(support::inflate_error(Bytes{0x01, 0x03, 0x00, 0x00, 0x00, 'a', 'b', 'c'}) == ErrorCode::bad_data);
  const Bytes stored{0x01, 0x03, 0x00, 0xFC, 0xFF, 'a', 'b', 'c'};
  CHECK(support::inflate_error(stored, 2) == ErrorCode::too_large);
  CHECK(support::inflate_bytes(stored, 3).size() == 3);
  CHECK(support::inflate_error(fixed_aaaa(), 3) == ErrorCode::too_large);
  CHECK(support::inflate_error(Bytes{0x4B, 0x04, 0x00}, 0) == ErrorCode::too_large);
  support::BitWriter w;
  w.bits(1, 1);
  w.bits(2, 2);
  w.bits(31, 5);
  w.bits(0, 5);
  w.bits(0, 4);
  CHECK(support::inflate_error(w.finish()) == ErrorCode::bad_data);
}

TEST_CASE("checksums are verified", "[checksum]") {
  support::Spec spec = gray8(2, 2, {1, 2, 3, 4});
  const Bytes file = support::png_file(spec);
  SECTION("a changed header byte gives bad_crc") {
    Bytes bad = file;
    bad[16] ^= 0x01U;
    CHECK(support::error_of(bad) == ErrorCode::bad_crc);
  }
  SECTION("a changed IDAT byte gives bad_crc") {
    Bytes bad = file;
    bad[file.size() - 12 - 4 - 1] ^= 0x01U;
    CHECK(support::error_of(bad) == ErrorCode::bad_crc);
  }
  SECTION("a wrong Adler-32 with a valid CRC gives bad_checksum") {
    const Bytes raw = support::encode_scanlines(spec, 0);
    const Bytes bad = support::assemble(support::ihdr_data(spec), {}, support::zlib_stored(raw, true));
    CHECK(support::error_of(bad) == ErrorCode::bad_checksum);
  }
}

TEST_CASE("zlib and size errors", "[zlib]") {
  const support::Spec spec = gray8(1, 1, {5});
  const Bytes header = support::ihdr_data(spec);
  CHECK(support::error_of(support::assemble(header, {}, support::zlib_stored(Bytes{0}))) == ErrorCode::bad_data);
  CHECK(support::error_of(support::assemble(header, {}, support::zlib_stored(Bytes{0, 5, 6}))) == ErrorCode::too_large);
  CHECK(support::error_of(support::assemble(header, {}, support::zlib_stored(Bytes{9, 5}))) == ErrorCode::bad_filter);
  CHECK(support::error_of(support::assemble(header, {}, Bytes{0x78, 0x01})) == ErrorCode::truncated);
  CHECK(support::error_of(support::assemble(header, {}, Bytes{0x79, 0x00, 0, 0, 0, 0})) == ErrorCode::bad_data);
  CHECK(support::error_of(support::assemble(header, {}, Bytes{0x78, 0x00, 0, 0, 0, 0})) == ErrorCode::bad_data);
  CHECK(support::error_of(support::assemble(header, {}, Bytes{0x78, 0x20, 0, 0, 0, 0})) == ErrorCode::bad_data);
  Bytes cut = support::zlib_stored(Bytes{0, 5});
  cut.resize(cut.size() - 2);
  CHECK(support::error_of(support::assemble(header, {}, cut)) == ErrorCode::truncated);
}

TEST_CASE("tRNS gives transparency and gAMA is read", "[ancillary]") {
  SECTION("type 0") {
    support::Spec spec = gray8(2, 1, {7, 9});
    const auto image = support::decode_bytes(support::png_file(spec, {support::chunk("tRNS", Bytes{0, 7})}));
    const Bytes want{7, 7, 7, 0, 9, 9, 9, 255};
    CHECK(png::to_rgba8(image) == want);
  }
  SECTION("type 2") {
    support::Spec spec;
    spec.width = 2;
    spec.color_type = 2;
    spec.samples = {1, 2, 3, 4, 5, 6};
    const auto image =
        support::decode_bytes(support::png_file(spec, {support::chunk("tRNS", Bytes{0, 1, 0, 2, 0, 3})}));
    const Bytes want{1, 2, 3, 0, 4, 5, 6, 255};
    CHECK(png::to_rgba8(image) == want);
  }
  SECTION("type 3") {
    support::Spec spec;
    spec.width = 2;
    spec.color_type = 3;
    spec.depth = 2;
    spec.samples = {0, 1};
    auto mid = support::extra_chunks(spec);
    mid.push_back(support::chunk("tRNS", Bytes{0x80}));
    const auto rgba = png::to_rgba8(support::decode_bytes(support::png_file(spec, mid)));
    CHECK(rgba[3] == 0x80);
    CHECK(rgba[7] == 255);
  }
  SECTION("gAMA is stored and pixels are unchanged") {
    support::Spec spec = gray8(2, 1, {7, 9});
    Bytes gama;
    support::put32(gama, 45455);
    const auto with = support::decode_bytes(support::png_file(spec, {support::chunk("gAMA", gama)}));
    const auto without = support::decode_bytes(support::png_file(spec));
    REQUIRE(with.gamma.has_value());
    CHECK(*with.gamma == Catch::Approx(0.45455));
    CHECK_FALSE(without.gamma.has_value());
    CHECK(with.pixels == without.pixels);
    INFO("image.gamma");
    CHECK(with.gamma.value_or(0.0) == Catch::Approx(0.45455));
  }
}

TEST_CASE("limits are checked before memory is taken", "[limits]") {
  const png::Limits defaults{.max_pixels = 100'000'000};
  CHECK(png::Limits{}.max_pixels == defaults.max_pixels);
  support::Spec huge;
  huge.width = 2147483647U;
  huge.height = 2147483647U;
  const Bytes file = support::assemble(support::ihdr_data(huge), {}, support::zlib_stored(Bytes{0}));
  INFO("2147483647x2147483647");
  CHECK(support::error_of(file) == ErrorCode::too_large);
  CHECK(support::error_of(file, png::Limits{.max_pixels = 100'000'000}) == ErrorCode::too_large);
  support::Spec wide;
  wide.width = 4000000000U;
  CHECK(support::error_of(support::assemble(support::ihdr_data(wide), {}, support::zlib_stored(Bytes{0}))) ==
        ErrorCode::too_large);
  std::mt19937 rng(5);
  support::Spec small = gray8(3, 3, {});
  support::fill_samples(rng, small);
  const Bytes ok = support::png_file(small);
  CHECK(support::error_of(ok, png::Limits{.max_pixels = 8}) == ErrorCode::too_large);
  CHECK(support::decode_bytes(ok, png::Limits{.max_pixels = 9}).pixels.size() == 9);
}

TEST_CASE("chunk handling", "[chunks]") {
  const support::Spec spec = gray8(1, 1, {5});
  SECTION("unknown critical chunk") {
    CHECK(support::error_of(support::png_file(spec, {support::chunk("ZZZZ", Bytes{1})})) ==
          ErrorCode::unknown_critical_chunk);
  }
  SECTION("unknown ancillary chunk is ignored") {
    CHECK(support::decode_bytes(support::png_file(spec, {support::chunk("tEXt", support::bytes_of("k"))}))
              .pixels.size() == 1);
    CHECK(support::decode_bytes(support::png_file(spec, {support::chunk("zzZz", Bytes{1})})).pixels.size() == 1);
  }
  SECTION("IDAT split in two chunks") {
    const Bytes z = support::zlib_stored(support::encode_scanlines(spec, 0));
    Bytes file = support::signature();
    support::append(file, support::chunk("IHDR", support::ihdr_data(spec)));
    support::append(file, support::chunk("IDAT", Bytes(z.begin(), z.begin() + 4)));
    support::append(file, support::chunk("IDAT", Bytes(z.begin() + 4, z.end())));
    support::append(file, support::chunk("IEND", Bytes{}));
    CHECK(support::decode_bytes(file).pixels == Bytes{5});
  }
  SECTION("IDAT chunks that are not contiguous") {
    const Bytes z = support::zlib_stored(support::encode_scanlines(spec, 0));
    Bytes file = support::signature();
    support::append(file, support::chunk("IHDR", support::ihdr_data(spec)));
    support::append(file, support::chunk("IDAT", Bytes(z.begin(), z.begin() + 4)));
    support::append(file, support::chunk("tEXt", support::bytes_of("k")));
    support::append(file, support::chunk("IDAT", Bytes(z.begin() + 4, z.end())));
    support::append(file, support::chunk("IEND", Bytes{}));
    CHECK(support::error_of(file) == ErrorCode::bad_chunk);
  }
}

TEST_CASE("structural errors", "[errors]") {
  const support::Spec spec = gray8(1, 1, {5});
  const Bytes good = support::png_file(spec);
  const Bytes payload = support::zlib_stored(support::encode_scanlines(spec, 0));
  SECTION("signature") {
    CHECK(support::error_of(Bytes{}) == ErrorCode::truncated);
    CHECK(support::error_of(Bytes{0x89, 'P', 'N'}) == ErrorCode::truncated);
    Bytes bad = good;
    bad[0] = 0x88;
    CHECK(support::error_of(bad) == ErrorCode::bad_signature);
    CHECK(support::error_of(Bytes{0x00}) == ErrorCode::bad_signature);
  }
  SECTION("chunk framing") {
    Bytes big = support::signature();
    support::put32(big, 0x80000000U);
    support::append(big, support::bytes_of("IHDR"));
    support::append(big, Bytes(16, 0));
    CHECK(support::error_of(big) == ErrorCode::bad_chunk);
    Bytes cut = support::signature();
    support::put32(cut, 1000);
    support::append(cut, support::bytes_of("IHDR"));
    support::append(cut, Bytes(8, 0));
    CHECK(support::error_of(cut) == ErrorCode::truncated);
    CHECK(support::error_of(support::assemble(support::ihdr_data(spec), {}, payload, false)) == ErrorCode::truncated);
    Bytes bad_type = support::signature();
    support::append(bad_type, support::chunk("I1DR", support::ihdr_data(spec)));
    CHECK(support::error_of(bad_type) == ErrorCode::bad_chunk);
    Bytes not_first = support::signature();
    support::append(not_first, support::chunk("IEND", Bytes{}));
    CHECK(support::error_of(not_first) == ErrorCode::bad_chunk);
    Bytes short_header = support::signature();
    support::append(short_header, support::chunk("IHDR", Bytes(12, 0)));
    CHECK(support::error_of(short_header) == ErrorCode::bad_chunk);
  }
  SECTION("duplicate IHDR, missing IDAT, IEND with data") {
    CHECK(support::error_of(support::png_file(spec, {support::chunk("IHDR", support::ihdr_data(spec))})) ==
          ErrorCode::bad_chunk);
    Bytes no_idat = support::signature();
    support::append(no_idat, support::chunk("IHDR", support::ihdr_data(spec)));
    support::append(no_idat, support::chunk("IEND", Bytes{}));
    CHECK(support::error_of(no_idat) == ErrorCode::bad_chunk);
    Bytes iend_data = support::assemble(support::ihdr_data(spec), {}, payload, false);
    support::append(iend_data, support::chunk("IEND", Bytes{1}));
    CHECK(support::error_of(iend_data) == ErrorCode::bad_chunk);
  }
  SECTION("invalid header values") {
    Bytes h = support::ihdr_data(spec);
    h[8] = 3;
    CHECK(support::error_of(support::assemble(h, {}, payload)) == ErrorCode::bad_header);
    h = support::ihdr_data(spec);
    h[9] = 1;
    CHECK(support::error_of(support::assemble(h, {}, payload)) == ErrorCode::bad_header);
    h = support::ihdr_data(spec);
    h[3] = 0;
    h[7] = 1;
    h[0] = h[1] = h[2] = 0;
    h[4] = h[5] = h[6] = 0;
    h[7] = 0;
    CHECK(support::error_of(support::assemble(h, {}, payload)) == ErrorCode::bad_header);
    h = support::ihdr_data(spec);
    h[10] = 1;
    CHECK(support::error_of(support::assemble(h, {}, payload)) == ErrorCode::bad_header);
    h = support::ihdr_data(spec);
    h[12] = 2;
    CHECK(support::error_of(support::assemble(h, {}, payload)) == ErrorCode::bad_header);
    support::Spec wide;
    wide.width = 0x80000000U;
    CHECK(support::error_of(support::assemble(support::ihdr_data(wide), {}, payload),
                            png::Limits{.max_pixels = 1ULL << 40U}) == ErrorCode::bad_header);
  }
  SECTION("palette rules") {
    CHECK(support::error_of(support::png_file(spec, {support::chunk("PLTE", Bytes{1, 2, 3})})) == ErrorCode::bad_chunk);
    support::Spec pal;
    pal.color_type = 3;
    pal.samples = {0};
    CHECK(support::error_of(support::png_file(pal)) == ErrorCode::bad_chunk);
    const Bytes plte = support::chunk("PLTE", Bytes{1, 2, 3});
    CHECK(support::error_of(support::png_file(pal, {support::chunk("PLTE", Bytes{1, 2, 3, 4})})) ==
          ErrorCode::bad_chunk);
    CHECK(support::error_of(support::png_file(pal, {plte, plte})) == ErrorCode::bad_chunk);
    pal.samples = {5};
    CHECK(support::error_of(support::png_file(pal, {plte})) == ErrorCode::bad_data);
    pal.samples = {0};
    CHECK(support::error_of(support::png_file(pal, {plte, support::chunk("tRNS", Bytes{1, 2})})) ==
          ErrorCode::bad_chunk);
  }
  SECTION("tRNS and gAMA rules") {
    CHECK(support::error_of(support::png_file(spec, {support::chunk("tRNS", Bytes{1})})) == ErrorCode::bad_chunk);
    const Bytes trns = support::chunk("tRNS", Bytes{0, 5});
    CHECK(support::error_of(support::png_file(spec, {trns, trns})) == ErrorCode::bad_chunk);
    support::Spec rgba;
    rgba.color_type = 6;
    rgba.samples = {1, 2, 3, 4};
    CHECK(support::error_of(support::png_file(rgba, {trns})) == ErrorCode::bad_chunk);
    support::Spec pal;
    pal.color_type = 3;
    pal.samples = {0};
    CHECK(support::error_of(support::png_file(pal, {trns, support::chunk("PLTE", Bytes{1, 2, 3})})) ==
          ErrorCode::bad_chunk);
    CHECK(support::error_of(support::png_file(spec, {support::chunk("gAMA", Bytes{1, 2, 3})})) == ErrorCode::bad_chunk);
  }
}

TEST_CASE("error codes have stable names", "[errors]") {
  CHECK(png::to_string(ErrorCode::truncated) == "truncated");
  CHECK(png::to_string(ErrorCode::bad_signature) == "bad_signature");
  CHECK(png::to_string(ErrorCode::bad_chunk) == "bad_chunk");
  CHECK(png::to_string(ErrorCode::bad_crc) == "bad_crc");
  CHECK(png::to_string(ErrorCode::bad_header) == "bad_header");
  CHECK(png::to_string(ErrorCode::bad_checksum) == "bad_checksum");
  CHECK(png::to_string(ErrorCode::bad_data) == "bad_data");
  CHECK(png::to_string(ErrorCode::bad_distance) == "bad_distance");
  CHECK(png::to_string(ErrorCode::bad_filter) == "bad_filter");
  CHECK(png::to_string(ErrorCode::too_large) == "too_large");
  CHECK(png::to_string(ErrorCode::unknown_critical_chunk) == "unknown_critical_chunk");
  const png::DecodeError e(ErrorCode::bad_crc, "detail");
  CHECK(std::string(e.what()) == "bad_crc: detail");
  CHECK(e.code() == ErrorCode::bad_crc);
}
// NOLINTEND(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp,modernize-use-designated-initializers,misc-const-correctness,bugprone-unchecked-optional-access,bugprone-implicit-widening-of-multiplication-result)
