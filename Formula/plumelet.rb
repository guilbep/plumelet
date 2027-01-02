# Written by Formula/formula.sh for each release
class Plumelet < Formula
  desc "Makes websites from Markdown and templates, in several languages"
  homepage "https://github.com/guilbep/plumelet"
  license "MIT"

  on_macos do
    depends_on arch: :arm64
    on_arm do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.7/plumelet-macos-arm64.tar.gz"
      sha256 "8872ee0ee211ca00d1b2adf1b7cab69da401d7ec9fa088af0165b6619d5b187f"
    end
  end

  on_linux do
    on_arm do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.7/plumelet-linux-arm64.tar.gz"
      sha256 "f81b6e69833ebb2e502d353fe4a79a1789c1d0dd26450b3c12994d2cc42a1d72"
    end
    on_intel do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.7/plumelet-linux-x64.tar.gz"
      sha256 "0306b7b5e96ebf5fa1257f26b6409c72b6949c7d3cb449ef01edaa0c91c25087"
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
