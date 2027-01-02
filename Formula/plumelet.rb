# Written by Formula/formula.sh for each release
class Plumelet < Formula
  desc "Makes websites from Markdown and templates, in several languages"
  homepage "https://github.com/guilbep/plumelet"
  license "MIT"

  on_macos do
    depends_on arch: :arm64
    on_arm do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.5/plumelet-macos-arm64.tar.gz"
      sha256 "c6e95747fffdbf501948cb4dd89ae7dfd6293f45ea5b8a186b5f0800dd388840"
    end
  end

  on_linux do
    on_arm do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.5/plumelet-linux-arm64.tar.gz"
      sha256 "78a830801723cc47dc6e98598ede2f0fb70a0ee7f15264fe740e6d119cd577a8"
    end
    on_intel do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.5/plumelet-linux-x64.tar.gz"
      sha256 "573540af30723fd5d87cf03142347843bd8864c8718040d5d477eb2982d7ef1e"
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
