#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

#include "trysac/png_decoder_lite/png.hpp"

namespace png = trysac::png_decoder_lite::png;
namespace fs = std::filesystem;

namespace {

std::vector<char> read_file(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return std::vector<char>{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace

TEST_CASE("PngSuite 2017jul19 files decode as their names state", "[conformance]") {
  // Filled by ci/conformance-setup.sh; the tests run with the repository root as the working directory.
  const fs::path dir = "build/conformance/pngsuite";
  if (!fs::is_directory(dir)) {
    SKIP("build/conformance/pngsuite is missing; run ci/conformance-setup.sh first");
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
    if (stem.at(0) == 'x') {
      CHECK_THROWS_AS(static_cast<void>(png::decode(bytes)), png::DecodeError);
    } else {
      const png::Image image = png::decode(bytes);
      if (stem.size() == 8 && std::string("02346").find(stem.at(4)) != std::string::npos &&
          std::string("gcpa").find(stem.at(5)) != std::string::npos) {
        CHECK(image.color_type == stem.at(4) - '0');
        CHECK(image.bit_depth == std::stoi(stem.substr(6, 2)));
      }
      if (stem.size() == 8 && stem.starts_with("bas")) {
        CHECK(image.width == 32);
        CHECK(image.height == 32);
      }
      if (stem.size() == 8 && stem.at(0) == 's' && stem.at(3) == 'i') {
        CHECK(image.width == std::stoul(stem.substr(1, 2)));
      }
      CHECK(png::to_rgba8(image).size() == std::size_t{image.width} * image.height * 4U);
    }
    ++checked;
  }
  CHECK(checked > 0);
}
