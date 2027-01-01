#!/bin/sh
# formula.sh <version> <SHA256SUMS>: writes what plumelet.rb has to be for a
# release. The release button runs it.
set -eu
version=$1 sums=$2
url="https://github.com/guilbep/plumelet/releases/download/v$version"
sum() {
  found=$(sed -n "s/^\([0-9a-f]\{64\}\) [ *]plumelet-$1.tar.gz\$/\1/p" "$sums")
  [ -n "$found" ] || { echo "$sums has no plumelet-$1.tar.gz" >&2; exit 1; }
  echo "$found"
}
mac=$(sum macos-arm64) arm=$(sum linux-arm64) intel=$(sum linux-x64)
cat << EOF
# Written by Formula/formula.sh for each release
class Plumelet < Formula
  desc "Makes websites from Markdown and templates, in several languages"
  homepage "https://github.com/guilbep/plumelet"
  license "MIT"

  on_macos do
    depends_on arch: :arm64
    on_arm do
      url "$url/plumelet-macos-arm64.tar.gz"
      sha256 "$mac"
    end
  end

  on_linux do
    on_arm do
      url "$url/plumelet-linux-arm64.tar.gz"
      sha256 "$arm"
    end
    on_intel do
      url "$url/plumelet-linux-x64.tar.gz"
      sha256 "$intel"
    end
  end

  def install
    bin.install "plumelet"
    doc.install "LICENSES"
  end

  test do
    system bin/"plumelet", "new", "site"
    system bin/"plumelet", "site"
    assert_path_exists testpath/"site/dist/en/index.html"
  end
end
EOF
