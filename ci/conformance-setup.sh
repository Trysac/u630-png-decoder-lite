#!/usr/bin/env bash
# Downloads PngSuite 2017jul19 (Willem van Schaik), verifies its SHA-256 and unpacks it into
# build/conformance/pngsuite, where the [conformance] tests look for it. Run by CI before those tests.
set -euo pipefail

url="http://www.schaik.com/pngsuite/PngSuite-2017jul19.tgz"
sha256="0294b244c95a8342c01b00010cf34abdcabc7c6a34fd0fe1bd963917537bfdc8"
dest="build/conformance/pngsuite"
archive="build/conformance/suite.tgz"

mkdir -p "$dest"
curl -fsSL --retry 3 -o "$archive" "$url"
echo "$sha256  $archive" | sha256sum -c - >&2
tar -xzf "$archive" -C "$dest"
echo "PngSuite unpacked to $dest"
