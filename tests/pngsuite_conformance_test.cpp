#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

#include "trysac/png_decoder_lite/png.hpp"

namespace png = trysac::png_decoder_lite::png;
namespace fs = std::filesystem;
// NOLINTBEGIN(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,modernize-return-braced-init-list,modernize-use-starts-ends-with,modernize-use-integer-sign-comparison)

namespace {

std::vector<char> read_file(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return std::vector<char>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

}  // namespace

TEST_CASE("PngSuite 2017jul19 files decode as their names state", "[conformance]") {
  // NOLINTNEXTLINE(concurrency-mt-unsafe)
  const char* dir = std::getenv("PNGSUITE_DIR");
  if (dir == nullptr || !fs::is_directory(dir)) {
    SKIP("PNGSUITE_DIR is not set; run ci/conformance-setup.sh to download PngSuite 2017jul19");
  }
  std::size_t checked = 0;
  for (const auto& entry : fs::directory_iterator(dir)) {
    if (entry.path().extension() != ".png") {
      continue;
    }
    const std::string stem = entry.path().stem().string();
    const std::vector<char> raw = read_file(entry.path());
    const auto bytes = std::as_bytes(std::span(raw));
    INFO(stem);
    if (stem[0] == 'x') {
      CHECK_THROWS_AS(static_cast<void>(png::decode(bytes)), png::DecodeError);
    } else {
      const png::Image image = png::decode(bytes);
      if (stem.size() == 8 && std::string("02346").find(stem[4]) != std::string::npos &&
          std::string("gcpa").find(stem[5]) != std::string::npos) {
        CHECK(image.color_type == stem[4] - '0');
        CHECK(image.bit_depth == std::stoi(stem.substr(6, 2)));
      }
      if (stem.size() == 8 && (stem.rfind("bas", 0) == 0)) {
        CHECK(image.width == 32);
        CHECK(image.height == 32);
      }
      if (stem.size() == 8 && stem[0] == 's' && stem[3] == 'i') {
        CHECK(image.width == static_cast<std::uint32_t>(std::stoi(stem.substr(1, 2))));
      }
      CHECK(png::to_rgba8(image).size() == std::size_t{image.width} * image.height * 4U);
    }
    ++checked;
  }
  CHECK(checked > 0);
}
// NOLINTEND(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access,modernize-return-braced-init-list,modernize-use-starts-ends-with,modernize-use-integer-sign-comparison)
