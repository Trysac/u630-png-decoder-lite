#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_adapters.hpp>
#include <catch2/generators/catch_generators_random.hpp>
#include <cstdint>
#include <random>
#include <vector>

#include "support.hpp"

namespace png = trysac::png_decoder_lite::png;
using support::Bytes;
// NOLINTBEGIN(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,readability-math-missing-parentheses,bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp)

namespace {

bool decodes(const Bytes& bytes) {
  try {
    static_cast<void>(support::decode_bytes(bytes));
    return true;
  } catch (const png::DecodeError&) {
    return false;
  }
}

support::Spec sample_spec() {
  std::mt19937 rng(99);
  support::Spec spec;
  spec.width = 6;
  spec.height = 5;
  spec.color_type = 2;
  spec.depth = 8;
  spec.interlace = true;
  support::fill_samples(rng, spec);
  return spec;
}

}  // namespace

TEST_CASE("encode_decode", "[property]") {
  const unsigned seed = GENERATE(take(100, random(0U, 1000000U)));
  std::mt19937 rng(seed);
  const auto& combos = support::combos();
  const support::Combo combo = combos[rng() % combos.size()];
  support::Spec spec;
  spec.color_type = combo.color_type;
  spec.depth = combo.depth;
  spec.width = 1 + rng() % 12;
  spec.height = 1 + rng() % 12;
  spec.interlace = (rng() % 2) == 1;
  support::fill_samples(rng, spec);
  const int mode = static_cast<int>(rng() % 6) - 1;
  const auto image = support::decode_bytes(support::png_file(spec, support::extra_chunks(spec), mode));
  CHECK(image.width == spec.width);
  CHECK(image.height == spec.height);
  CHECK(image.pixels == support::expected_pixels(spec));
}

TEST_CASE("hostile_input", "[hostile]") {
  const support::Spec spec = sample_spec();
  const Bytes file = support::png_file(spec);
  REQUIRE(decodes(file));

  SECTION("every cut length gives a DecodeError") {
    for (std::size_t n = 0; n < file.size(); ++n) {
      const Bytes prefix(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(n));
      CHECK_FALSE(decodes(prefix));
    }
  }

  SECTION("every changed byte gives an image or a DecodeError") {
    for (std::size_t i = 0; i < file.size(); ++i) {
      for (const std::uint8_t mask : {0x01, 0x80, 0xFF}) {
        Bytes bad = file;
        bad[i] ^= mask;
        static_cast<void>(decodes(bad));
      }
    }
  }

  SECTION("changed bytes with a valid CRC reach the inflate and filter code") {
    const Bytes payload = support::zlib_stored(support::encode_scanlines(spec, -1));
    for (std::size_t i = 0; i < payload.size(); ++i) {
      for (const std::uint8_t mask : {0x01, 0x80, 0xFF}) {
        Bytes bad = payload;
        bad[i] ^= mask;
        static_cast<void>(decodes(support::assemble(support::ihdr_data(spec), {}, bad)));
      }
    }
  }

  SECTION("changed header bytes with a valid CRC") {
    const Bytes header = support::ihdr_data(spec);
    const Bytes payload = support::zlib_stored(support::encode_scanlines(spec, -1));
    for (std::size_t i = 0; i < header.size(); ++i) {
      for (const std::uint8_t mask : {0x01, 0x80, 0xFF}) {
        Bytes bad = header;
        bad[i] ^= mask;
        static_cast<void>(decodes(support::assemble(bad, {}, payload)));
      }
    }
  }
}
// NOLINTEND(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,readability-math-missing-parentheses,bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp)
