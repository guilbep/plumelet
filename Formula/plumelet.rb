# Written by Formula/formula.sh for each release
class Plumelet < Formula
  desc "Makes websites from Markdown and templates, in several languages"
  homepage "https://github.com/guilbep/plumelet"
  license "MIT"

  on_macos do
    depends_on arch: :arm64
    on_arm do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.3/plumelet-macos-arm64.tar.gz"
      sha256 "835906302c9477034ae510e9aacbdb8fa204307c965bb84df09184b330278fa5"
    end
  end

  on_linux do
    on_arm do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.3/plumelet-linux-arm64.tar.gz"
      sha256 "3669a527d9c6502a591bfbef9c6efcc81d33780bf6ba050454ce624bc3edceb0"
    end
    on_intel do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.3/plumelet-linux-x64.tar.gz"
      sha256 "6ce820a9cc27b43493c9b854605578351e57b2a6f06b7c8d88357b8e61d20058"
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
