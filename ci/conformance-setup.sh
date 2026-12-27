#!/usr/bin/env bash
# Downloads PngSuite 2017jul19 (Willem van Schaik), verifies its SHA-256 and prints the export line for
# PNGSUITE_DIR. Run by CI before the [conformance] tests, never locally.
set -euo pipefail

url="http://www.schaik.com/pngsuite/PngSuite-2017jul19.tgz"
sha256="0294b244c95a8342c01b00010cf34abdcabc7c6a34fd0fe1bd963917537bfdc8"
dest="${PNGSUITE_CACHE:-${RUNNER_TEMP:-/tmp}/pngsuite}"

mkdir -p "$dest"
curl -fsSL --retry 3 -o "$dest/suite.tgz" "$url"
echo "$sha256  $dest/suite.tgz" | sha256sum -c - >&2
tar -xzf "$dest/suite.tgz" -C "$dest"

if [ -n "${GITHUB_ENV:-}" ]; then
  echo "PNGSUITE_DIR=$dest" >> "$GITHUB_ENV"
fi
echo "export PNGSUITE_DIR=$dest"
