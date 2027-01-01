# Written by Formula/formula.sh for each release
class Plumelet < Formula
  desc "Makes websites from Markdown and templates, in several languages"
  homepage "https://github.com/guilbep/plumelet"
  license "MIT"

  on_macos do
    depends_on arch: :arm64
    on_arm do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.4/plumelet-macos-arm64.tar.gz"
      sha256 "2a55776d794c29885c88400f532b853768eeb1105906613b4b0d2a2cedf01a94"
    end
  end

  on_linux do
    on_arm do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.4/plumelet-linux-arm64.tar.gz"
      sha256 "fdc6c17c31a037cdf78b2f47fbd50654881e3c65a2c496a8882a607986d6ad26"
    end
    on_intel do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.4/plumelet-linux-x64.tar.gz"
      sha256 "7f08f997a63529b7efb33c45fa80904f823f7443ac8f18fe275f9d09b0d4053e"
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
